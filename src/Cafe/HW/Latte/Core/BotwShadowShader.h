#pragma once

#include "config/BotwShadows.h"

namespace BotwShadows
{
	// Directional PCSS for BOTW's orthographic cascades. Gather the raw depths
	// once and reuse the comparisons for both blocker search and final coverage.
	inline constexpr std::string_view SoftShadows = R"glsl(
vec4 labDistanceSquared(vec2 d)
{
	// textureGather order relative to the lower-left texel of each quad.
	vec4 x = d.x + vec4(0, 1, 1, 0);
	vec4 y = d.y + vec4(1, 1, 0, 0);
	return x*x + y*y;
}

float labShadow(vec4 p)
{
	ivec3 dims = textureSize(textureUnitPS8, 0);
	vec2 size = vec2(dims.xy);
	vec2 uv = p.xy * size;
	float layer = clamp(roundEven(p.z), 0.0, float(dims.z - 1));
	vec2 origin = floor(uv - 0.5) - 3.0;
	vec2 delta = origin + 0.5 - uv;
	vec4 blocked[16];
	float blockers = 0.0, separation = 0.0;
	for (int i = 0; i < 16; ++i)
	{
		vec2 offset = vec2(i % 4, i / 4) * 2.0;
		vec2 base = origin + offset;
		vec4 depth = textureGather(textureUnitPS8, vec3((base + 1.0) / size, layer), 0);
		// The game's reference already includes its normal and cascade bias.
		// Mirror LEQUAL. The raw Vulkan sampler returns 1 outside the map.
		vec4 gap = max(p.w - depth, vec4(0.0));
		blocked[i] = vec4(greaterThan(gap, vec4(0.0)));
		vec4 w = max(1.0 - labDistanceSquared(delta + offset) / 16.0, vec4(0.0));
		w *= w;
		blockers += dot(w, blocked[i]);
		separation += dot(w, gap);
	}
	if (blockers <= 0.0)
		return 1.0;

	// Approximate angular light size in normalized shadow depth. Projected
	// texel density falls with each cascade. Limit support to the gathered disk.
	float spread = (separation / blockers) * size.x * 0.10 * exp2(-layer);
	float radius2 = min(16.0, 1.5625 + spread * spread);
	float shadow = 0.0, total = 0.0;
	for (int i = 0; i < 16; ++i)
	{
		vec2 offset = vec2(i % 4, i / 4) * 2.0;
		vec4 w = max(1.0 - labDistanceSquared(delta + offset) / radius2, vec4(0.0));
		w *= w;
		shadow += dot(w, blocked[i]);
		total += dot(w, vec4(1.0));
	}
	return clamp(1.0 - shadow / total, 0.0, 1.0);
}
)glsl";

	// A compact, separable biweight kernel anchored to shadow texels.
	// Weights reach zero with zero slope when the footprint changes by a
	// texel. No per-frame noise, screen-space blur or history is needed.
	inline constexpr std::string_view WeightedPCF = R"glsl(
float labShadow(vec4 p)
{
	vec2 size = vec2(textureSize(textureUnitPS8, 0).xy);
	vec2 uv = p.xy * size;
	vec2 centre = floor(uv) + 0.5;
	float sum = 0.0, total = 0.0;
	for (int y = -labRadius; y <= labRadius; ++y)
	for (int x = -labRadius; x <= labRadius; ++x)
	{
		vec2 tap = centre + vec2(x, y);
		vec2 d = (tap - uv) / (float(labRadius) + 0.5);
		vec2 w = max(vec2(0.0), 1.0 - d*d);
		float weight = w.x*w.x * w.y*w.y;
	// Beyond the map, fade to lit instead of repeating the last occluder.
		float visible = 1.0;
		if (all(greaterThanEqual(tap, vec2(0.0))) && all(lessThan(tap, size)))
			visible = texture(textureUnitPS8, vec4(tap / size, p.zw));
		sum += weight * visible;
		total += weight;
	}
	return clamp(sum / total, 0.0, 1.0);
}
)glsl";


	// Work on a copy. The caller discards it if the decompiler layout changes.
	inline bool PatchShader(std::string& source, bool lighting, const Settings& settings)
	{
		const auto replace = [&](std::string_view key, const std::string& value) {
			size_t pos = 0;
			unsigned count = 0;
			while ((pos = source.find(key, pos)) != std::string::npos)
			{
				source.replace(pos, key.size(), value);
				pos += value.size();
				++count;
			}
			return count;
		};
		if (!lighting)
			return replace("intBitsToFloat(0x3fae8a72)", fmt::format("(intBitsToFloat(0x3fae8a72) / {}.0)", settings.scale)) == 1;

		// z fades projected shadows out over 20 world units, w blends to the
		// distant mask. Move both transitions, leaving cascade matrices and bias alone.
		for (char axis : {'z', 'w'})
		{
			const auto key = fmt::format("uf_blockPS6[53].{}", axis);
			if (replace(key, fmt::format("({} * {}.0 / 100.0)", key, settings.distance)) != 1)
				return false;
		}

		// The four primary taps use the same reference and layer. Request their
		// common centre and compute visibility only once for the Lab filters.
		for (char axis : {'x', 'y'})
		{
			const auto key = fmt::format("uf_blockPS6[53].{}", axis);
			if (replace(key, settings.filter == 2 ? fmt::format("({} / {}.0)", key, settings.scale) : "0.0") != 3)
				return false;
		}
		if (settings.filter == 2)
			return true;

		constexpr std::string_view sample = "texture(textureUnitPS8, ";
		size_t pos = 0;
		for (const char* function : {"labPrimary(", "labReuse(", "labReuse(", "labReuse(", "labShadow("})
		{
			pos = source.find(sample, pos);
			if (pos == std::string::npos)
				return false;
			source.replace(pos, sample.size(), function);
		}
		constexpr std::string_view sampler = "sampler2DArrayShadow textureUnitPS8;";
		if (source.find(sample) != std::string::npos || source.find(sampler) == std::string::npos)
			return false;
		std::string code;
		if (settings.filter == PCSS)
		{
			if (replace(sampler, "sampler2DArray textureUnitPS8;") != 1)
				return false;
			code = SoftShadows;
		}
		else
		{
			code = fmt::format("const int labRadius = {};\n", settings.filter / 2);
			code += WeightedPCF;
		}
		auto main = source.find("void main()");
		if (main == std::string::npos)
			return false;
		code += R"glsl(
float labVisibility;
float labPrimary(vec4 p) { labVisibility = labShadow(p); return labVisibility; }
float labReuse(vec4 unusedCoord) { return labVisibility; }
)glsl";
		source.insert(main, code);
		return true;
	}
}
