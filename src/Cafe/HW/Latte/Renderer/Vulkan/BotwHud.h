#pragma once
// Included in BotwMotion after the resource declarations. The two native-size
// images are independent of the game's attachments. No replacement of its HUD.
namespace Hud {
constexpr auto code=R"glsl(#version 450
layout(local_size_x=8,local_size_y=8) in;
layout(binding=0) uniform sampler2D source;
layout(binding=1,rgba8) uniform image2D clean;
layout(binding=2,rgba8) uniform writeonly image2D overlay;
layout(binding=3,std430) buffer Preview { uvec2 pair[]; };
layout(push_constant) uniform Phase { int phase; };
void main(){
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(p,imageSize(clean)))) return;
    vec4 c=texelFetch(source,p,0);
    if(phase==0){
        imageStore(clean,p,c);
        return;
    }
    vec4 scene=imageLoad(clean,p);
    vec3 diff=abs(scene.rgb-c.rgb);
    // Binary replacement coverage, not the original UI alpha.
    float mask=step(1.5/255.,max(max(diff.r,diff.g),diff.b));
    imageStore(overlay,p,vec4(c.rgb*mask,mask));
    if(phase==2 && all(equal(p%4,ivec2(2))))
        pair[(p.y/4)*((imageSize(clean).x+3)/4)+p.x/4]=uvec2(packUnorm4x8(scene),packUnorm4x8(vec4(c.rgb,mask)));
}
)glsl";
struct Layer {
    VkImage image{};
    VkImageView view{};
    VkDeviceMemory mem{};
};
struct State {
    Layer clean,overlay;
    VkDescriptorSetLayout layout{};
    VkDescriptorPool pool{};
    VkPipelineLayout pl{};
    VkPipeline pipeline{};
    VkShaderModule module{};
    VkDescriptorSet sets[slots]{};
    LatteTextureViewVk* pending{};
    uint64 serial{}, presented=~0ull;
    unsigned count{}, previewIndex{};
    bool initialized{},disabled{},readback{},saved{};
    void destroy(){
        if(auto d=gpu.d){
            vkDestroyPipeline(d,pipeline,nullptr);
            vkDestroyShaderModule(d,module,nullptr);
            vkDestroyPipelineLayout(d,pl,nullptr);
            vkDestroyDescriptorPool(d,pool,nullptr);
            vkDestroyDescriptorSetLayout(d,layout,nullptr);
            for(auto* l:{&clean,&overlay}){
                vkDestroyImageView(d,l->view,nullptr);
                vkDestroyImage(d,l->image,nullptr);
                vkFreeMemory(d,l->mem,nullptr);
            }
        }
        *this={};
    }
    bool init(VulkanRenderer& r){
        auto d=gpu.d;
        VkPhysicalDeviceMemoryProperties props;
        vkGetPhysicalDeviceMemoryProperties(r.GetPhysicalDevice(),&props);
        for(auto* l:{&clean,&overlay}){
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType=VK_IMAGE_TYPE_2D;
            ci.format=VK_FORMAT_R8G8B8A8_UNORM;
            ci.extent={BotwSL::outW,BotwSL::outH,1};
            ci.mipLevels=ci.arrayLayers=1;
            ci.samples=VK_SAMPLE_COUNT_1_BIT;
            ci.usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            if(vkCreateImage(d,&ci,nullptr,&l->image)) return false;
            VkMemoryRequirements req;
            vkGetImageMemoryRequirements(d,l->image,&req);
            for(unsigned i=0;i<props.memoryTypeCount;i++)
                if((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)){
                    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
                    if(vkAllocateMemory(d,&ai,nullptr,&l->mem)) return false;
                    break;
                }
            if(!l->mem || vkBindImageMemory(d,l->image,l->mem,0)) return false;
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image=l->image;
            vi.viewType=VK_IMAGE_VIEW_TYPE_2D;
            vi.format=ci.format;
            vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            if(vkCreateImageView(d,&vi,nullptr,&l->view)) return false;
        }
        constexpr auto stage=VK_SHADER_STAGE_COMPUTE_BIT;
        VkDescriptorSetLayoutBinding b[]={{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,stage},
            {1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,stage},{2,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,stage},
            {3,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,stage}};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,4,b};
        if(vkCreateDescriptorSetLayout(d,&li,nullptr,&layout)) return false;
        VkDescriptorPoolSize sizes[]={{b[0].descriptorType,slots},{b[1].descriptorType,2*slots},{b[3].descriptorType,slots}};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,slots,3,sizes};
        if(vkCreateDescriptorPool(d,&pi,nullptr,&pool)) return false;
        for(auto& set:sets){
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,pool,1,&layout};
            if(vkAllocateDescriptorSets(d,&ai,&set)) return false;
        }
        VkPushConstantRange range{stage,0,4};
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,1,&layout,1,&range};
        if(vkCreatePipelineLayout(d,&pli,nullptr,&pl)) return false;
        auto words=BotwCompileMotion(code);
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,nullptr,0,words.size()*4,words.data()};
        if(words.empty()||vkCreateShaderModule(d,&mi,nullptr,&module)) return false;
        VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pc.layout=pl;
        pc.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,stage,module,"main"};
        return vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&pc,nullptr,&pipeline)==VK_SUCCESS;
    }
};
inline State state;
inline bool enabled{},capture{};
inline glm::vec2 jitter{},oldJitter{};
inline uint32 shifted{},depthOnly{},phases{};
inline std::ofstream log;
inline float halton(unsigned n,unsigned base){
    float f=1.f,v=0;
    while(n){ f/=base; v+=f*(n%base); n/=base; }
    return v-.5f;
}
inline void begin(bool active,bool diagnostic){
    enabled=active;
    capture=diagnostic;
    shifted=depthOnly=0;
    state.pending=nullptr;
    // Eight samples per output pixel. Offsets are in input framebuffer pixels.
    phases=uint32(std::round(8.0*BotwSL::outW*BotwSL::outH/(double(W)*H)));
    unsigned n=1+frame%phases;
    jitter=active?glm::vec2(halton(n,2),halton(n,3)):glm::vec2(0);
}
inline bool shiftedViewport{};
inline void restore(VkCommandBuffer cmd,const VkViewport& v){
    if(shiftedViewport) vkCmdSetViewport(cmd,0,1,&v);
    shiftedViewport=false;
}
inline bool shift(VkCommandBuffer cmd,CachedFBOVk* fb,const VkViewport& v){
    if(!enabled || !depth || last==frame || !fb || fb->depthBuffer.texture!=depth ||
       std::abs(v.width-W)>.01f || std::abs(std::abs(v.height)-H)>.01f ||
       LatteGPUState.contextRegister[mmSQ_VTX_UNIFORM_BLOCK_START+8]!=2335) return false;
    auto moved=v;
    moved.x+=jitter.x;
    moved.y+=jitter.y;
    if(!shiftedViewport) vkCmdSetViewport(cmd,0,1,&moved);
    shiftedViewport=true;
    ++shifted;
    if(!fb->calculateNumColorBuffers()) ++depthOnly;
    return true;
}

