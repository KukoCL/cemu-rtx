// Compile the compute and lighting variants with Cemu's Vulkan/SPIR-V targets.
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwShadowLighting.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwShadowRay.glsl.h"
#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <glslang/SPIRV/spirv.hpp>
#include <cstdio>
#include <string>

enum class Variant { Compute, Ray, Lighting, Audit };

static bool check(const std::string& source, Variant variant = Variant::Compute)
{
	const bool ray = variant == Variant::Ray;
	const auto stage = variant == Variant::Lighting || variant == Variant::Audit ? EShLangFragment : EShLangCompute;
	glslang::TShader shader(stage);
	const char* code = source.c_str();
	shader.setStrings(&code, 1);
	shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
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
	glslang::GlslangToSpv(*program.getIntermediate(stage), words);
	if (stage == EShLangFragment)
	{
		// Skip the five-word SPIR-V header. Only the audit may sample T8.
		bool samplesMap = false;
		for (size_t i = 5; i < words.size(); i += words[i] >> spv::WordCountShift)
			samplesMap |= (words[i] & spv::OpCodeMask) == spv::OpImageSampleDrefImplicitLod;
		if (samplesMap != (variant == Variant::Audit))
		{
			std::fprintf(stderr, "Unexpected T8 sampling in solar lighting (audit=%d)\n", variant == Variant::Audit);
			return false;
		}
	}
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
		ok &= check(source, Variant::Ray);
	}
	for (bool audit : {false, true})
	for (const char* version : {"#version 420\n", "#version 430\n"})
	{
		std::string source = version;
		source += "layout(set=1, binding=8) uniform sampler2DArrayShadow textureUnitPS8;\n"
			"layout(location=0) out float light;\nvoid main() { light = 0.0;\n";
		for (int i = 0; i < 5; ++i) source += "light += 0.2 * texture(textureUnitPS8, vec4(0));\n";
		source += "}";
		ok &= BotwShadowRT::patchLighting(source, audit) && check(source, audit ? Variant::Audit : Variant::Lighting);
	}
	glslang::FinalizeProcess();
	return ok ? 0 : 1;
}
