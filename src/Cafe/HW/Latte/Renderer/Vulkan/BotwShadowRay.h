#pragma once
// Included in BotwShadowRT after the capture types.
#include "BotwShadowRay.glsl.h"

inline void memoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags from, VkAccessFlags writes,
						  VkPipelineStageFlags to, VkAccessFlags reads)
{
	VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, writes, reads};
	vkCmdPipelineBarrier(cmd, from, to, 0, 1, &barrier, 0, nullptr, 0, nullptr);
}

struct Structure
{
	Buffer backing;
	VkAccelerationStructureKHR handle{};
	VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
	VkAccelerationStructureBuildGeometryInfoKHR build{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
	VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};

	bool create(VulkanRenderer& r, VkAccelerationStructureTypeKHR type, uint32 maximum)
	{
		auto d = r.GetLogicalDevice();
		build.type = type;
		build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
		build.geometryCount = 1;
		build.pGeometries = &geometry;
		getSizes(d, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &maximum, &sizes);
		if (!sizes.accelerationStructureSize || !backing.allocate(r, sizes.accelerationStructureSize,
			VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false)) return false;
		VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
		ci.buffer = backing.buffer;
		ci.size = backing.size;
		ci.type = type;
		if (createAS(d, &ci, nullptr, &handle)) return false;
		build.dstAccelerationStructure = handle;
		return true;
	}

	void record(VkCommandBuffer cmd, uint32 count, VkDeviceAddress scratch, uint32 byteOffset)
	{
		build.scratchData.deviceAddress = scratch;
		const VkAccelerationStructureBuildRangeInfoKHR range{count, byteOffset, 0, 0};
		const auto* ranges = &range;
		buildAS(cmd, 1, &build, &ranges);
	}

	void release(VkDevice device)
	{
		if (handle) destroyAS(device, handle, nullptr);
		backing.release(device);
	}
};

struct RayScene
{
	// All commands execute on Cemu's graphics queue. Barriers serialize reuse
	// of the AS and mask. Only descriptor updates need per-submission storage.
	static constexpr uint32 Slots = 8;
	static constexpr uint32 Stamps = 5;
	struct Slot
	{
		VkDescriptorSet set{};
		uint64 submission{};
		uint32 triangles{};
	};
	Slot slots[Slots]{};
	VkDevice device{};
	Buffer input, coordinates, vertices, instance, scratch, mask;
	Structure bottom[GroupCount], top;
	VkDeviceAddress scratchAddress{};
	VkDescriptorPool pool{};
	VkDescriptorSetLayout layout{};
	VkDescriptorSet visibility{};
	VkPipelineLayout pipelineLayout{};
	VkPipeline unpack{}, solar{};
	uint64 loggedFrame = ~0ull;
	uint32 observedFrames{}, nativeFrames{};
	VkQueryPool times{};
	uint64 last = ~0ull;
	uint32 dimensions[4]{};
	uint32 probeCount{};
	bool failed{}, ready{}, loggedCutouts{};
	uint32 samples{};
	double unpackTime{}, buildTime{}, reuseTime{}, rayTime{};

	void release()
	{
		if (!device) return;
		vkDestroyQueryPool(device, times, nullptr);
		vkDestroyPipeline(device, solar, nullptr);
		vkDestroyPipeline(device, unpack, nullptr);
		vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
		vkDestroyDescriptorPool(device, pool, nullptr);
		vkDestroyDescriptorSetLayout(device, layout, nullptr);
		vkDestroyDescriptorSetLayout(device, visibilityLayout, nullptr);
		visibilityLayout = {};
		top.release(device);
		for (auto& blas : bottom) blas.release(device);
		for (auto* b : {&input, &coordinates, &vertices, &instance, &scratch, &mask}) b->release(device);
		*this = {};
	}

