#pragma once
#include "config/BotwShadows.h"
#include "VulkanAPI.h"

// Initialized on device creation, before the game shader cache is opened.
// Shader workers only read these flags. Never persist an instrumented shader.
class VulkanRenderer;
namespace BotwShadowRT
{
	inline bool feedback{}, diagnostics{}, tracing{}, profile{};
	inline VkDescriptorSetLayout visibilityLayout{};
	inline bool onlyRays{}, cutouts{}, auditMaps{};
	// Keep separate budgets so a forest cannot evict the animated meshes.
	enum Group : uint32 { Rigid, Deformed, Cutout, FarOpaque, FarCutout, GroupCount };
	// Refit can cause severe traversal stalls even with unchanged draw counts.
	inline VkAccelerationStructureBuildGeometryInfoKHR freshBuild(VkAccelerationStructureTypeKHR type)
	{
		VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
		info.type = type;
		info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
		return info;
	}
	inline constexpr uint32 MaxTrianglesByGroup[] = {98304, 196608, 131072, 458752, 98304};
	// A one-based face fits in bits 3..22. The audit owns bits 30..31.
	static_assert([] { uint32 sum = 0; for (auto count : MaxTrianglesByGroup) sum += count; return sum < (1u << 20); }());
	// Restore the existing capture format after the readback fence. The raw
	// visibility byte straddles the two words only during a diagnostic frame.
	inline uint32 unpackCoverage(uint32& hit, uint32& visibility)
	{
		const uint32 coverage = (visibility >> 16) & 127u;
		const uint32 rawLow = (hit >> 23) & 127u;
		hit &= ~(127u << 23);
		visibility = (visibility & ~0x007f8000u) | (rawLow << 16) | (coverage ? 32768u : 0u);
		return coverage;
	}
	inline constexpr bool alphaGroup(Group group) { return group == Cutout || group == FarCutout; }
	inline uint32 groupLimit(Group group)
	{
		if ((alphaGroup(group) && !cutouts) || (group >= FarOpaque && !BotwShadows::active.farCascade())) return 0;
		return MaxTrianglesByGroup[group];
	}
	inline uint32 triangleLimit()
	{
		return groupLimit(Rigid) + groupLimit(Deformed) + groupLimit(Cutout) + groupLimit(FarOpaque) + groupLimit(FarCutout);
	}
	inline uint32 uvLimit() { return groupLimit(Cutout) + groupLimit(FarCutout); }
	inline constexpr uint32 MaxMaterials = 64;
	inline uint32 scratchAlignment{};
	inline float timestampPeriod{};
	inline PFN_vkGetBufferDeviceAddress getAddress{};
	inline PFN_vkGetAccelerationStructureDeviceAddressKHR getASAddress{};
	inline PFN_vkCreateAccelerationStructureKHR createAS{};
	inline PFN_vkDestroyAccelerationStructureKHR destroyAS{};
	inline PFN_vkGetAccelerationStructureBuildSizesKHR getSizes{};
	inline PFN_vkCmdBuildAccelerationStructuresKHR buildAS{};
	inline PFN_vkCmdWriteTimestamp timestamp{};
	bool createVisibility(VulkanRenderer& r);
	inline PFN_vkCmdBindTransformFeedbackBuffersEXT bindFeedback{};
	inline PFN_vkCmdBeginTransformFeedbackEXT beginFeedback{};
	inline PFN_vkCmdEndTransformFeedbackEXT endFeedback{};
	inline PFN_vkCmdBeginQueryIndexedEXT beginQuery{};
	inline PFN_vkCmdEndQueryIndexedEXT endQuery{};
	inline PFN_vkGetQueryPoolResults queryResults{};

	// The rigid group is a candidate for reuse, not a promise of immobility.
	// Even these draws can move. Reconstruct all groups from this frame's VS.
	inline bool rigid(uint64 vs)
	{
		return vs == 0x4bb6941b27060105ULL || vs == 0x4bb2141b26860105ULL ||
			   vs == 0xbc2ca9ebf14fdcccULL;
	}