inline void collectPreview(VulkanRenderer& r){
    if(!state.readback) return;
    auto& s=gpu.ring[state.previewIndex];
    if(!r.HasCommandBufferFinished(s.cmd)) return;
    std::ofstream file(ActiveSettings::GetUserDataPath(trace?"dlss-hud.bin":"hud.bin"),std::ios::binary);
    uint32 dims[]={(BotwSL::outW+3)/4,(BotwSL::outH+3)/4};
    file.write("HUD1",4).write(reinterpret_cast<char*>(dims),sizeof(dims));
    file.write(reinterpret_cast<char*>(&s.frame),8);
    file.write(static_cast<char*>(s.map)+previewOffset,previewBytes);
    state.saved=bool(file);
    state.readback=false;
}
inline void dispatch(VulkanRenderer& r,VkCommandBuffer cmd,int mode){
    unsigned i=state.serial%slots;
    auto& s=gpu.ring[i];
    auto set=state.sets[i];
    auto* tex=state.pending;
    auto* view=tex->GetSamplerView(LatteTextureViewVk::LATTE_RGBA_SWIZZLE);
    view->flagForCurrentCommandBuffer();
    tex->GetBaseImage()->GetImageObj()->flagForCurrentCommandBuffer();
    if(mode==0){
        VkDescriptorImageInfo src{tex->GetDefaultTextureSampler(false),view->m_textureImageView,tex->GetBaseImage()->GetDefaultLayout()};
        VkDescriptorImageInfo clean{VK_NULL_HANDLE,state.clean.view,VK_IMAGE_LAYOUT_GENERAL};
        VkDescriptorImageInfo hud{VK_NULL_HANDLE,state.overlay.view,VK_IMAGE_LAYOUT_GENERAL};
        VkDescriptorBufferInfo buf{s.buf,previewOffset,previewBytes};
        VkWriteDescriptorSet writes[]={
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,0,0,1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,&src},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,1,0,1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,&clean},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,2,0,1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,&hud},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,3,0,1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,nullptr,&buf}};
        vkUpdateDescriptorSets(gpu.d,4,writes,0,nullptr);
    }
    constexpr auto all=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    constexpr auto cs=VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_MEMORY_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
    VkImageMemoryBarrier first[2]{};
    if(!state.initialized){
        unsigned j=0;
        for(auto* l:{&state.clean,&state.overlay})
            first[j++]={VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,nullptr,0,VK_ACCESS_SHADER_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,
                l->image,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    }
    vkCmdPipelineBarrier(cmd,all,cs,0,1,&before,0,nullptr,state.initialized?0:2,first);
    state.initialized=true;
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,state.pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,state.pl,0,1,&set,0,nullptr);
    vkCmdPushConstants(cmd,state.pl,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&mode);
    vkCmdDispatch(cmd,(BotwSL::outW+7)/8,(BotwSL::outH+7)/8,1);
    VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,cs,all|VK_PIPELINE_STAGE_HOST_BIT,0,1,&after,0,nullptr,0,nullptr);
    s.cmd=r.GetCurrentCommandBufferId();
    s.busy=true;
}
inline void snapshot(VulkanRenderer& r,VkCommandBuffer cmd,CachedFBOVk* fb){
    if(!enabled || state.disabled || !gpu.d || !shifted || !fb) return;
    auto& s=gpu.ring[frame%slots];
    if(!s.busy || s.frame!=frame) return;
    auto* color=static_cast<LatteTextureViewVk*>(fb->colorBuffer[0].texture);
    if(!color || color->dim!=Latte::E_DIM::DIM_2D || uint32(color->baseTexture->format)!=0x19) return;
    if(!state.pipeline && !state.init(r)){
        state.destroy();
        state.disabled=true;
        cemuLog_log(LogType::Force,"BOTW HUD initialization failed");
        return;
    }
    state.pending=color;
    state.serial=frame;
    dispatch(r,cmd,0);
}
inline void present(VulkanRenderer& r,VkCommandBuffer cmd){
    if(!state.pending || state.serial!=frame) return;
    bool preview=capture && ++state.count>=12 && !state.saved && !state.readback;
    dispatch(r,cmd,preview?2:1);
    state.presented=frame;
    state.pending=nullptr;
    if(preview){
        state.previewIndex=frame%slots;
        state.readback=true;
    }
    if(capture && state.count<=24){
        if(!log.is_open()) log.open(ActiveSettings::GetUserDataPath(trace?"dlss-jitter.tsv":"jitter.tsv"),std::ios::trunc);
        log<<frame<<'\t'<<jitter.x<<'\t'<<jitter.y<<'\t'<<shifted<<'\t'<<preview<<std::endl;
    }
}
}

