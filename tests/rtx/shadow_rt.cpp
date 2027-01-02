#include "Common/precompiled.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwShadowDevice.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwShadowLighting.h"
#include <cassert>
#include <sstream>

int main()
{
	using namespace BotwShadowRT;
	using namespace BotwShadows;
	const auto parse = [](const char* text) {
		std::istringstream data(text);
		return Parse(data);
	};
	assert(parse("v3 0 3 5 100 320 1 2 110").mode == Mode::Soft);
	assert(parse("v3 0 3 5 100 320 1 2 110").radius == 27);
	assert(parse("v3 0 3 5 100 320 2 2 0").radius == 27);
	assert(!parse("").trace() && !parse("v2 0 2 5 125").trace());
	assert(parse("1").mode == Mode::Soft && parse("2").scale == 3);
	assert(parse("v2 1 2 5 125").rayDistance == 80);
	assert(parse("v2 1 3 5 100 160").farCascade());
	assert(!parse("v3 1 2 3 125 80 2 0 27").trace());
	assert(!parse("v3 1 2 3 125 80 3 1 27").trace());
	assert(!parse("v3 1 2 3 125 80 2 1 -1").trace());
	assert(!parse("v3 1 2 3 125 40 2 1 27").trace());
	assert(!parse("v3 0 3 5 100 641 2 2 27").trace());
	for (int units : {320, 480, 640})
	{
		std::istringstream file("v3 0 3 5 100 " + std::to_string(units) + " 2 2 27");
		const auto extended = Parse(file);
		assert(extended.rayDistance == units && extended.farCascade() && extended.temporal());
	}
	for (const char* old : {"v3 0 3 5 100 240 2 2 27", "v3 1 3 5 100 240 2 2 27"})
	{
		const auto saved = parse(old);
		assert(saved.trace() && saved.rayDistance == 240 && saved.samples == 2 && saved.radius == 27);
		std::ostringstream output;
		Write(output, saved);
		assert(output.str() == "v3 0 3 5 100 240 2 2 27\n");
	}
	assert(!parse("v3 1 3 5 100 240 0 2 27").trace());
	for (auto mode : {Mode::Maps, Mode::Soft})
	for (int distance : RayDistances)
	for (int radius : Radii)
	for (int samples : Samples)
	{
		Settings settings{2, PCSS, 125, distance, mode, samples, radius};
		std::stringstream data;
		Write(data, settings);
		auto restored = Parse(data);
		assert(restored.mode == mode && restored.rayDistance == distance);
		assert(restored.scale == 2 && restored.filter == PCSS && restored.distance == 125);
		assert(restored.radius == radius && restored.samples == samples);
		assert(restored.trace() == (mode == Mode::Soft));
		assert(restored.temporal() == (restored.trace() && samples < 16));
		assert(restored.farCascade() == (distance > 80 && mode != Mode::Maps));
	}
	active = parse("v3 0 2 3 125 80 2 1 27");
	assert(groupLimit(FarOpaque) == 0 && groupLimit(FarCutout) == 0);
	active.rayDistance = 120;
	assert(groupLimit(FarOpaque) && !groupLimit(FarCutout));
	assert(opaque(0x4bb6941b27060105ULL));
	assert(opaque(0x48328e60d0a4b946ULL));
	assert(opaque(0x6be0c28d25ef3b56ULL));
	assert(opaque(0x62c5e9b745d067a5ULL));
	assert(!opaque(0xd3311f77a58ed122ULL));
	assert(!candidate(0x84e1ede2f764fb8fULL));
	assert(uvLimit() == 0);
	cutouts = true;
	assert(groupLimit(FarCutout) && triangleLimit() * 48 <= 48 * 1024 * 1024);
	for (int distance : RayDistances)
	{
		active.rayDistance = distance;
		const auto cutoutFaces = groupLimit(Cutout) + groupLimit(FarCutout);
		assert(uvLimit() == 4 * cutoutFaces);
		assert(uvLimit() * 24 <= 24 * 1024 * 1024);
	}
	// Strips and fans restart on the all-ones index, including empty and
	// incomplete runs. Repeated vertices still advance the XFB write offset.
	const uint16 strip[] = {65535, 0, 1, 2, 2, 3, 65535, 4, 5, 65535, 65535, 6, 7, 8, 65535};
	const uint32 fan[] = {0, 65535, 1, 2, 0xffffffffu, 3, 4, 5, 0xffffffffu, 6};
	assert(stripTriangles(strip, std::size(strip)) == 4);
	assert(stripTriangles(strip, 3) == 0);
	assert(stripTriangles(fan, std::size(fan)) == 3);
	assert(stripTriangles(fan, 4) == 2);
	assert(alphaComparison("if (((color).a > uf_alphaTestRef) == false) discard;") == VK_COMPARE_OP_GREATER);
	assert(alphaComparison("if (((color).a >= uf_alphaTestRef) == false) discard;") == VK_COMPARE_OP_GREATER_OR_EQUAL);
	assert(alphaComparison("color.a <= uf_alphaTestRef") == VK_COMPARE_OP_NEVER);
	assert(alphaComparison("a.a > uf_alphaTestRef || b.a >= uf_alphaTestRef") == VK_COMPARE_OP_NEVER);
	for (uint32 layout : {0u, CompositeMaterial})
	for (uint32 comparison : {0u, StrictAlpha})
	{
		const uint32 material = layout | comparison | (MaxMaterials << 8) | (MaxMaterials - 1);
		assert(uint32(float(material)) == material);
		assert((material & 255u) == MaxMaterials - 1 && ((material >> 8) & 255u) == MaxMaterials);
		assert((material & CompositeMaterial) == layout && (material & StrictAlpha) == comparison);
	}
	assert(candidate(0x84e1ede2f764fb8fULL));
	assert(candidate(0xd3311f77a58ed122ULL));
	assert(candidate(0xa4db7b23fa220b25ULL) && hasUV(0xa4db7b23fa220b25ULL));
	assert(alphaUnit(0x19838db2b183a521ULL) == 6);
	assert(alphaUnit(0x1983ddb2b093a51fULL) == 1);
	assert(alphaUnit(0x3962efb2b0f3a54bULL) == 3);
	assert(alphaUnit(0xe4ae31755e21729cULL) < 0);
	assert(!candidate(0x1fe27b81a821ccc8ULL));
	// A dump must retain both audit flags, the full face index, range,
	// filtered sample and reference even when coverage is fractional.
	for (uint32 coverage : {0u, 1u, 63u, 127u})
	for (uint32 raw = 0; raw < 256; ++raw)
	{
		uint32 hit = 0xc07ffffdu | ((raw & 127u) << 23);
		uint32 mask = 0x9b00a651u | ((raw & 128u) << 16) | (coverage << 16);
		assert(unpackCoverage(hit, mask) == coverage);
		assert(hit == 0xc07ffffdu);
		assert(mask == (0x9b002651u | (raw << 16) | (coverage ? 32768u : 0u)));
	}
	for (auto type : {VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR})
	{
		const auto build = freshBuild(type);
		assert(build.type == type && build.mode == VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR);
		assert(!(build.flags & VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR));
		assert(build.srcAccelerationStructure == VK_NULL_HANDLE);
	}

	for (bool remap : {false, true})
	{
		std::string source = "#version 430\n#define SET_POSITION(_v) gl_Position = _v";
		if (remap) source += "; gl_Position.z = (gl_Position.z + gl_Position.w) / 2.0";
		source += "\nvoid main() { SET_POSITION(vec4(1)); }";
		auto uv = source;
		constexpr uint64 leaves = 0x84e1ede2f764fb8fULL;
		assert(!instrument(uv, leaves) && uv == source);
		uv.insert(uv.find("void main"), "layout(location = 0) out vec4 passParameterSem0;\n");
		uv.insert(uv.rfind('}'), "passParameterSem0 = vec4(0.5);");
		auto instanced = uv;
		constexpr uint64 particles = 0xc2fd4eb917682580ULL;
		assert(!instrument(instanced, particles) && instanced == uv);
		instanced.insert(instanced.rfind('}'), "passParameterSem4 = passParameterSem7 = passParameterSem8 = vec4(1);");
		assert(instrument(instanced, particles));
		assert(instanced.find("xfb_offset=16, xfb_stride=32") != std::string::npos);
		assert(instanced.find("shadowUV = passParameterSem8") != std::string::npos);
		assert(instrument(uv, leaves));
		assert(uv.find("xfb_buffer=1, xfb_offset=0, xfb_stride=8") != std::string::npos);
		assert(uv.find("shadowUV = passParameterSem0.xy;") > uv.find("passParameterSem0 = "));
		assert(!instrument(uv, leaves));
		assert(instrument(source));
		assert(source.find("shadowUV") == std::string::npos);
		assert(source.find("xfb_stride=16") != std::string::npos);
		assert(source.find("shadowClip = gl_Position") < source.find("gl_Position.z ="));
		assert(!instrument(source));
	}

	const std::string sampler = "uniform sampler2DArrayShadow textureUnitPS8;\n";
	for (bool audit : {false, true})
	for (int taps : {4, 5, 6})
	for (const char* version : {"", "#version 420\n", "#version 430\n"})
	{
		auto source = version + sampler + "void main() {\n";
		for (int i = 0; i < taps; ++i) source += "texture(textureUnitPS8, vec4(0));\n";
		source += "}";
		const auto original = source;
		assert(patchLighting(source, audit) == (taps == 5));
		if (taps != 5) assert(source == original);
		else
		{
			assert(source.find("#version 420") == std::string::npos);
			assert(source.find("texture(textureUnitPS8, vec4") == std::string::npos);
			assert(source.find("if (resolution.x == 0u) return 1.0;") != std::string::npos);
			assert(source.find("if (any(greaterThanEqual(p, resolution.xy))) return 1.0;") != std::string::npos);
			assert(source.find("return mix(1.0, visibility, fade);") != std::string::npos);
			assert(source.find("nativeVisibility") == std::string::npos);
			assert(!patchLighting(source, audit));
		}
	}
}
