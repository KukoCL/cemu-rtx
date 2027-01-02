#pragma once
#include <string>
#include <string_view>

namespace BotwShadowRT
{
	// The lighting pass uses four taps and one transition to another cascade.
	// Substitute visibility at those five sites, never multiply finished lighting.
	inline bool patchLighting(std::string& source, bool auditMaps)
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
	// A missing or stale mask must not bring back the game's shadows.
	if (resolution.x == 0u) return 1.0;
	uvec2 p = uvec2(gl_FragCoord.xy * vec2(resolution.xy) / vec2(resolution.z & 0x7fffffffu, resolution.w));
#ifdef AUDIT_MAPS
	// Only sample T8 on capture frames, before any divergent bounds check.
	// The comparison is diagnostic and never contributes to the lighting.
	if ((resolution.z & 0x80000000u) != 0u) {
		float tap = texture(textureUnitPS8, coord);
		if (all(lessThan(p, resolution.xy)))
			atomicOr(audit[p.y * resolution.x + p.x], tap < .5 ? 0x40000000u : 0x80000000u);
	}
#endif
	if (any(greaterThanEqual(p, resolution.xy))) return 1.0;
	uint value = solar[p.y * resolution.x + p.x];
	float visibility = float(value & 255u) / 255.0;
	float fade = float((value >> 8) & 127u) / 127.0;
	return mix(1.0, visibility, fade);
}
)glsl";
		if (auditMaps) helper.insert(0, "#define AUDIT_MAPS\n");
		patched.insert(main, helper);
		source.swap(patched);
		return true;
	}
}
