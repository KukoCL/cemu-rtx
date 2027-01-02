#pragma once
#include "BotwShadowDevice.h"

// Included by VulkanRendererCore after BotwMotion. All state below lives on
// the render thread. The only CPU readbacks occur after the submission fence.
std::vector<uint32> BotwCompileRayQuery(const char* code);
namespace BotwShadowRT
{
	struct Buffer
	{
		VkBuffer buffer{};
		VkDeviceMemory memory{};
		VkDeviceSize size{};
		void* mapped{};

		void release(VkDevice d)
		{
			if (mapped) vkUnmapMemory(d, memory);
			vkDestroyBuffer(d, buffer, nullptr);
			vkFreeMemory(d, memory, nullptr);
			*this = {};
		}

		bool allocate(VulkanRenderer& r, VkDeviceSize bytes, VkBufferUsageFlags usage, bool host)
		{
			auto d = r.GetLogicalDevice();
			VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
			info.size = size = bytes;
			info.usage = usage;
			if (vkCreateBuffer(d, &info, nullptr, &buffer)) return false;
			VkMemoryRequirements req;
			vkGetBufferMemoryRequirements(d, buffer, &req);
			VkPhysicalDeviceMemoryProperties props;
			vkGetPhysicalDeviceMemoryProperties(r.GetPhysicalDevice(), &props);
			const VkMemoryPropertyFlags flags = host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
													 : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
			for (auto preferred : {host ? flags | VK_MEMORY_PROPERTY_HOST_CACHED_BIT : flags, flags})
			for (uint32 i = 0; i < props.memoryTypeCount; ++i)
			{
				if (!(req.memoryTypeBits & (1u << i)) || (props.memoryTypes[i].propertyFlags & preferred) != preferred)
					continue;
				VkMemoryAllocateFlagsInfo address{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
				address.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
				VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, i};
				if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) alloc.pNext = &address;
				if (vkAllocateMemory(d, &alloc, nullptr, &memory)) continue;
				if (!vkBindBufferMemory(d, buffer, memory, 0) &&
					(!host || !vkMapMemory(d, memory, 0, bytes, 0, &mapped))) return true;
				break;
			}
			release(d);
			return false;
		}
	};

	struct Light
	{
		glm::dmat4 vp{1}, inverse{1};
		glm::dvec3 axis{};
		uint32 block{};
		bool halfZ{};

		bool read(const uint32* reg, unsigned layer)
		{
			if (reg[1] != 2335) return false;
			float values[44];
			if (!BotwProbe::copyUniform(values, reg[0], sizeof(values))) return false;
			for (float value : values) if (!std::isfinite(value)) return false;
			glm::dmat4 view(1), projection(1);
			for (int i = 0; i < 16; ++i)
			{
				if (i < 12) view[i % 4][i / 4] = values[i];
				vp[i % 4][i / 4] = values[12 + i];
				projection[i % 4][i / 4] = values[28 + i];
			}
			if (std::abs(glm::determinant(view) - 1) > .003 || std::abs(glm::determinant(vp)) < 1e-12 ||
				(layer == 0 && (values[43] != 1 || values[38] >= 0))) return false;
			const auto diff = projection * view - vp;
			for (int i = 0; i < 16; ++i) if (std::abs(diff[i % 4][i / 4]) > .002) return false;
			inverse = glm::inverse(vp);
			axis = glm::normalize(glm::dvec3(values[8], values[9], values[10]));
			halfZ = LatteGPUState.contextNew.PA_CL_CLIP_CNTL.get_DX_CLIP_SPACE_DEF();
			block = reg[0];
			return true;
		}
	};

	struct Batch
	{
		uint64 vs, ps;
		uint32 layer, topology, count, instances, first, capacity;
		bool continued;
		Group group;
		uint32 uvFirst, material;
		float threshold;
		bool included;
		uint64 mesh;

		uint32 uvStride() const { return vertexOpacity(vs) ? CompositeStride : 1; } // vec2 units
		uint32 primary() const { return material & 255; }
		uint32 secondary() const { return (material >> 8) & 255; } // one based, zero is unused
	};

	// The descriptor set owns the exact sampled view (including swizzle)
	// and sampler selected by Cemu. Hold it across command-buffer boundaries
	// until the compute submission has been recorded and flagged.
	struct Material
	{
		VKRObjectDescriptorSet* source;
		uint32 binding, address;
	};

	struct Materials
	{
		std::vector<Material> entries;
		void releaseReferences()
		{
			for (auto& m : entries)
				if (m.source) std::exchange(m.source, nullptr)->decRef();
		}
		void clear()
		{
			releaseReferences();
			entries.clear();
		}

		uint32 find(VkDescriptorSetInfo* ds, LatteDecompilerShader* ps, LatteTextureViewVk* texture, int unit)
		{
			auto& resources = ps->resourceMapping;
			if (!ds || !texture || texture->dim != Latte::E_DIM::DIM_2D || ps->textureUnitDim[unit] != Latte::E_DIM::DIM_2D)
				return MaxMaterials;
			int relative = 0;
			while (relative < resources.getTextureCount() && resources.getRelativeTextureUnitFromRelativeBindingPoint(relative) != unit) ++relative;
			if (relative == resources.getTextureCount()) return MaxMaterials;
			const uint32 binding = resources.getTextureBaseBindingPoint() + relative;
			auto* source = ds->m_vkObjDescriptorSet;
			for (uint32 i = 0; i < entries.size(); ++i)
				if (entries[i].source == source && entries[i].binding == binding) return i;
			if (!source || entries.size() >= MaxMaterials) return MaxMaterials;
			entries.push_back({source, binding, uint32(texture->baseTexture->physAddress)});
			source->incRef();
			return uint32(entries.size() - 1);
		}
	};

	// Mesh signature for matching draws in capture reports.
	// This never establishes that vertices or transforms are static.
	struct Draw
	{
		uint32 index, base, firstInstance, count, instances;
		Renderer::INDEX_TYPE indexType;
		const void* indices; // decoded host indices, only used during prepare()
		uint32 stripCount() const
		{
			if (indexType == Renderer::INDEX_TYPE::NONE) return count > 2 ? count - 2 : 0;
			if (!indices) return 0;
			if (indexType == Renderer::INDEX_TYPE::U16) return stripTriangles(static_cast<const uint16*>(indices), count);
			return stripTriangles(static_cast<const uint32*>(indices), count);
		}
		uint64 signature(const LatteFetchShader* fetch) const
		{
			uint64 value = 14695981039346656037ULL;
			auto mix = [&](uint32 word) { value = (value ^ word) * 1099511628211ULL; };
			for (auto word : {index, base, firstInstance, count, instances}) mix(word);
			if (fetch)
				for (const auto& group : fetch->bufferGroups)
					for (int i = 0; i < group.attribCount; ++i)
						if (group.attrib[i].semanticId == 0)
							mix(LatteGPUState.contextRegister[mmSQ_VTX_ATTRIBUTE_BLOCK_START + 7 * group.attributeBufferIndex] + group.attrib[i].offset);
			return value;
		}
	};