	inline bool opaque(uint64 vs)
	{
		switch (vs)
		{
		case 0x96f90d34063bc546ULL: case 0xc09748fa9bf31604ULL: case 0x6be0c28d25ef3b56ULL:
		case 0x26ee2b945e674797ULL: case 0xdee02bbc68714b0eULL: // bone palette, weights and indices
		case 0x62c5e9b745d067a5ULL: // animated 264-face mesh, opaque depth pass
		case 0x48328e60d0a4b946ULL: case 0xcf7b4053fa866590ULL: case 0x000d1e8d7233d1c1ULL:
		case 0x420ef41bc17cc314ULL: case 0x5a5d903ced34d3a3ULL: case 0x5cf9b6876c47b815ULL:
			return true;
		default:
			return rigid(vs);
		}
	}

	// The terrain stitching skirts and overlapping flat faces are diagnostic
	// only. They are not independent solid occluders.
	inline bool inspectOnly(uint64 vs)
	{
		return vs == 0x81869789e5d8d865ULL || vs == 0x44592c57bbda2c22ULL ||
			vs == 0x73c4f88879b411c4ULL || vs == 0xea9594a87caa59e3ULL;
	}

	inline bool vertexOpacity(uint64 vs)
	{
		return vs == 0xc2fd4eb917682580ULL || vs == 0x6f5649a4b0d4153dULL || vs == 0x5189ae18041f74a8ULL;
	}

	// T0 uses Sem8.xy, vertex opacity and strict >. The other supported
	// programs use Sem0.xy and >=. Volume/dither discards stay native.
	inline int alphaUnit(uint64 ps)
	{
		switch (ps)
		{
		case 0x2df034c8b3dd7b07ULL: case 0xb835fe2bec97be39ULL: case 0xc449aac662e3583dULL: return 0;
		case 0x19838db2b183a521ULL: return 6;
		case 0x1983bdb2b0f3a51bULL: case 0x3962efb2b0f3a54bULL: return 3;
		case 0x1983ddb2b093a51fULL: return 1;
		default: return -1;
		}
	}

	inline bool hasUV(uint64 vs)
	{
		switch (vs)
		{
		case 0x84e1ede2f764fb8fULL: case 0x84e1edded764fb8fULL: case 0x84e1eddf1764fb8fULL:
		case 0x58f6eeaf24611b43ULL: case 0xc25b4a69d8d8bc3eULL: case 0x69b61edf60caba3eULL:
		case 0x4372f93c5e1c8676ULL: case 0x4373092a5e1c8476ULL: case 0x436eb93c5e1c8676ULL:
		case 0x4374013c5e1c8676ULL: case 0x4374012a5e1c8476ULL: case 0x4372f92a5e1c8476ULL:
		case 0xd3311f77a58ed122ULL: case 0xa30a00d7fa95056cULL: case 0x63d02b1bb11a30a2ULL:
		case 0x75e86577bdc1e185ULL: case 0x22b25b8f1006fb50ULL: case 0x22ad3b8f10177b50ULL:
		case 0x22ad3b8f1006fb50ULL:
		case 0xa4db7b23fa220b25ULL: // T1 alpha-tested mesh entering the second solar cascade
			return true;
		default:
			return vertexOpacity(vs);
		}
	}

	inline bool candidate(uint64 vs)
	{
		return opaque(vs) || (cutouts && hasUV(vs)) || (diagnostics && inspectOnly(vs));
	}

