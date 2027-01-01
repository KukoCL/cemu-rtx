#include "Common/precompiled.h"
#include "Cafe/HW/Latte/Core/BotwShadowShader.h"

int main()
{
	using namespace BotwShadows;
	assert(IsLightingPass(0x88133ee405eaae28ULL, 0x000003c000009269ULL));
	assert(IsLightingPass(0xffe0e8c84f6e8da9ULL, 0x000003c000009269ULL));
	assert(!IsLightingPass(0x88133ee405eaae28ULL, 0));

	// Minimal decompiler layout, including the independent previous-cascade tap.
	std::string fixture = "uniform sampler2DArrayShadow textureUnitPS8;\nvoid main() {\n";
	fixture += "float z = uf_blockPS6[53].z, w = uf_blockPS6[53].w;\n";
	for (int i = 0; i < 3; ++i)
		fixture += "vec2(uf_blockPS6[53].x, uf_blockPS6[53].y);\n";
	for (int i = 0; i < 5; ++i)
		fixture += "texture(textureUnitPS8, vec4(0));\n";
	fixture += "}";

	for (int scale : {1, 2, 3})
	for (int distance : {50, 75, 100, 125, 150})
	for (int filter : Filters)
	{
		Settings options{true, scale, filter, distance};
		auto source = fixture;
		assert(PatchShader(source, true, options));
		for (char axis : {'z', 'w'})
			assert(source.find(fmt::format("uf_blockPS6[53].{} * {}.0 / 100.0", axis, distance)) != std::string::npos);
		if (filter == 2)
		{
			assert(source.find("labShadow") == std::string::npos);
			assert(source.find(fmt::format("uf_blockPS6[53].x / {}.0", scale)) != std::string::npos);
		}
		else
		{
			if (filter == PCSS)
			{
				assert(source.find("uniform sampler2DArray textureUnitPS8;") != std::string::npos);
				assert(source.find("textureGather(textureUnitPS8,") != std::string::npos);
				assert(source.find("texture(textureUnitPS8,") == std::string::npos);
				assert(source.find("labRadius") == std::string::npos);
			}
			else
				assert(source.find(fmt::format("labRadius = {};", filter / 2)) != std::string::npos);
			assert(source.ends_with("labPrimary(vec4(0));\nlabReuse(vec4(0));\nlabReuse(vec4(0));\nlabReuse(vec4(0));\nlabShadow(vec4(0));\n}"));
			assert(source.find("uf_blockPS6[53].x") == std::string::npos);
		}
		assert((source.find("sampler2DArrayShadow textureUnitPS8;") != std::string::npos) == (filter != PCSS));
		std::string blur = "intBitsToFloat(0x3fae8a72)";
		assert(PatchShader(blur, false, options));
		assert(blur.ends_with(fmt::format("/ {}.0)", scale)));
	}
	for (int filter : {3, 5, PCSS})
	{
		Settings options{true, 3, filter};
		auto missing = fixture.substr(0, fixture.rfind("texture("));
		assert(!PatchShader(missing, true, options));
		auto extra = fixture + "texture(textureUnitPS8, vec4(0));";
		assert(!PatchShader(extra, true, options));
		auto wrongSampler = fixture.substr(fixture.find("void main"));
		assert(!PatchShader(wrongSampler, true, options));
	}
}