	VkDeviceAddress address(Buffer& buffer) const
	{
		VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, buffer.buffer};
		return getAddress(device, &info);
	}

	bool initStructures(VulkanRenderer& r)
	{
		constexpr auto asInput = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		constexpr auto storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
		using Instance = VkAccelerationStructureInstanceKHR;
		constexpr auto feedbackUsage = storage | VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT;
		const uint32 groups = cutouts ? GroupCount : Cutout;
		if (!input.allocate(r, MaxRayTriangles * 48, feedbackUsage, false) ||
			(cutouts && !coordinates.allocate(r, MaxTrianglesByGroup[Cutout] * 24, feedbackUsage, false)) ||
			!vertices.allocate(r, MaxRayTriangles * 48, storage | asInput, false) ||
			!instance.allocate(r, sizeof(Instance) * GroupCount * (1u << groups), asInput, true)) return false;
		Instance records[GroupCount]{};
		VkDeviceSize bytes = 0, blasBytes = 0;
		for (uint32 i = 0; i < groups; ++i)
		{
			auto& blas = bottom[i];
			blas.geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
			blas.geometry.flags = i == Cutout ? 0 : VK_GEOMETRY_OPAQUE_BIT_KHR;
			auto& tris = blas.geometry.geometry.triangles;
			tris = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR};
			tris.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
			tris.vertexData.deviceAddress = address(vertices);
			tris.vertexStride = 16;
			tris.maxVertex = MaxRayTriangles * 3 - 1;
			tris.indexType = VK_INDEX_TYPE_NONE_KHR;
			if (!tris.vertexData.deviceAddress || !blas.create(r, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, MaxTrianglesByGroup[i])) return false;
			// The BLAS builds can overlap. Give each its own aligned span.
			blas.build.scratchData.deviceAddress = bytes;
			bytes += (blas.sizes.buildScratchSize + scratchAlignment - 1) & ~(VkDeviceSize(scratchAlignment) - 1);
			blasBytes += blas.backing.size;
			VkAccelerationStructureDeviceAddressInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, nullptr, blas.handle};
			auto& item = records[i];
			for (int j = 0; j < 3; ++j) item.transform.matrix[j][j] = 1.f;
			item.mask = 0xff;
			item.instanceCustomIndex = i;
			item.accelerationStructureReference = getASAddress(device, &info);
			if (!item.accelerationStructureReference) return false;
		}
		// Immutable rows for the seven possible subsets. No host rewrite
		// while a previous TLAS is in flight, no stale instance for empty groups.
		for (uint32 subset = 1; subset < (1u << groups); ++subset)
		{
			auto* row = static_cast<Instance*>(instance.mapped) + subset * GroupCount;
			for (uint32 i = 0; i < groups; ++i)
				if (subset & (1u << i)) *row++ = records[i];
		}
		top.geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
		auto& instances = top.geometry.geometry.instances;
		instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR};
		instances.data.deviceAddress = address(instance);
		if (!instances.data.deviceAddress || !top.create(r, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, groups)) return false;
		bytes = std::max(bytes, top.sizes.buildScratchSize);
		if (!scratch.allocate(r, bytes + scratchAlignment - 1, storage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false)) return false;
		scratchAddress = (address(scratch) + scratchAlignment - 1) & ~(VkDeviceAddress(scratchAlignment) - 1);
		if (!scratchAddress) return false;
		for (uint32 i = 0; i < groups; ++i) bottom[i].build.scratchData.deviceAddress += scratchAddress;
		cemuLog_log(LogType::Force, "BOTW RayQuery bytes: BLAS={} TLAS={} scratch={} input={} vertices={} mask={} uv={} instances={}",
			blasBytes, top.backing.size, scratch.size, input.size, vertices.size, mask.size, coordinates.size, instance.size);
		return true;
	}

	bool pipeline(VkPipeline& result, const std::vector<uint32>& code)
	{
		VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, code.size() * 4, code.data()};
		VkShaderModule shader{};
		if (code.empty() || vkCreateShaderModule(device, &mi, nullptr, &shader)) return false;
		VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
		ci.layout = pipelineLayout;
		ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, shader, "main"};
		auto status = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &result);
		vkDestroyShaderModule(device, shader, nullptr);
		return status == VK_SUCCESS;
	}

	bool init(VulkanRenderer& r)
	{
		constexpr auto stage = VK_SHADER_STAGE_COMPUTE_BIT;
		constexpr auto ssbo = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		VkDescriptorSetLayoutBinding bindings[] = {
			{0, ssbo, 1, stage}, {1, ssbo, 1, stage}, {2, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, stage},
			{3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, stage}, {4, ssbo, 1, stage}, {5, ssbo, 1, stage},
			{6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, MaxMaterials, stage}
		};
		VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, cutouts ? 7u : 5u, bindings};
		if (vkCreateDescriptorSetLayout(device, &li, nullptr, &layout)) return false;
		for (auto& slot : slots)
		{
			VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pool, 1, &layout};
			if (vkAllocateDescriptorSets(device, &ai, &slot.set)) return false;
		}
		VkPushConstantRange constants{stage, 0, 128};
		VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &layout, 1, &constants};
		if (vkCreatePipelineLayout(device, &pl, nullptr, &pipelineLayout)) return false;
		if (diagnostics && timestamp && timestampPeriod)
		{
			VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
			qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
			qi.queryCount = Slots * Stamps;
			if (vkCreateQueryPool(device, &qi, nullptr, &times)) times = {};
		}
		std::string shader = solarShader;
		if (cutouts) shader.insert(shader.find('\n') + 1, fmt::format("#define MATERIAL_COUNT {}\n", MaxMaterials));
		if (cutouts && diagnostics) shader.insert(shader.find('\n') + 1, "#define MATERIAL_PROBES\n");
		return pipeline(unpack, BotwCompileMotion(reconstructShader)) &&
			   pipeline(solar, BotwCompileRayQuery(shader.c_str())) && initStructures(r);
	}

	bool ensure(VulkanRenderer& r)
	{
		if (!ready && !failed)
		{
			ready = init(r);
			failed = !ready;
			if (failed) cemuLog_log(LogType::Force, "BOTW RayQuery unavailable, keeping native maps");
		}
		return ready;
	}

	void update(VkDescriptorSet set, Buffer& clip, Buffer& uv, const Materials& materials, LatteTextureViewVk* depth)
	{
		constexpr auto ssbo = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		VkDescriptorBufferInfo source{clip.buffer, 0, clip.size}, output{vertices.buffer, 0, vertices.size}, target{mask.buffer, 0, mask.size};
		auto* view = depth->GetSamplerView(LatteTextureViewVk::LATTE_RGBA_SWIZZLE);
		view->flagForCurrentCommandBuffer();
		depth->GetBaseImage()->GetImageObj()->flagForCurrentCommandBuffer();
		VkDescriptorImageInfo z{depth->GetDefaultTextureSampler(false), view->m_textureImageView, depth->GetBaseImage()->GetDefaultLayout()};
		VkDescriptorBufferInfo coords{uv.buffer, 0, uv.size};
		// Populate every array element even when the scene has no cutouts.
		// Writes precede descriptor copies in vkUpdateDescriptorSets.
		std::array<VkDescriptorImageInfo, MaxMaterials> fallback;
		fallback.fill(z);
		VkCopyDescriptorSet copies[MaxMaterials];
		uint32 count = 0;
		for (const auto& m : materials.entries)
		{
			m.source->flagForCurrentCommandBuffer();
			copies[count] = {VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET, nullptr, m.source->descriptorSet, m.binding, 0, set, 6, count, 1};
			++count;
		}
		VkWriteDescriptorSetAccelerationStructureKHR as{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, nullptr, 1, &top.handle};
		VkWriteDescriptorSet writes[] = {
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, ssbo, nullptr, &source},
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, ssbo, nullptr, &output},
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &as, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR},
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &z},
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 4, 0, 1, ssbo, nullptr, &target},
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 5, 0, 1, ssbo, nullptr, &coords},
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 6, 0, MaxMaterials, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, fallback.data()}
		};
		vkUpdateDescriptorSets(device, cutouts ? 7 : 5, writes, count, copies);
	}

	void measure(uint32 index)
	{
		uint64 t[Stamps]{};
		if (!slots[index].submission || !slots[index].triangles ||
			queryResults(device, times, index * Stamps, Stamps, sizeof(t), t, sizeof(uint64), VK_QUERY_RESULT_64_BIT)) return;
		unpackTime += (t[1] - t[0]) * double(timestampPeriod) * 1e-6;
		buildTime += (t[2] - t[1]) * double(timestampPeriod) * 1e-6;
		reuseTime += (t[3] - t[2]) * double(timestampPeriod) * 1e-6;
		rayTime += (t[4] - t[3]) * double(timestampPeriod) * 1e-6;
		if (++samples == 120)
		{
			cemuLog_log(LogType::Force, "BOTW RayQuery GPU ms unpack={:.3f} BLAS+TLAS={:.3f} rays={:.3f} (120 frames), last triangles={}",
				unpackTime / samples, buildTime / samples, rayTime / samples, slots[index].triangles);
			if (benchmark) cemuLog_log(LogType::Force, "BOTW RayQuery GPU ms rebuild={:.3f} reuseRigid={:.3f} (same frame, 120 frames)",
				buildTime / samples, reuseTime / samples);
			samples = 0;
			unpackTime = buildTime = reuseTime = rayTime = 0;
		}
	}

	bool dispatch(VulkanRenderer& r, VkCommandBuffer cmd, Buffer& feedbackBuffer, Buffer& uv, const Materials& materials,
				  const std::vector<Batch>& batches, const uint32* counts,
				  const Light* lights, const VkViewport& viewport, bool test)
	{
		auto* depth = BotwMotion::depth;
		const uint64 frame = LatteGPUState.frameCounter;
		if (!ready || !depth || BotwMotion::frame != frame || !lights[0].block || last == frame ||
			(lights[1].block && glm::dot(lights[0].axis, lights[1].axis) < .999) ||
			viewport.x != 0 || viewport.width <= 0 || viewport.height >= 0 || viewport.y != -viewport.height) return false;
		sint32 width, height;
		depth->GetBaseImage()->GetEffectiveSize(width, height, 0);
		if (width != BotwMotion::W || height != BotwMotion::H || !width || !height ||
			(uint64(width) * height + 1) * 4 > mask.size || std::abs(viewport.width / -viewport.height - float(width) / height) > .02f)
			return false;
		uint32 index = uint32(frame % Slots);
		for (uint32 n = 0; slots[index].submission && !r.HasCommandBufferFinished(slots[index].submission); ++n)
		{
			if (n + 1 == Slots) return false;
			index = (index + 1) % Slots;
		}
		auto& slot = slots[index];
		const uint32 triangles = counts[Rigid] + counts[Deformed] + counts[Cutout];
		if (!triangles) return false;
		const glm::uvec4 starts(0, counts[Rigid], counts[Rigid] + counts[Deformed], triangles);
		constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
		constexpr auto build = VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
		constexpr auto readAS = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
		constexpr auto writeAS = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
		constexpr auto stage = VK_SHADER_STAGE_COMPUTE_BIT;
		constexpr auto point = VK_PIPELINE_BIND_POINT_COMPUTE;
		if (times)
		{
			measure(index);
			vkCmdResetQueryPool(cmd, times, Stamps * index, Stamps);
			timestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, times, index * Stamps);
		}
		update(slot.set, feedbackBuffer, uv, materials, depth);
		memoryBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT,
			compute | build, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | writeAS);
		vkCmdBindDescriptorSets(cmd, point, pipelineLayout, 0, 1, &slot.set, 0, nullptr);
		vkCmdBindPipeline(cmd, point, unpack);
		glm::dmat4 relative(1);
		relative[3] = glm::dvec4(-BotwMotion::eye, 1);
		auto dest = starts;
		// Only merge contiguous XFB runs with identical transforms and materials.
		// The three output ranges are packed, in draw order within each group.
		for (size_t i = 0; i < batches.size();)
		{
			const auto& batch = batches[i++];
			if (!batch.included) continue;
			uint32 count = batch.capacity;
			while (i < batches.size() && batches[i].included && batches[i].layer == batch.layer &&
				   batches[i].group == batch.group && batches[i].material == batch.material && batches[i].threshold == batch.threshold)
				count += batches[i++].capacity;
			struct Transform { glm::mat4 matrix; uint32 first, dest, count, uvFirst, material; float threshold; };
			Transform push{glm::mat4(relative * lights[batch.layer].inverse), batch.first, dest[batch.group], count,
				batch.uvFirst, batch.material, batch.threshold};
			static_assert(sizeof(push) == 88);
			vkCmdPushConstants(cmd, pipelineLayout, stage, 0, sizeof(push), &push);
			vkCmdDispatch(cmd, (count + 63) / 64, 1, 1);
			dest[batch.group] += count;
		}
		slot.submission = r.GetCurrentCommandBufferId();
		slot.triangles = test ? 0 : triangles;
		memoryBarrier(cmd, compute, VK_ACCESS_SHADER_WRITE_BIT, build | compute, VK_ACCESS_SHADER_READ_BIT | readAS);
		if (times) timestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, times, index * Stamps + 1);
		auto buildScene = [&](bool reuseRigid) {
			VkAccelerationStructureBuildGeometryInfoKHR infos[GroupCount];
			VkAccelerationStructureBuildRangeInfoKHR ranges[GroupCount];
			const VkAccelerationStructureBuildRangeInfoKHR* offsets[GroupCount];
			uint32 subset = 0, active = 0, builds = 0;
			for (uint32 i = 0; i < GroupCount; ++i)
			{
				if (!counts[i]) continue;
				subset |= 1u << i;
				++active;
				if (i == Rigid && reuseRigid) continue;
				infos[builds] = bottom[i].build;
				ranges[builds] = {counts[i], starts[i] * 48, 0, 0};
				offsets[builds] = &ranges[builds];
				++builds;
			}
			if (builds) buildAS(cmd, builds, infos, offsets);
			memoryBarrier(cmd, build, readAS | writeAS, build, readAS | writeAS);
			top.record(cmd, active, scratchAddress, subset * GroupCount * sizeof(VkAccelerationStructureInstanceKHR));
		};
		buildScene(false);
		if (times) timestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, times, index * Stamps + 2);
		// Optional same-frame comparison: identical input and no assumption
		// about whether a rigid mesh or the camera will move next frame.
		if (times && benchmark)
		{
			memoryBarrier(cmd, build, readAS | writeAS, build, readAS | writeAS);
			buildScene(true);
		}
		memoryBarrier(cmd, build, writeAS, compute, readAS);
		if (times) timestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, times, index * Stamps + 3);

		struct Camera { glm::mat4 inverse; glm::vec4 viewport, sun; glm::vec2 jitter; uint32 probes, test; glm::uvec4 starts; };
		const auto jitter = BotwMotion::Hud::enabled ? BotwMotion::Hud::jitter : glm::vec2(0);
		const uint64 area = uint64(width) * height;
		probeCount = test && counts[Cutout] <= area && (area+1)*4 + counts[Cutout]*12 <= mask.size ? counts[Cutout] : 0;
		// Projection row 2 has negative Z scale. Moving along +view[2]
		// reduces depth in cascade zero, towards the light.
		Camera camera{glm::mat4(relative * glm::inverse(BotwMotion::vp)), BotwMotion::viewport,
			glm::vec4(lights[0].axis, onlyRays ? 1.f : 0.f), jitter, probeCount, uint32(test), starts};
		camera.viewport.w = float(BotwShadows::active.rayDistance);
		static_assert(sizeof(camera) == 128);
		vkCmdBindPipeline(cmd, point, solar);
		vkCmdPushConstants(cmd, pipelineLayout, stage, 0, sizeof(camera), &camera);
		vkCmdDispatch(cmd, (width + 7) / 8, (height + 7) / 8, 1);
		if (last == ~0ull || test || (!loggedCutouts && counts[Cutout]))
			cemuLog_log(LogType::Force, "BOTW RayQuery frame={} triangles={} rigid={} deformed={} cutout={} materials={} depth={}x{} lighting={}x{} L=({:.4f},{:.4f},{:.4f})",
				frame, triangles, counts[Rigid], counts[Deformed], counts[Cutout], materials.entries.size(), width, height, viewport.width, -viewport.height, camera.sun.x, camera.sun.y, camera.sun.z);
		loggedCutouts |= counts[Cutout] != 0;
		memoryBarrier(cmd, compute, VK_ACCESS_SHADER_WRITE_BIT,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
		if (times) timestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, times, index * Stamps + 4);
		last = frame;
		dimensions[0] = width;
		dimensions[1] = height;
		dimensions[2] = uint32(viewport.width);
		dimensions[3] = uint32(-viewport.height);
		return true;
	}

	void bind(VkCommandBuffer cmd, VkPipelineLayout pipeline, bool valid)
	{
		const auto frame = LatteGPUState.frameCounter;
		valid = valid && last == frame;
		if (ready && loggedFrame != frame)
		{
			loggedFrame = frame;
			nativeFrames += !valid;
			if (++observedFrames == 240)
			{
				cemuLog_log(LogType::Force, "BOTW solar mask over 240 frames: traced={} native={}",
					observedFrames - nativeFrames, nativeFrames);
				observedFrames = nativeFrames = 0;
			}
		}
		const uint32 disabled[4]{};
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline, 2, 1, &visibility, 0, nullptr);
		vkCmdPushConstants(cmd, pipeline, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(dimensions),
			valid ? dimensions : disabled);
	}
};
inline RayScene scene;

