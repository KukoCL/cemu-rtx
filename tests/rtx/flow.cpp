#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwFlow.glsl.h"
#include <iostream>
int main(){
 glslang::InitializeProcess();
 for(int rtx=0;rtx<=1;++rtx){
  std::string src=shader;
  if(rtx) src.insert(src.find('\n')+1,"#define RTX 1\n");
  const char* code=src.c_str();
  glslang::TShader s(EShLangCompute);
  s.setStrings(&code,1);
  s.setEnvInput(glslang::EShSourceGlsl, EShLangCompute, glslang::EShClientVulkan,100);
  s.setEnvClient(glslang::EShClientVulkan,glslang::EShTargetVulkan_1_1);
  s.setEnvTarget(glslang::EShTargetSpv,glslang::EShTargetSpv_1_3);
  auto flags=EShMessages(EShMsgSpvRules|EShMsgVulkanRules);
  glslang::TProgram p;
  p.addShader(&s);
  if(!s.parse(GetDefaultResources(),450,false,flags)||!p.link(flags)){
   std::cerr<<s.getInfoLog()<<p.getInfoLog();return 1;
  }
  std::vector<unsigned> words;
  glslang::GlslangToSpv(*p.getIntermediate(EShLangCompute),words);
  std::cout<<"RTX="<<rtx<<" words="<<words.size()<<std::endl;
 }
 glslang::FinalizeProcess();
}