#include "BotwShadowRay.h"

	struct Capture
	{
		static constexpr uint32 MaxDraws = 2048, MaxTriangles = 1024 * 1024;
		VkDevice device{};
		VkQueryPool queries{};
		Buffer clip, uv, pixels;
		std::vector<Batch> batches;
		Materials materials;
		struct Observation { uint64 mesh, vs, ps; int layer; };
		std::vector<Observation> observedDraws;
		uint32 used[GroupCount]{}, reservedUV{}, omitted{}, probes{};
		uint32 incomplete{}, capturedLayers{};
		uint32 completeLayers() const { return cutouts && !skipped ? capturedLayers & ~incomplete & 3u : 0u; }
		Light lights[3];
		uint64 observed = ~0ull, frame{}, pending{};
		uint64 solarFrame = ~0ull;
		uint32 solarAddress{}, target{}, reserved{}, skipped{}, width{}, height{}, colorFormat{}, depthFormat{};
		bool recording{}, matched{}, dump{}, failed{}, hasMask{}, triggerFailed{};
		Buffer& source() { return dump ? clip : scene.input; }
		Buffer& coordinates() { return dump ? uv : scene.coordinates; }
		glm::dmat4 camera{};
		glm::vec4 viewport{};
		glm::vec2 jitter{};
		glm::dvec3 eye{};
		uint64 area() const { return uint64(width) * height; }

		void release()
		{
			if (device)
			{
				clip.release(device);
				uv.release(device);
				pixels.release(device);
				vkDestroyQueryPool(device, queries, nullptr);
			}
			materials.clear();
			*this = {};
		}

		bool init(VulkanRenderer& r)
		{
			device = r.GetLogicalDevice();
			VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
			q.queryType = VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT;
			q.queryCount = MaxDraws;
			constexpr auto usage = VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
			return !vkCreateQueryPool(device, &q, nullptr, &queries) &&
				clip.allocate(r, MaxTriangles * 48ull, usage, true) &&
				(!cutouts || uv.allocate(r, MaxTriangles * 24ull, usage, true));
		}

		// Ray reconstruction needs exact counts before the draw. The query
		// results used to verify them are only available after submission.
		bool prepare(VulkanRenderer& r, VkCommandBuffer cmd, CachedFBOVk* fb, PipelineInfo* pipeline,
					 Draw draw, bool continued)
		{
			// Native A/B baseline: no XFB, no instrumented vertex shaders.
			if (profile && !tracing && meter.frame != LatteGPUState.frameCounter && fb && fb->hasDepthBuffer() &&
				fb->depthBuffer.texture && fb->depthBuffer.texture->firstSlice == 0 &&
				fb->depthBuffer.texture->baseTexture->format == Latte::E_GX2SURFFMT::R16_UNORM &&
				pipeline->pixelShader && pipeline->pixelShader->baseHash == 0x2364006f2b86ab25ULL &&
				opaque(pipeline->vertexShader->baseHash))
			{
				r.draw_endRenderPass();
				meter.begin(r, cmd, LatteGPUState.frameCounter, false);
			}
			if (!feedback || failed || (scene.failed && !diagnostics)) return false;
			const uint64 now = LatteGPUState.frameCounter;
			if (observed != now)
			{
				if (pending && r.HasCommandBufferFinished(pending))
				{
					if (matched) collect();
					pending = 0;
				}
				observed = now;
				recording = false;
				if (!pending)
				{
					std::error_code ec;
					frame = now;
					camera = glm::dmat4(0);
					viewport = {};
					jitter = {};
					eye = {};
					dump = diagnostics && !triggerFailed && fs::is_regular_file(ActiveSettings::GetUserDataPath("shadow-capture.on"), ec);
					recording = dump || tracing;
					hasMask = false;
					batches.clear();
					materials.clear();
					observedDraws.clear();
					std::fill_n(used, GroupCount, 0);
					capturedLayers = incomplete = target = reserved = reservedUV = probes = omitted = skipped = width = height = colorFormat = depthFormat = 0;
					for (auto& light : lights) light = {};
					matched = false;
				}
			}
			if (!recording || matched || !fb || !fb->hasDepthBuffer() || !pipeline->pixelShader) return false;
			const auto* z = fb->depthBuffer.texture;
			const auto vs = pipeline->vertexShader->baseHash, ps = pipeline->pixelShader->baseHash;
			if (dump && z && z == BotwMotion::depth && fb->calculateNumColorBuffers() && observedDraws.size() < 16384)
				observedDraws.push_back({draw.signature(pipeline->fetchShader), vs, ps, -1});
			if (!z || z->firstMip || z->firstSlice >= 3 || z->baseTexture->format != Latte::E_GX2SURFFMT::R16_UNORM)
				return false;
			const auto address = uint32(z->baseTexture->physAddress);
			// Auxiliary depth passes can draw the same meshes before the sun.
			// Filter before reading any light matrices or reserving XFB space.
			// The lighting pass refreshes the address even on a mismatch.
			if (solarAddress && solarFrame + 1 == now && address != solarAddress) return false;
			if (target && address != target) return false;
			const auto layer = uint32(z->firstSlice);
			auto& light = lights[layer];
			const auto* reg = LatteGPUState.contextRegister + mmSQ_VTX_UNIFORM_BLOCK_START + 7;
			const bool wanted = layer < 2 || BotwShadows::active.farCascade();
			if (!dump && !wanted) return false;
			// Track uncaptured casters for diagnostics, including the pond's
			// 3D discard. Coverage no longer controls solar visibility.
			// Terrain stitching and the depth clear are not solid casters.
			const bool probe = inspectOnly(vs);
			struct Coverage
			{
				uint32& incomplete;
				uint32 bit;
				~Coverage() { incomplete |= bit; }
			} coverage{incomplete, !probe && vs != 0x1fe27b81a821ccc8ULL &&
				!fb->calculateNumColorBuffers() && reg[1] == 2335 ? 1u << layer : 0u};
			// The depth clear leaves the previous layer's B1 in the registers.
			// Only a verified caster can establish this cascade's light matrix.
			const bool caster = !pipeline->geometryShader && pipeline->vertexShaderVk->capturesShadowClip && !fb->calculateNumColorBuffers() &&
				(!probe || (dump && light.block));
			if (!caster && (!dump || !light.block)) return false;
			if (!light.block && !light.read(reg, layer)) return false;
			if (light.block != reg[0] || reg[1] != 2335) return false;
			const uint64 mesh = dump ? draw.signature(pipeline->fetchShader) : 0;
			if (dump && observedDraws.size() < 16384) observedDraws.push_back({mesh, vs, ps, int(layer)});
			if (!caster) return false;
			const Group group = layer == 2 ? (hasUV(vs) ? FarCutout : FarOpaque) :
				hasUV(vs) ? Cutout : rigid(vs) ? Rigid : Deformed;
			const bool composite = vertexOpacity(vs);
			const bool twoTextures = ps == 0x2df034c8b3dd7b07ULL;
			const int unit = alphaUnit(ps);
			const auto& alpha = LatteGPUState.contextNew.SX_ALPHA_TEST_CONTROL;
			const float threshold = alphaGroup(group) ? LatteGPUState.contextNew.SX_ALPHA_REF.get_ALPHA_TEST_REF() : 0.f;
			const bool strict = alpha.get_ALPHA_FUNC() == Latte::E_COMPAREFUNC::GREATER;
			if (alphaGroup(group))
			{
				if (!cutouts || unit < 0 || (unit == 0) != composite || !pipeline->pixelShaderVk ||
					pipeline->pixelShader->resourceMapping.getTextureCount() != (twoTextures ? 2 : 1) ||
					!alpha.get_ALPHA_TEST_ENABLE() || !std::isfinite(threshold) ||
					(!strict && alpha.get_ALPHA_FUNC() != Latte::E_COMPAREFUNC::GEQUAL) ||
					pipeline->pixelShaderVk->shadowAlphaTest != (strict ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_GREATER_OR_EQUAL)) return false;
			}
			else if ((ps != 0x2364006f2b86ab25ULL && ps != 0x1f6cd17a40b824a0ULL) ||
				(alpha.get_ALPHA_TEST_ENABLE() && alpha.get_ALPHA_FUNC() != Latte::E_COMPAREFUNC::ALWAYS)) return false;
			using Mode = Latte::LATTE_VGT_PRIMITIVE_TYPE::E_PRIMITIVE_TYPE;
			const auto mode = pipeline->primitiveMode;
			const auto count = draw.count, instances = draw.instances;
			const bool strip = mode == Mode::TRIANGLE_STRIP || mode == Mode::TRIANGLE_FAN;
			// LatteIndices_decode already expands quads into host triangle lists.
			const bool quads = mode == Mode::QUADS || mode == Mode::QUAD_STRIP;
			if (count < 3 || !instances) return false;
			if (quads && (draw.indexType == Renderer::INDEX_TYPE::NONE || count % 6 != 0)) return false;
			const bool supported = mode == Mode::TRIANGLES || (alphaGroup(group) && (strip || quads));
			if (!supported && !(dump && strip)) return false;
			const uint64 capacity = uint64(strip ? draw.stripCount() : count / 3) * instances;
			if (!capacity) return false;
			const uint32 stride = composite ? CompositeStride : 1;
			const bool included = !probe && wanted && supported && capacity <= groupLimit(group) - used[group] &&
				(!alphaGroup(group) || capacity * stride + reservedUV <= uvLimit());
			if (!included && !probe && wanted) ++omitted;
			if (!dump && !included) return false;
			const uint32 maxUV = dump ? MaxTriangles : uvLimit();
			if (capacity > (dump ? MaxTriangles : triangleLimit()) - reserved || batches.size() >= MaxDraws ||
				(alphaGroup(group) && capacity > (maxUV - reservedUV) / stride))
			{
				if (!skipped && !dump && diagnostics && frame % 120 == 0)
					cemuLog_log(LogType::Force, "BOTW RayQuery capacity reached, skipping remaining draws");
				++skipped;
				return false;
			}
			if (batches.empty() && dump)
				cemuLog_log(LogType::Force, "BOTW shadow capture: first draw layer={} mode={} count={}", layer, uint32(mode), count);
			if (batches.empty())
			{
				if (tracing && !scene.ensure(r) && !dump) return false;
				if (dump && !queries && !init(r))
				{
					cemuLog_log(LogType::Force, "BOTW shadow geometry allocation failed");
					failed = true;
					return false;
				}
				target = address;
				r.draw_endRenderPass();
				meter.begin(r, cmd, frame, dump);
				// Previous frame may still be reading its feedback, vertices or mask.
				memoryBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
					VK_PIPELINE_STAGE_TRANSFORM_FEEDBACK_BIT_EXT, VK_ACCESS_TRANSFORM_FEEDBACK_WRITE_BIT_EXT);
				if (dump) vkCmdResetQueryPool(cmd, queries, 0, MaxDraws);
			}
			uint32 material = 0;
			if (alphaGroup(group))
			{
				material = materials.find(r.m_state.activePixelDS, pipeline->pixelShader,
					r.m_state.boundTexture[LATTE_CEMU_PS_TEX_UNIT_BASE + unit], unit);
				if (material == MaxMaterials) { ++omitted; return false; }
				// Both indices and the two flags fit exactly in world.w (FP32).
				if (composite) material |= CompositeMaterial;
				if (strict) material |= StrictAlpha;
				if (twoTextures)
				{
					auto second = materials.find(r.m_state.activePixelDS, pipeline->pixelShader,
						r.m_state.boundTexture[LATTE_CEMU_PS_TEX_UNIT_BASE + 1], 1);
					if (second == MaxMaterials) { ++omitted; return false; }
					material |= (second + 1) << 8;
				}
			}
			batches.push_back({vs, ps, layer, uint32(mode), count, instances, reserved, uint32(capacity), continued,
				group, reservedUV, material, threshold, included, mesh});
			if (included)
			{
				coverage.bit = 0;
				capturedLayers |= 1u << layer;
				used[group] += uint32(capacity);
			}
			if (alphaGroup(group)) reservedUV += uint32(capacity * stride);
			reserved += uint32(capacity);
			if (dump) pending = r.GetCurrentCommandBufferId();
			return true;
		}

		void begin(VkCommandBuffer cmd)
		{
			const auto& batch = batches.back();
			const VkBuffer buffers[] = {source().buffer, coordinates().buffer};
			const VkDeviceSize offsets[] = {batch.first * 48ull, batch.uvFirst * 24ull};
			const VkDeviceSize sizes[] = {batch.capacity * 48ull, batch.capacity * 24ull * batch.uvStride()};
			bindFeedback(cmd, 0, alphaGroup(batch.group) ? 2 : 1, buffers, offsets, sizes);
			if (dump) beginQuery(cmd, queries, uint32(batches.size() - 1), 0, 0);
			beginFeedback(cmd, 0, 0, nullptr, nullptr);
		}
		void end(VkCommandBuffer cmd)
		{
			endFeedback(cmd, 0, 0, nullptr, nullptr);
			if (dump) endQuery(cmd, queries, uint32(batches.size() - 1), 0);
		}

		void copyImage(VulkanRenderer& r, VkCommandBuffer cmd, LatteTextureVk* tex, bool depth)
		{
			using R = VulkanRenderer;
			constexpr auto accesses = R::ANY_TRANSFER | R::IMAGE_READ | R::IMAGE_WRITE;
			VkImageSubresourceLayers layers{tex->GetImageAspect(), 0, 0, 1};
			VkBufferImageCopy region{};
			region.bufferOffset = depth ? 0 : area() * 4;
			region.imageSubresource = layers;
			region.imageSubresource.aspectMask = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
			region.imageExtent = {width, height, 1};
			tex->GetImageObj()->flagForCurrentCommandBuffer();
			r.barrier_image<accesses, R::TRANSFER_READ>(tex, layers, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			vkCmdCopyImageToBuffer(cmd, tex->GetImageObj()->m_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pixels.buffer, 1, &region);
			r.barrier_image<R::TRANSFER_READ, accesses>(tex, layers, tex->GetDefaultLayout());
			r.barrier_bufferRange<R::TRANSFER_WRITE, R::HOST_READ>(pixels.buffer, region.bufferOffset, area() * 4);
			pending = r.GetCurrentCommandBufferId();
		}

		bool matches(LatteTextureViewVk* shadow) const
		{
			return shadow && shadow->baseTexture && uint32(shadow->baseTexture->physAddress) == target;
		}

		void lighting(VulkanRenderer& r, VkCommandBuffer cmd, LatteTextureViewVk* shadow, bool patched)
		{
			using namespace BotwShadows;
			if (!tracing && profile && meter.open && !meter.measuring)
			{
				meter.startLighting(r, cmd);
				meter.endDispatch(cmd, false);
			}
			if (tracing && (!matched || !recording) && (!patched || scene.failed || failed || !recording || batches.empty() || !matches(shadow)))
				status = !patched ? Status::Shader : (scene.failed || failed) ? Status::Scene : Status::Waiting;
			if (recording && dump && !matched && (batches.empty() || !matches(shadow)) && frame % 120 == 0)
				cemuLog_log(LogType::Force, "BOTW shadow capture: unmatched draws={} z={:x} t8={:x}", batches.size(), target, shadow && shadow->baseTexture ? uint32(shadow->baseTexture->physAddress) : 0);
			if (!recording || matched) return;
			if (shadow && shadow->baseTexture)
			{
				solarAddress = uint32(shadow->baseTexture->physAddress);
				solarFrame = frame;
			}
			if (batches.empty() || !matches(shadow)) return;
			r.draw_endRenderPass();
			matched = true;
			if (tracing && patched)
			{
				meter.startLighting(r, cmd);
				hasMask = scene.dispatch(r, cmd, source(), coordinates(), materials, batches, used, lights,
					r.m_state.currentViewport, dump, completeLayers());
				meter.endDispatch(cmd, hasMask);
				status = hasMask ? Status::Soft : Status::Scene;
			}
			materials.releaseReferences();
			if (!dump) return;
			memoryBarrier(cmd, VK_PIPELINE_STAGE_TRANSFORM_FEEDBACK_BIT_EXT, VK_ACCESS_TRANSFORM_FEEDBACK_WRITE_BIT_EXT,
				VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
			pending = r.GetCurrentCommandBufferId();
			std::error_code ec;
			if (!fs::remove(ActiveSettings::GetUserDataPath("shadow-capture.on"), ec))
			{
				// A read-only trigger must never turn into an unbounded dump.
				dump = false;
				matched = false;
				recording = false;
				triggerFailed = true;
				return;
			}
			// T6 is a separate, downsampled texture. Use the full G-buffer
			// depth tracked with the main camera, before lighting consumes it.
			auto v = r.m_state.currentViewport;
			cemuLog_log(LogType::Force, "BOTW lighting viewport {} {} {} {}, camera {}x{}", v.x, v.y, v.width, v.height, BotwMotion::W, BotwMotion::H);
			sint32 mapWidth, mapHeight;
			shadow->GetBaseImage()->GetEffectiveSize(mapWidth, mapHeight, 0);
			cemuLog_log(LogType::Force, "BOTW solar T8 effective size {}x{}", mapWidth, mapHeight);
			auto* depth = BotwMotion::depth;
			if (!depth || BotwMotion::frame != frame)
			{
				cemuLog_log(LogType::Force, "BOTW shadow geometry: no matching camera");
				return;
			}
			camera = BotwMotion::vp;
			viewport = BotwMotion::viewport;
			jitter = BotwMotion::Hud::enabled ? BotwMotion::Hud::jitter : glm::vec2(0);
			eye = BotwMotion::eye;
			auto* tex = depth->GetBaseImage();
			auto format = tex->GetFormat();
			cemuLog_log(LogType::Force, "BOTW camera depth format {}", uint32(format));
			if (format != VK_FORMAT_D32_SFLOAT && format != VK_FORMAT_D32_SFLOAT_S8_UINT && format != VK_FORMAT_D24_UNORM_S8_UINT) return;
			sint32 w, h;
			tex->GetEffectiveSize(w, h, 0);
			if (w <= 0 || h <= 0 || uint64(w) * h > 16 * 1024 * 1024) return;
			const uint64 bytes = uint64(w) * h * 16 + 4 + (hasMask ? scene.probeCount * 12 : 0);
			if (pixels.size < bytes)
			{
				pixels.release(device);
				if (!pixels.allocate(r, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) return;
			}
			width = w;
			height = h;
			depthFormat = uint32(format);
			copyImage(r, cmd, tex, true);
		}

		void finishLighting(VulkanRenderer& r, VkCommandBuffer cmd)
		{
			meter.finish(cmd);
			if (recording && dump && matched && width && hasMask)
			{
				r.draw_endRenderPass();
				if (auditMaps)
					memoryBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
						VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
				pending = r.GetCurrentCommandBufferId();
				probes = scene.probeCount;
				VkBufferCopy copy{0, area() * 8, area() * 4 + 4 + probes * 12};
				vkCmdCopyBuffer(cmd, scene.diagnostic.buffer, pixels.buffer, 1, &copy);
				VkBufferCopy visibility{0, copy.dstOffset + copy.size, area()*4};
				vkCmdCopyBuffer(cmd, scene.mask.buffer, pixels.buffer, 1, &visibility);
				r.barrier_bufferRange<VulkanRenderer::TRANSFER_WRITE, VulkanRenderer::HOST_READ>(pixels.buffer, visibility.dstOffset, visibility.size);
				r.barrier_bufferRange<VulkanRenderer::TRANSFER_WRITE, VulkanRenderer::HOST_READ>(pixels.buffer, copy.dstOffset, copy.size);
			}
		}

		void color(VulkanRenderer& r, VkCommandBuffer cmd, LatteTextureViewVk* view)
		{
			if (!recording || !matched || !dump || !width || colorFormat || !view || view->firstSlice || view->firstMip) return;
			auto* tex = view->GetBaseImage();
			sint32 w, h;
			tex->GetEffectiveSize(w, h, 0);
			if (w < width || h < height || tex->GetFormat() != VK_FORMAT_A2B10G10R10_UNORM_PACK32) return;
			r.draw_endRenderPass();
			colorFormat = uint32(tex->GetFormat());
			copyImage(r, cmd, tex, false);
		}

		void collect();
	};
	inline Capture capture;

	inline void Capture::collect()
	{
		std::vector<std::array<uint64, 2>> results(batches.size());
		if (queryResults(device, queries, 0, uint32(results.size()), results.size() * sizeof(results[0]),
			results.data(), sizeof(results[0]), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
		{
			cemuLog_log(LogType::Force, "BOTW shadow geometry: query failure");
			return;
		}
		std::ofstream log, data;
		if (dump)
		{
			auto folder = ActiveSettings::GetUserDataPath("shadow-captures");
			std::error_code ec;
			fs::create_directories(folder, ec);
			const auto id = fmt::format("{}-{}", std::chrono::system_clock::now().time_since_epoch().count(), frame);
			log.open(folder / (id + ".tsv"));
			data.open(folder / (id + ".bin"), std::ios::binary);
			log << std::setprecision(15);
			auto matrix = [&](const glm::dmat4& m) {
				for (unsigned i = 0; i < 16; ++i) log << '\t' << m[i % 4][i / 4];
				log << '\n';
			};
			log << "C\t" << frame << '\t' << width << '\t' << height << '\t' << depthFormat << '\t' << colorFormat
				<< '\t' << viewport.x << '\t' << viewport.y << '\t' << viewport.z << '\t' << jitter.x << '\t' << jitter.y
				<< '\t' << eye.x << '\t' << eye.y << '\t' << eye.z;
			matrix(camera);
			for (uint32 i = 0; i < 3; ++i)
			{
				const auto& l = lights[i];
				log << "L\t" << i << '\t' << l.block << '\t' << l.halfZ << '\t' << l.axis.x << '\t' << l.axis.y << '\t' << l.axis.z;
				matrix(l.vp);
			}
			if (width) data.write(static_cast<char*>(pixels.mapped), area() * (colorFormat ? 8 : 4));
			for (const auto& o : observedDraws)
				log << "O\t" << o.layer << '\t' << std::hex << o.mesh << '\t' << o.vs << '\t' << o.ps << std::dec << '\n';
		}
		uint32 total = 0, overflow = 0, invalid = 0, inactive = 0;
		for (size_t i = 0; i < batches.size(); ++i)
		{
			const auto& b = batches[i];
			const auto [written, needed] = results[i];
			if (written != needed || written > b.capacity) { ++overflow; continue; }
			const auto* vertices = static_cast<const glm::vec4*>(clip.mapped) + 3 * b.first;
			if (dump)
			{
				log << "D\t" << b.layer << '\t' << std::hex << b.vs << '\t' << b.ps << std::dec << '\t' << b.topology
					<< '\t' << b.count << '\t' << b.instances << '\t' << b.continued << '\t' << written << '\t' << needed
					<< '\t' << b.group << '\t' << b.included << '\t' << std::hex << b.mesh << '\t'
					<< (alphaGroup(b.group) ? materials.entries[b.primary()].address : 0) << std::dec << '\t' << b.threshold
					<< '\t' << b.uvStride() << '\t' << std::hex << (b.secondary() ? materials.entries[b.secondary()-1].address : 0) << std::dec
					<< '\t' << bool(b.material & StrictAlpha) << '\t' << b.capacity << '\n';
				data.write(reinterpret_cast<const char*>(vertices), written * 48);
				if (alphaGroup(b.group))
					data.write(static_cast<const char*>(uv.mapped) + 24ull * b.uvFirst, written * 24 * b.uvStride());
			}
			const auto& inverse = lights[b.layer].inverse;
			for (uint32 t = 0; t < written; ++t)
			{
				// Some instanced programs suppress unused slots with a collapsed
				// primitive at (0,0,z,0). It still consumes a primitive index.
				auto* p = vertices + t * 3;
				if (vertexOpacity(b.vs) && p[0] == p[1] && p[0] == p[2] && p[0].x == 0 && p[0].y == 0 && p[0].w == 0)
				{
					++inactive;
					continue;
				}
				glm::vec3 world[3];
				bool valid = true;
				for (int v = 0; v < 3; ++v)
				{
					auto h = inverse * glm::dvec4(vertices[t * 3 + v]);
					if (!std::isfinite(h.w) || std::abs(h.w) < 1e-8) { valid = false; break; }
					world[v] = glm::vec3(glm::dvec3(h) / h.w);
					for (int n = 0; n < 3; ++n)
						if (!std::isfinite(world[v][n]) || std::abs(world[v][n]) > 100000) valid = false;
				}
				if (!valid) { ++invalid; continue; }
				++total;
			}
		}
		if (dump)
		{
			log << "S\t" << total << '\t' << invalid << '\t' << overflow << '\t' << skipped << '\t' << (hasMask && width)
				<< '\t' << omitted << '\t' << inactive << '\t' << probes << '\t' << BotwShadows::active.rayDistance
				<< '\t' << (BotwShadows::active.trace() ? BotwShadows::active.samples : 1)
				<< '\t' << (BotwShadows::active.trace() ? BotwShadows::active.radius : 0) << '\t' << completeLayers() << '\n';
			if (hasMask && width)
			{
				auto* result = static_cast<uint32*>(pixels.mapped) + area() * 2;
				auto* visibility = result + area() + 1 + probes*3;
				uint32 hits = 0, alphaHits = 0, through = 0, trusted = 0, partial = 0;
				for (uint64 i = 0; i < area(); ++i)
				{
					const uint32 weight = unpackCoverage(result[i], visibility[i]);
					partial += weight != 0 && weight != 127;
					hits += (result[i] & 3u) == 1u;
					const uint32 face = (result[i] & 0x3fffffffu) >> 3;
					const uint32 opaque = used[Rigid] + used[Deformed];
					alphaHits += (face > opaque && face <= opaque + used[Cutout]) || face > opaque + used[Cutout] + used[FarOpaque];
					trusted += (visibility[i] & 32768u) != 0;
					through += (result[i] & 4u) != 0;
				}
				data.write(reinterpret_cast<const char*>(result), area() * 4);
				if (probes) data.write(reinterpret_cast<const char*>(result + area() + 1), probes * 12);
				data.write(reinterpret_cast<const char*>(visibility), area()*4);
				cemuLog_log(LogType::Force, "BOTW RayQuery test hit={} miss={} occluded={}/{} cutoutHits={} alphaRejectedRays={} omitted={} trusted={} partial={}",
					(result[area()] & 5) == 5, (result[area()] & 6) == 4, hits, area(), alphaHits, through, omitted, trusted, partial);
			}
			data.close();
			log.close();
			cemuLog_log(LogType::Force, "BOTW shadow capture: frame={} draws={} triangles={} inactive={} invalid={} overflow={} skipped={} depth={} color={} saved={}",
				frame, batches.size(), total, inactive, invalid, overflow, skipped, depthFormat, colorFormat, data.good() && log.good());
		}
	}

	void shutdown()
	{
		capture.release();
		meter.release();
		scene.release();
		feedback = diagnostics = tracing = cutouts = profile = auditMaps = false;
	}
}
