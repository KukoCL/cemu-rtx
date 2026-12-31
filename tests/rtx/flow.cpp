#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwFlow.glsl.h"
#include <iostream>
int main(){
 glslang::InitializeProcess();
 // Base probe, then both compute stages for each Streamline combination.
 for(int flags=-1;flags<16;++flags){
  std::string src=shader;
  // A non-aligned Ultra Performance input exercises the rounded grid size.
  std::string defines="#define GRID_SIZE "+std::to_string(3*((455+7)/8)*((256+7)/8))+"\n";
  if(flags>=0){
   defines+="#define RTX 1\n";
   if(flags&1) defines+="#define PIXELS 1\n";
   if(flags&2) defines+="#define PACKED 1\n";
   if(flags&4) defines+="#define FG_EDGE_DEPTH 1\n";
   if(flags&8) defines+="#define LEGACY_FLOW 1\n";
  }
  src.insert(src.find('\n')+1,defines);
  const char* code=src.c_str();
  glslang::TShader s(EShLangCompute);
  s.setStrings(&code,1);
  s.setEnvInput(glslang::EShSourceGlsl, EShLangCompute, glslang::EShClientVulkan,100);
  s.setEnvClient(glslang::EShClientVulkan,glslang::EShTargetVulkan_1_1);
  s.setEnvTarget(glslang::EShTargetSpv,glslang::EShTargetSpv_1_3);
  auto messages=EShMessages(EShMsgSpvRules|EShMsgVulkanRules);
  glslang::TProgram p;
  p.addShader(&s);
  if(!s.parse(GetDefaultResources(),450,false,messages)||!p.link(messages)){
   std::cerr<<defines<<s.getInfoLog()<<p.getInfoLog();return 1;
  }
  std::vector<unsigned> words;
  glslang::GlslangToSpv(*p.getIntermediate(EShLangCompute),words);
  if(words.empty() || words.front()!=0x07230203u){ std::cerr<<defines; return 1; }
  std::cout<<"variant="<<flags<<" words="<<words.size()<<std::endl;
 }
 glslang::FinalizeProcess();
}
