// Compile every compute variant with the same Vulkan/SPIR-V targets as Cemu.
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwShadowRay.glsl.h"
#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <cstdio>
#include <string>

static bool check(const std::string& source, bool ray = false)
{
	glslang::TShader shader(EShLangCompute);
	const char* code = source.c_str();
	shader.setStrings(&code, 1);
	shader.setEnvInput(glslang::EShSourceGlsl, EShLangCompute, glslang::EShClientVulkan, 100);
	shader.setEnvClient(glslang::EShClientVulkan, ray ? glslang::EShTargetVulkan_1_2 : glslang::EShTargetVulkan_1_1);
	shader.setEnvTarget(glslang::EShTargetSpv, ray ? glslang::EShTargetSpv_1_4 : glslang::EShTargetSpv_1_3);
	auto flags = EShMessages(EShMsgSpvRules | EShMsgVulkanRules);
	glslang::TProgram program;
	program.addShader(&shader);
	if (!shader.parse(GetDefaultResources(), 450, false, flags) || !program.link(flags))
	{
		std::fprintf(stderr, "%s%s\n", shader.getInfoLog(), program.getInfoLog());
		return false;
	}
	std::vector<unsigned> words;
	glslang::GlslangToSpv(*program.getIntermediate(EShLangCompute), words);
	return !words.empty();
}

int main()
{
	glslang::InitializeProcess();
	bool ok = check(reconstructShader) && check(solarHistoryShader);
	for (int variant = 0; variant < 8; ++variant)
	{
		std::string source = solarShader;
		auto pos = source.find('\n') + 1;
		if (variant & 1) source.insert(pos, "#define MATERIAL_COUNT 64\n");
		if (variant & 2) source.insert(pos, "#define FILTER\n");
		if (variant & 4) source.insert(pos, "#define CAPTURE\n");
		if ((variant & 5) == 5) source.insert(pos, "#define MATERIAL_PROBES\n");
		ok &= check(source, true);
	}
	glslang::FinalizeProcess();
	return ok ? 0 : 1;
}