	// The lighting pass uses four taps and one transition to another cascade.
	// Substitute visibility at those five sites, never multiply finished lighting.
	inline bool patchLighting(std::string& source)
	{
		constexpr std::string_view sample = "texture(textureUnitPS8, ";
		auto main = source.find("void main()");
		if (main == std::string::npos || source.find("sampler2DArrayShadow textureUnitPS8;") == std::string::npos)
			return false;
		std::string patched = source;
		auto pos = main;
		for (int i = 0; i < 5; ++i)
		{
			pos = patched.find(sample, pos);
			if (pos == std::string::npos) return false;
			patched.replace(pos, sample.size(), "labSolarVisibility(");
		}
		if (patched.find(sample, pos) != std::string::npos) return false;
		// BOTW Graphics ships this pass as GLSL 4.20. A storage block
		// needs 4.30. Change only the instrumented copy of that shader.
		const auto version = patched.find("#version 420");
		if (version < main) patched.replace(version, 12, "#version 430");
		std::string helper = R"glsl(
#ifdef AUDIT_MAPS
layout(set=2, binding=1, std430) buffer SolarAudit { uint audit[]; };
#endif
layout(set=2, binding=0, std430) readonly buffer SolarMask { uint solar[]; };
layout(push_constant) uniform SolarSize { uvec4 resolution; };
float labSolarVisibility(vec4 coord)
{
	// Take the implicit-derivative sample before divergent per-pixel branches.
	float nativeVisibility = texture(textureUnitPS8, coord);
	if (resolution.x != 0u) {
		uvec2 p = uvec2(gl_FragCoord.xy * vec2(resolution.xy) / vec2(resolution.z & 0x7fffffffu,resolution.w));
		if (all(lessThan(p, resolution.xy))) {
#ifdef AUDIT_MAPS
			// Record the actual five T8 comparisons before replacement.
			if ((resolution.z & 0x80000000u) != 0u)
				atomicOr(audit[p.y * resolution.x + p.x], nativeVisibility < .5 ? 0x40000000u : 0x80000000u);
#endif
			uint value = solar[p.y * resolution.x + p.x];
			float visibility = float(value & 255u) / 255.0;
			float fade = float((value >> 8) & 127u) / 127.0;
			// Keep ray hits even at the edge of the captured geometry. Only
			// the ability of a miss to remove a map shadow needs to fade.
			float coverage = float((value >> 16) & 127u) / 127.0;
			float hybrid = mix(min(nativeVisibility, visibility), visibility, coverage);
			return mix(nativeVisibility, hybrid, fade);
		}
	}
	return nativeVisibility;
}
)glsl";
		if (auditMaps) helper.insert(0, "#define AUDIT_MAPS\n");
		patched.insert(main, helper);
		source.swap(patched);
		return true;
	}

	inline bool instrument(std::string& source, uint64 vs = 0)
	{
		// Capture homogeneous guest coordinates, before the optional Z remap.
		constexpr std::string_view position = "#define SET_POSITION(_v) gl_Position = _v";
		const auto macro = source.find(position);
		const auto main = source.find("void main()");
		if (macro == std::string::npos || main == std::string::npos || macro >= main ||
			source.find("#define V2G_LAYOUT") != std::string::npos)
			return false;
		const auto version = source.find("#version 430");
		if (version == std::string::npos || source.find("shadowClip") != std::string::npos) return false;
		if (hasUV(vs))
		{
			// The export can occur before OR after SET_POSITION. Read the
			// final interpolant at the end of main, after all guest exports.
			auto end = source.rfind('}');
			auto assignment = source.find("passParameterSem0 = ", main);
			if (end == std::string::npos || assignment >= end || source.find("return", main) != std::string::npos ||
				source.find("out vec4 passParameterSem0;") == std::string::npos) return false;
			if (vertexOpacity(vs))
			{
				for (auto name : {"passParameterSem4 = ", "passParameterSem7 = ", "passParameterSem8 = "})
					if (source.find(name, main) >= end) return false;
				source.insert(end, "\nshadowUV = passParameterSem8;\n"
					"shadowFactors = vec4(passParameterSem0.w, passParameterSem7.w, passParameterSem4.x, 0.0);\n");
				source.insert(main, "layout(location=14, xfb_buffer=1, xfb_offset=0, xfb_stride=32) out vec4 shadowUV;\n"
					"layout(location=13, xfb_buffer=1, xfb_offset=16, xfb_stride=32) out vec4 shadowFactors;\n");
			}
			else
			{
				source.insert(end, "\nshadowUV = passParameterSem0.xy;\n");
				source.insert(main, "layout(location=14, xfb_buffer=1, xfb_offset=0, xfb_stride=8) out vec2 shadowUV;\n");
			}
		}
		source.replace(version, 12, "#version 450");
		source.insert(main, "layout(location=15, xfb_buffer=0, xfb_offset=0, xfb_stride=16) out vec4 shadowClip;\n");
		source.insert(macro + position.size(), "; shadowClip = gl_Position");
		return true;
	}

	struct Features
	{
		VkPhysicalDeviceTransformFeedbackFeaturesEXT xfb{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT};

		VkPhysicalDeviceBufferDeviceAddressFeatures addresses{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
		VkPhysicalDeviceAccelerationStructureFeaturesKHR structures{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
		VkPhysicalDeviceRayQueryFeaturesKHR rays{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
		VkPhysicalDeviceDescriptorIndexingFeatures indexing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};

		void enable(VkPhysicalDevice gpu, uint64 title, const VkQueueFamilyProperties& family, VkDeviceCreateInfo& info, std::vector<const char*>& extensions)
		{
			feedback = tracing = diagnostics = cutouts = onlyRays = profile = auditMaps = false;
			if (!BotwRtxMode::IsBotw(title))
				return;
			const auto flag = std::getenv("CEMU_BOTW_SHADOW_CAPTURE");
			diagnostics = flag && std::string_view(flag) == "1";
			const auto mode = std::getenv("CEMU_BOTW_SHADOW_RT");
			const auto settings = BotwShadows::Read();
			const bool requested = settings.trace() && (!mode || std::string_view(mode) != "0");
			if (settings.trace())
				BotwShadows::status = requested ? BotwShadows::Status::Unsupported : BotwShadows::Status::Disabled;
			if (settings.trace() && !requested)
				cemuLog_log(LogType::Force, "BOTW shadows: Ray Query disabled for this session, using shadow maps");
			const auto timing = std::getenv("CEMU_BOTW_SHADOW_PROFILE");
			profile = timing && std::string_view(timing) == "1";
			timestampPeriod = 0;
			if (profile && family.timestampValidBits == 64)
			{
				VkPhysicalDeviceProperties props{};
				vkGetPhysicalDeviceProperties(gpu, &props);
				timestampPeriod = props.limits.timestampPeriod;
			}
			if (!diagnostics && !requested)
				return;

			uint32 count{};
			if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr) != VK_SUCCESS)
				return;
			std::vector<VkExtensionProperties> available(count);
			if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, available.data()) != VK_SUCCESS)
				return;
			auto has = [&](std::string_view name) {
				return std::ranges::any_of(available, [&](const auto& e) { return name == e.extensionName; });
			};
			if (!has(VK_EXT_TRANSFORM_FEEDBACK_EXTENSION_NAME))
				return;
			VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &xfb};
			vkGetPhysicalDeviceFeatures2(gpu, &features);
			VkPhysicalDeviceTransformFeedbackPropertiesEXT limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT};
			VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &limits};
			vkGetPhysicalDeviceProperties2(gpu, &props);
			if (!xfb.transformFeedback || (diagnostics && !limits.transformFeedbackQueries) ||
				limits.maxTransformFeedbackBufferSize < 48ull * 1024 * 1024 || limits.maxTransformFeedbackBufferDataStride < 16)
				return;
			xfb.geometryStreams = VK_FALSE;
			xfb.pNext = const_cast<void*>(info.pNext);
			info.pNext = &xfb;
			extensions.push_back(VK_EXT_TRANSFORM_FEEDBACK_EXTENSION_NAME);
			feedback = true;
			const bool uvFeedback = limits.maxTransformFeedbackBuffers >= 2 && limits.maxTransformFeedbackStreamDataSize >= 48 &&
				limits.maxTransformFeedbackBufferDataSize >= 32 && limits.maxTransformFeedbackBufferDataStride >= 32;
			cutouts = diagnostics && uvFeedback;
			onlyRays = diagnostics && mode && std::string_view(mode) == "only";
			constexpr const char* required[] = { VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
				VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME };
			VkFormatProperties positions{};
			vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_R32G32B32_SFLOAT, &positions);
			const auto& caps = props.properties.limits;
			const uint32 buffers = 3u + (settings.temporal() ? 3u : 0u) + uint32(diagnostics);
			const auto storage = std::min(caps.maxPerStageDescriptorStorageBuffers, caps.maxDescriptorSetStorageBuffers);
			if (requested && props.properties.apiVersion >= VK_API_VERSION_1_2 && std::ranges::all_of(required, has) &&
				(family.queueFlags & VK_QUEUE_COMPUTE_BIT) && storage >= buffers &&
				caps.maxStorageBufferRange >= (settings.temporal() ? 96u : 48u) * 1024 * 1024 &&
				(positions.bufferFeatures & VK_FORMAT_FEATURE_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR))
			{
				VkPhysicalDeviceAccelerationStructurePropertiesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
				props.pNext = &as;
				vkGetPhysicalDeviceProperties2(gpu, &props);
				features.pNext = &rays;
				rays.pNext = &structures;
				structures.pNext = &addresses;
				addresses.pNext = &indexing;
				vkGetPhysicalDeviceFeatures2(gpu, &features);
				if (rays.rayQuery && structures.accelerationStructure && addresses.bufferDeviceAddress &&
					as.maxPrimitiveCount >= MaxTrianglesByGroup[settings.farCascade() ? FarOpaque : Deformed] &&
					as.maxInstanceCount >= (settings.farCascade() ? GroupCount : FarOpaque) && as.maxGeometryCount >= 1)
				{
					cutouts = storage > buffers && indexing.shaderSampledImageArrayNonUniformIndexing && uvFeedback && caps.maxPerStageDescriptorSamplers > MaxMaterials &&
						caps.maxPerStageDescriptorSampledImages > MaxMaterials && caps.maxDescriptorSetSamplers > MaxMaterials &&
						caps.maxDescriptorSetSampledImages > MaxMaterials && caps.maxPerStageResources >= MaxMaterials + 11;
					// Only request the bits used. All counts are known at record time.
					indexing = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES, &xfb};
					indexing.shaderSampledImageArrayNonUniformIndexing = cutouts;
					addresses = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES, &xfb, VK_TRUE};
					if (cutouts) addresses.pNext = &indexing;
					structures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &addresses, VK_TRUE};
					info.pNext = &rays;
					extensions.insert(extensions.end(), std::begin(required), std::end(required));
					scratchAlignment = as.minAccelerationStructureScratchOffsetAlignment;
					timestampPeriod = family.timestampValidBits == 64 ? props.properties.limits.timestampPeriod : 0;
					tracing = true;
				}
			}
			info.enabledExtensionCount = uint32(extensions.size());
			info.ppEnabledExtensionNames = extensions.data();
		}
	};

	inline void connect(VkDevice device, VulkanRenderer& r)
	{
		if (profile)
		{
			timestamp = reinterpret_cast<PFN_vkCmdWriteTimestamp>(vkGetDeviceProcAddr(device, "vkCmdWriteTimestamp"));
			queryResults = reinterpret_cast<PFN_vkGetQueryPoolResults>(vkGetDeviceProcAddr(device, "vkGetQueryPoolResults"));
		}
		if (!feedback)
			return;
#define SHADOW_PROC(name, func) name = reinterpret_cast<PFN_##func>(vkGetDeviceProcAddr(device, #func))
		SHADOW_PROC(bindFeedback, vkCmdBindTransformFeedbackBuffersEXT);
		SHADOW_PROC(beginFeedback, vkCmdBeginTransformFeedbackEXT);
		SHADOW_PROC(endFeedback, vkCmdEndTransformFeedbackEXT);
		SHADOW_PROC(beginQuery, vkCmdBeginQueryIndexedEXT);
		SHADOW_PROC(endQuery, vkCmdEndQueryIndexedEXT);
		SHADOW_PROC(queryResults, vkGetQueryPoolResults);
		if (tracing)
		{
			SHADOW_PROC(getAddress, vkGetBufferDeviceAddress);
			SHADOW_PROC(getASAddress, vkGetAccelerationStructureDeviceAddressKHR);
			SHADOW_PROC(createAS, vkCreateAccelerationStructureKHR);
			SHADOW_PROC(destroyAS, vkDestroyAccelerationStructureKHR);
			SHADOW_PROC(getSizes, vkGetAccelerationStructureBuildSizesKHR);
			SHADOW_PROC(buildAS, vkCmdBuildAccelerationStructuresKHR);
			SHADOW_PROC(timestamp, vkCmdWriteTimestamp);
		}
#undef SHADOW_PROC
		feedback = bindFeedback && beginFeedback && endFeedback && (!diagnostics || (beginQuery && endQuery && queryResults));
		tracing = tracing && feedback && getAddress && getASAddress && createAS && destroyAS && getSizes && buildAS && createVisibility(r);
		feedback = feedback && (tracing || diagnostics);
		if (tracing) BotwShadows::status = BotwShadows::Status::Waiting;
		cemuLog_log(LogType::Force, "BOTW shadow geometry: XFB={} capture={} RayQuery={} only={} alpha={} audit={}",
			feedback, diagnostics, tracing, onlyRays, cutouts, auditMaps);
	}
	void shutdown();
}