// Provision a valid fallback binding before the lighting shader can be
// compiled. Zero push constants leave the original comparison intact.
bool createVisibility(VulkanRenderer& r)
{
	auto d = r.GetLogicalDevice();
	scene.device = d;
	constexpr auto ssbo = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
	VkDescriptorSetLayoutBinding binding{0, ssbo, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
	VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &binding};
	if (vkCreateDescriptorSetLayout(d, &li, nullptr, &visibilityLayout)) return false;
	constexpr uint32 n = RayScene::Slots;
	VkDescriptorPoolSize sizes[] = {{ssbo, 4 * n + 1}, {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, n},
		{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, n * (1 + MaxMaterials)}};
	VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, n + 1, 3, sizes};
	if (vkCreateDescriptorPool(d, &pi, nullptr, &scene.pool)) return false;
	VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, scene.pool, 1, &visibilityLayout};
	if (vkAllocateDescriptorSets(d, &ai, &scene.visibility) ||
		!scene.mask.allocate(r, 48ull * 1024 * 1024, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, false)) return false;
	VkDescriptorBufferInfo mask{scene.mask.buffer, 0, scene.mask.size};
	VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, scene.visibility, 0, 0, 1, ssbo, nullptr, &mask};
	vkUpdateDescriptorSets(d, 1, &write, 0, nullptr);
	return true;
}
