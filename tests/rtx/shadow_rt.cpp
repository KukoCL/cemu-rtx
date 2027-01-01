#include "Common/precompiled.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwShadowDevice.h"
#include <cassert>

int main()
{
	using namespace BotwShadowRT;
	assert(opaque(0x4bb6941b27060105ULL));
	assert(opaque(0x48328e60d0a4b946ULL));
	assert(opaque(0x6be0c28d25ef3b56ULL));
	assert(!opaque(0xd3311f77a58ed122ULL));
	assert(!candidate(0x84e1ede2f764fb8fULL));
	cutouts = true;
	assert(candidate(0x84e1ede2f764fb8fULL));
	assert(candidate(0xd3311f77a58ed122ULL));
	assert(alphaUnit(0x19838db2b183a521ULL) == 6);
	assert(alphaUnit(0x1983ddb2b093a51fULL) == 1);
	assert(alphaUnit(0x3962efb2b0f3a54bULL) == 3);
	assert(alphaUnit(0xe4ae31755e21729cULL) < 0);
	assert(!candidate(0x1fe27b81a821ccc8ULL));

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
	for (int taps : {4, 5, 6})
	{
		auto source = sampler + "void main() {\n";
		for (int i = 0; i < taps; ++i) source += "texture(textureUnitPS8, vec4(0));\n";
		source += "}";
		const auto original = source;
		assert(patchLighting(source) == (taps == 5));
		if (taps != 5) assert(source == original);
		else
		{
			assert(source.find("texture(textureUnitPS8, coord)") != std::string::npos);
			assert(source.find("texture(textureUnitPS8, vec4") == std::string::npos);
			assert(source.find("if (value == 1u) return 0.0") != std::string::npos);
			assert(source.find("return nativeVisibility") != std::string::npos);
			assert(!patchLighting(source));
		}
	}
}
