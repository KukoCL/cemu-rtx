#pragma once
#include "LatteTextureViewVk.h"
#include "BotwBench.h"

std::vector<uint32> BotwCompileMotion(const char*);
namespace BotwMotion
{
// EU v208 laboratory profile. Never replace a game attachment.
inline unsigned& W=BotwSL::w;
inline unsigned& H=BotwSL::h;
constexpr unsigned slots=8;
inline unsigned sampleBytes{},previewBytes{},bytes{},previewOffset{};
inline bool trace{};
inline unsigned traceCount{};
inline unsigned seedColumns(){ return (W+31)/32; }
inline unsigned seedRows(){ return (H+31)/32; }
#include "BotwFlow.glsl.h"

struct Slot {
    VkDescriptorSet set{};
    VkBuffer buf{};
    VkDeviceMemory mem{};
    void* map{};
    uint64 cmd{}, frame{};
    bool busy{}, capture{};
};
struct Resources {
    VkDevice d{};
    VkImage image{};
    VkBuffer temporal{};
    VkDeviceMemory temporalMem{};
    VkImageView view{};
    VkDeviceMemory mem{};
    VkDescriptorSetLayout layout{};
    VkDescriptorPool pool{};
    VkPipelineLayout pl{};
    VkPipeline pipeline{},pixels{};
    VkShaderModule module{};
    Slot ring[slots]{};
    bool used{};
    void destroy(){
        if(!d) return;
        BotwSL::color.release(d);
        BotwSL::z.release(d);
        BotwSL::preHud.release(d);
        BotwSL::output.release(d);
        vkDestroyPipeline(d,pixels,nullptr);
        vkDestroyPipeline(d,pipeline,nullptr);
        vkDestroyShaderModule(d,module,nullptr);
        vkDestroyPipelineLayout(d,pl,nullptr);
        vkDestroyDescriptorPool(d,pool,nullptr);
        vkDestroyDescriptorSetLayout(d,layout,nullptr);
        for(auto& s:ring){
            if(s.map) vkUnmapMemory(d,s.mem);
            vkDestroyBuffer(d,s.buf,nullptr);
            vkFreeMemory(d,s.mem,nullptr);
        }
        vkDestroyBuffer(d,temporal,nullptr);
        vkFreeMemory(d,temporalMem,nullptr);
        vkDestroyImageView(d,view,nullptr);
        vkDestroyImage(d,image,nullptr);
        vkFreeMemory(d,mem,nullptr);
        *this={};
    }
    bool init(VulkanRenderer& r){
        d=r.GetLogicalDevice();
        sampleBytes=((W+7)/8)*((H+7)/8)*48;
        previewBytes=((BotwSL::outW+3)/4)*((BotwSL::outH+3)/4)*8;
        const char* flag=std::getenv("CEMU_RTX_TRACE");
        trace=BotwSL::ready && BotwRtxMode::Diagnostics() && flag && std::string_view(flag)=="1";
        traceCount=0;
        unsigned flowBytes=sampleBytes+seedColumns()*seedRows()*16;
        // The optional HUD and motion readbacks may share a frame, not bytes.
        previewOffset=trace ? (flowBytes+255)&~255u : 0;
        bytes=std::max(previewOffset+previewBytes,flowBytes);
        VkPhysicalDeviceProperties limits{};
        vkGetPhysicalDeviceProperties(r.GetPhysicalDevice(),&limits);
        if(uint64(W)*H*8+uint64((W+3)/4)*((H+3)/4)*4>limits.limits.maxStorageBufferRange ||
           bytes>limits.limits.maxStorageBufferRange) return false;
        VkPhysicalDeviceMemoryProperties props;
        vkGetPhysicalDeviceMemoryProperties(r.GetPhysicalDevice(),&props);
        auto alloc=[&](VkMemoryRequirements req,VkMemoryPropertyFlags flags,VkDeviceMemory& out){
            for(unsigned i=0;i<props.memoryTypeCount;i++)
                if((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&flags)==flags){
                    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
                    return vkAllocateMemory(d,&ai,nullptr,&out)==VK_SUCCESS;
                }
            return false;
        };
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType=VK_IMAGE_TYPE_2D;
        ci.format=VK_FORMAT_R16G16_SFLOAT;
        ci.extent={W,H,1};
        ci.mipLevels=ci.arrayLayers=1;
        ci.samples=VK_SAMPLE_COUNT_1_BIT;
        ci.usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
        if(vkCreateImage(d,&ci,nullptr,&image)) return false;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(d,image,&req);
        if(!alloc(req,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,mem)||vkBindImageMemory(d,image,mem,0)) return false;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=image;
        vi.viewType=VK_IMAGE_VIEW_TYPE_2D;
        vi.format=ci.format;
        vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        if(vkCreateImageView(d,&vi,nullptr,&view)) return false;
        const auto blocks=((W+3)/4)*((H+3)/4);
        VkBufferCreateInfo hi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,nullptr,0,W*H*8+blocks*4,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
        if(vkCreateBuffer(d,&hi,nullptr,&temporal)) return false;
        vkGetBufferMemoryRequirements(d,temporal,&req);
        if(!alloc(req,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,temporalMem)||vkBindBufferMemory(d,temporal,temporalMem,0)) return false;
        if(BotwSL::ready && (!BotwSL::color.create(d,alloc,W,H,BotwSL::packed?VK_FORMAT_A2B10G10R10_UNORM_PACK32:VK_FORMAT_R16G16B16A16_SFLOAT) ||
            !BotwSL::z.create(d,alloc,W,H,VK_FORMAT_R32_SFLOAT) ||
            !BotwSL::output.create(d,alloc,BotwSL::outW,BotwSL::outH,BotwSL::packed?VK_FORMAT_A2B10G10R10_UNORM_PACK32:VK_FORMAT_R16G16B16A16_SFLOAT))) return false;
        if(BotwSL::pacing.generation && !BotwSL::packed &&
           !BotwSL::preHud.create(d,alloc,BotwSL::outW,BotwSL::outH,VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                                  VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT))
            BotwSL::pacing.disable();
        constexpr auto stage=VK_SHADER_STAGE_COMPUTE_BIT;
        VkDescriptorSetLayoutBinding b[]={{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,stage},
            {1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,stage},{2,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,stage},
            {3,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,stage},{4,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,stage},
            {5,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,stage},{6,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,stage}};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,BotwSL::ready?7u:5u,b};
        if(vkCreateDescriptorSetLayout(d,&li,nullptr,&layout)) return false;
        VkDescriptorPoolSize sizes[]={{b[0].descriptorType,2*slots},{b[1].descriptorType,3*slots},{b[2].descriptorType,2*slots}};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,slots,3,sizes};
        if(vkCreateDescriptorPool(d,&pi,nullptr,&pool)) return false;
        for(auto& s:ring){
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,pool,1,&layout};
            VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,nullptr,0,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
            if(vkAllocateDescriptorSets(d,&ai,&s.set)||vkCreateBuffer(d,&bi,nullptr,&s.buf)) return false;
            vkGetBufferMemoryRequirements(d,s.buf,&req);
            constexpr auto mapped=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            // Reading a capture directly from write-combined BAR memory can
            // stall the render thread. Prefer cached RAM only for traces.
            const auto preferred=trace?VK_MEMORY_PROPERTY_HOST_CACHED_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            if((!((trace || BotwSL::sr) && alloc(req,mapped|preferred,s.mem)) &&
                !alloc(req,mapped,s.mem))||
                vkBindBufferMemory(d,s.buf,s.mem,0)||vkMapMemory(d,s.mem,0,bytes,0,&s.map)) return false;
        }
        VkPushConstantRange range{stage,0,104};
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,1,&layout,1,&range};
        if(vkCreatePipelineLayout(d,&pli,nullptr,&pl)) return false;
        std::string glsl=shader;
        glsl.insert(glsl.find('\n')+1,"#define GRID_SIZE "+std::to_string(sampleBytes/16)+"\n");
        if(trace && std::getenv("CEMU_RTX_LEGACY_FLOW"))
            glsl.insert(glsl.find('\n')+1,"#define LEGACY_FLOW 1\n");
        if(BotwSL::ready) glsl.insert(glsl.find('\n')+1,"#define RTX 1\n");
        if(BotwSL::pacing.generation) glsl.insert(glsl.find('\n')+1,"#define FG_EDGE_DEPTH 1\n");
        if(BotwSL::packed) glsl.insert(glsl.find('\n')+1,"#define PACKED 1\n");
        auto compile=[&](VkPipeline& out){
            auto code=BotwCompileMotion(glsl.c_str());
            VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,nullptr,0,code.size()*4,code.data()};
            if(code.empty()||vkCreateShaderModule(d,&mi,nullptr,&module)) return false;
            VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            pc.layout=pl;
            pc.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,stage,module,"main"};
            bool ok=vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&pc,nullptr,&out)==VK_SUCCESS;
            vkDestroyShaderModule(d,module,nullptr);
            module=VK_NULL_HANDLE;
            return ok;
        };
        if(!compile(pipeline)) return false;
        if(!BotwSL::ready) return true;
        glsl.insert(glsl.find('\n')+1,"#define PIXELS 1\n");
        return compile(pixels);
    }
};
inline Resources gpu;
inline LatteTextureViewVk* depth{};
inline bool supported{}, enabled{}, failed{}, history{};
inline uint64 frame=~0ull, last=~0ull;
inline glm::dmat4 vp, previous;
inline glm::dvec3 eye, forward, oldEye, oldForward;
inline glm::vec4 viewport, oldViewport;
inline std::ofstream output;
#include "BotwPose.h"
#include "BotwHud.h"
#include "BotwToneProbe.h"
#include "BotwHighlights.h"

inline void collect(VulkanRenderer& r){
    for(auto& s:gpu.ring){
        if(!s.busy || !r.HasCommandBufferFinished(s.cmd)) continue;
        s.busy=false;
        if(!s.capture || !output || output.tellp()>=std::streampos(256*1024*1024)) continue;
        output.write(reinterpret_cast<char*>(&s.frame),8);
        output.write(static_cast<char*>(s.map),sampleBytes);
        output.flush();
    }
}
inline bool observe(CachedFBOVk* fb,LatteDecompilerShader* ps,const VkViewport& v,LatteDecompilerShader* vs,uint32 index,uint32 count,uint32 base){
    if(!supported || failed) return false;
    if(frame!=LatteGPUState.frameCounter){
        BotwSL::pacing.draw();
        frame=LatteGPUState.frameCounter;
        currentPoses().clear();
        depth=nullptr;
        std::error_code ec;
        bool botw=BotwRtxMode::IsBotw(CafeSystem::GetForegroundTitleId());
        bool phase5=botw && ((BotwSL::ready && !BotwSL::failed) || fs::exists(ActiveSettings::GetUserDataPath("phase5.on"),ec));
        if(trace && !traceCount && output.is_open() && !output.fail() && fs::exists(ActiveSettings::GetUserDataPath("dlss-trace.on"),ec))
            traceCount=1;
        Hud::begin(phase5,phase5 && ((trace && traceCount && traceCount<=24) || fs::exists(ActiveSettings::GetUserDataPath("hud-capture.on"),ec)));
        enabled=phase5 || (botw && fs::exists(ActiveSettings::GetUserDataPath("motion.on"),ec));
        if(!enabled) history=false;
    }
    // The solar pass also needs the game camera when DLSS is off.
    if((!enabled && !BotwShadowRT::feedback) || !fb || last==frame) return false;
    const auto size=fb->GetExtend();
    if(ps && ps->baseHash==0xf14bb57cd5c9cb77ULL)
        return enabled && depth && size.width==BotwSL::outW && size.height==BotwSL::outH && fb->colorBuffer[0].texture;
    // Standalone motion/HUD probes have no Streamline session. Discover
    // their dimensions from the validated game camera before allocating.
    bool discover=!BotwSL::ready && !gpu.d && !depth;
    if(!size.width || !size.height || (!discover && (size.width!=W || size.height!=H))) return false;
    // The foliage depth prepass precedes the first G-buffer draw. It uses
    // the same camera and must rasterize at exactly the same sample position.
    if(!fb->hasDepthBuffer()) return false;
    auto* z=static_cast<LatteTextureViewVk*>(fb->depthBuffer.texture);
    const auto* reg=LatteGPUState.contextRegister+mmSQ_VTX_UNIFORM_BLOCK_START+7;
    if(reg[1]!=2335 || uint32(z->baseTexture->format)!=0x80e || z->firstMip || z->firstSlice ||
       z->dim!=Latte::E_DIM::DIM_2D || std::abs(v.width-size.width)>.01f || std::abs(std::abs(v.height)-size.height)>.01f || v.maxDepth==v.minDepth) return false;
    if(depth){
        if(enabled && depth==z && fb->calculateNumColorBuffers()) recordPose(vs,index,count,base);
        return false;
    }
    float a[74];
    if(!BotwProbe::copyUniform(a,reg[0],sizeof(a))) return false;
    for(float x:a) if(!std::isfinite(x)) return false;
    if(a[72]!=1280 || a[73]!=720 || a[42]!=-1 || a[28]<=0 || std::abs(a[33]/a[28]-double(size.width)/size.height)>.01) return false;
    glm::dmat4 view(1), proj(1);
    for(int i=0;i<16;i++){
        vp[i%4][i/4]=a[12+i];
        proj[i%4][i/4]=a[28+i];
        if(i<12) view[i%4][i/4]=a[i];
    }
    if(std::abs(glm::determinant(view)-1)>.003 || std::abs(glm::determinant(vp))<1e-7) return false;
    auto diff=proj*view-vp;
    for(int i=0;i<16;i++) if(std::abs(diff[i%4][i/4])>.002) return false;
    auto inv=glm::inverse(view);
    if(discover){
        BotwSL::outW=W=size.width;
        BotwSL::outH=H=size.height;
    }
    BotwSL::projection=proj; BotwSL::invView=inv;
    eye=glm::dvec3(inv[3]);
    forward=glm::dvec3(inv[2]);
    bool half=LatteGPUState.contextNew.PA_CL_CLIP_CNTL.get_DX_CLIP_SPACE_DEF();
    float scale=(half?1.f:2.f)/(v.maxDepth-v.minDepth);
    viewport={scale,(half?0.f:-1.f)-v.minDepth*scale,v.height<0?-1.f:1.f,0};
    depth=z;
    if(enabled && fb->calculateNumColorBuffers()) recordPose(vs,index,count,base);
    return false;
}

inline void run(VulkanRenderer& r,VkCommandBuffer cmd,LatteTextureViewVk* color){
    if(!color || color->dim!=Latte::E_DIM::DIM_2D) return;
    sint32 width,height;
    color->baseTexture->GetEffectiveSize(width,height,color->firstMip);
    if(width!=W || height!=H) return;
    static uint64 sLastFrame{};
    last=frame;
    if(!gpu.d){
        if(!gpu.init(r)){
            cemuLog_log(LogType::Force,"BOTW motion initialization failed");
            failed=true;
            gpu.destroy();
            return;
        }
        if(trace){
            output.open(ActiveSettings::GetUserDataPath("dlss-trace.bin"),std::ios::binary|std::ios::trunc);
            uint32 header[]={W,H,BotwSL::outW,BotwSL::outH};
            output.write("DLV1",4).write(reinterpret_cast<char*>(header),sizeof(header));
        }
        if(!Hud::enabled) output.open(ActiveSettings::GetUserDataPath("flow.bin"),std::ios::binary|std::ios::trunc);
        if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"BOTW motion {}x{} viewport {} {} {}",W,H,viewport.x,viewport.y,viewport.z);
    }
    Hud::collectPreview(r);
    collect(r);
    auto& s=gpu.ring[frame%slots];
    if(s.busy){ history=false; return; }
    auto* tex=depth->GetBaseImage();
    auto* obj=depth->GetSamplerView(LatteTextureViewVk::LATTE_RGBA_SWIZZLE);
    obj->flagForCurrentCommandBuffer();
    tex->GetImageObj()->flagForCurrentCommandBuffer();
    VkDescriptorImageInfo input{depth->GetDefaultTextureSampler(false),obj->m_textureImageView,tex->GetDefaultLayout()};
    VkDescriptorImageInfo target{VK_NULL_HANDLE,gpu.view,VK_IMAGE_LAYOUT_GENERAL};
    VkDescriptorBufferInfo samples{s.buf,0,bytes};
    auto* view=color->GetSamplerView(LatteTextureViewVk::LATTE_RGBA_SWIZZLE);
    view->flagForCurrentCommandBuffer();
    color->GetBaseImage()->GetImageObj()->flagForCurrentCommandBuffer();
    VkDescriptorImageInfo scene{color->GetDefaultTextureSampler(false),view->m_textureImageView,color->GetBaseImage()->GetDefaultLayout()};
    VkDescriptorBufferInfo temporal{gpu.temporal,0,VK_WHOLE_SIZE};
    VkDescriptorImageInfo rgba{VK_NULL_HANDLE,BotwSL::color.view,VK_IMAGE_LAYOUT_GENERAL};
    VkDescriptorImageInfo linearZ{VK_NULL_HANDLE,BotwSL::z.view,VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet writes[]={
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,s.set,0,0,1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,&input},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,s.set,1,0,1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,&target},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,s.set,2,0,1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,nullptr,&samples},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,s.set,3,0,1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,&scene},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,s.set,4,0,1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,nullptr,&temporal},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,s.set,5,0,1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,&rgba},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,s.set,6,0,1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,&linearZ}};
    vkUpdateDescriptorSets(gpu.d,BotwSL::ready?7:5,writes,0,nullptr);
    if(!gpu.used && BotwSL::ready)
        for(auto* image:{&BotwSL::color,&BotwSL::z,&BotwSL::output})
            BotwSL::transition(cmd,image->image,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL);

    constexpr auto compute=VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    constexpr auto all=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_MEMORY_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
    VkImageMemoryBarrier first{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,nullptr,0,VK_ACCESS_SHADER_WRITE_BIT,
        VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,
        gpu.image,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    vkCmdPipelineBarrier(cmd,all,compute,0,1,&before,0,nullptr,gpu.used?0:1,&first);
    gpu.used=true;
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,gpu.pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,gpu.pl,0,1,&s.set,0,nullptr);
    // A cut can change FOV without moving the eye or changing the viewport.
    static double lastFocal{};
    double focal=BotwSL::projection[1][1];
    bool valid=history && std::abs(focal-lastFocal)<.20*std::abs(lastFocal) && frame==sLastFrame+1 && viewport==oldViewport &&
        glm::distance(eye,oldEye)<10 && glm::dot(forward,oldForward)>.9;
    struct Push { glm::mat4 matrix; glm::vec4 vp; int mode; float pad; float jitter[4]; };
    static_assert(offsetof(Push,mode)==80 && offsetof(Push,jitter)==88);
    Push push{valid?glm::mat4(previous*glm::inverse(vp)):glm::mat4(1),viewport,int(valid)};
    if(valid && BotwSL::ready && vp==previous){
        push.matrix=glm::mat4(1);
        push.mode=3;
    }
    push.vp.w=float(frame%2);
    push.jitter[0]=Hud::jitter.x;
    push.jitter[1]=Hud::jitter.y;
    push.jitter[2]=Hud::oldJitter.x;
    push.jitter[3]=Hud::oldJitter.y;
    Hud::oldJitter=Hud::jitter;
    auto poseStart=BotwBench::Meter::Clock::now();
    projectPoses(s.map,valid);
    if(BotwBench::enabled) BotwBench::meter.pose+=std::chrono::duration<double,std::milli>(BotwBench::Meter::Clock::now()-poseStart).count();
    vkCmdPushConstants(cmd,gpu.pl,VK_SHADER_STAGE_COMPUTE_BIT,0,104,&push);
    BotwBench::meter.mark(cmd,1);
    vkCmdDispatch(cmd,(W+31)/32,(H+31)/32,1);
    if(gpu.pixels){
        VkMemoryBarrier read{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT};
        vkCmdPipelineBarrier(cmd,compute,compute,0,1,&read,0,nullptr,0,nullptr);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,gpu.pixels);
        vkCmdDispatch(cmd,(W+7)/8,(H+7)/8,1);
    }
    BotwBench::meter.mark(cmd,2);
    s.busy=true;
    s.frame=frame;
    s.cmd=r.GetCurrentCommandBufferId();
    s.capture=!Hud::enabled && valid && frame%18==0 && output.is_open() && output.tellp()<std::streampos(256*1024*1024);
    if(trace && traceCount && traceCount<=24 && valid){
        constexpr unsigned budget=256*1024*1024;
        if(output && traceCount<=(budget-20)/(sampleBytes+8)){
            s.capture=true;
            ++traceCount;
        }else traceCount=25;
    }
    if(s.capture){
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,gpu.pipeline);
        VkMemoryBarrier read{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT};
        vkCmdPipelineBarrier(cmd,compute,compute,0,1,&read,0,nullptr,0,nullptr);
        push.mode=2;
        vkCmdPushConstants(cmd,gpu.pl,VK_SHADER_STAGE_COMPUTE_BIT,0,104,&push);
        vkCmdDispatch(cmd,(W+63)/64,(H+63)/64,1);
    }
    VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER,nullptr,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,compute,all|VK_PIPELINE_STAGE_HOST_BIT,0,1,&after,0,nullptr,0,nullptr);
    if(BotwSL::ready){
        BotwSL::Image velocity{gpu.image,gpu.view,gpu.mem,VK_FORMAT_R16G16_SFLOAT,W,H};
        BotwBench::meter.mark(cmd,3);
        auto evalStart=BotwBench::Meter::Clock::now();
        BotwSL::evaluate(cmd,frame,valid,valid?previous*glm::inverse(vp):glm::dmat4(1),Hud::jitter,velocity);
        if(BotwBench::enabled) BotwBench::meter.evaluate+=std::chrono::duration<double,std::milli>(BotwBench::Meter::Clock::now()-evalStart).count();
        BotwBench::meter.mark(cmd,4);
        if(BotwSL::pending==frame && (BotwSL::completed==0 || BotwSL::completed==59 || BotwSL::completed==299))
            if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab Halton {} phases, offset ({}, {}), depth-only draws {}, color draws {}",
                Hud::phases,Hud::jitter.x,Hud::jitter.y,Hud::depthOnly,Hud::shifted-Hud::depthOnly);
    }
    previous=vp;
    oldEye=eye;
    oldForward=forward;
    oldViewport=viewport;
    lastFocal=focal;
    sLastFrame=frame;
    history=true;
}
}
bool BotwHighlightViews(VkImageView& guide,VkImageView& clean){
    auto& h=BotwMotion::ToneProbe::highlights;
    if(!h.clean || h.serial!=LatteGPUState.frameCounter) return false;
    guide=h.guide.view;
    clean=h.clean;
    if(!h.logged && BotwRtxMode::Diagnostics()){
        cemuLog_log(LogType::Force,"RTX Lab BOTW HDR guide {}x{} shared={}",h.guide.width,h.guide.height,h.clean!=h.reference.view);
        h.logged=true;
    }
    return true;
}
void BotwPresentHud(VulkanRenderer& r,VkCommandBuffer cmd){
    BotwMotion::ToneProbe::highlights.clean=nullptr;
    BotwMotion::ToneProbe::highlights.serial=~0ull;
    BotwMotion::Hud::present(r,cmd);
    BotwBench::meter.mark(cmd,7);
    BotwBench::meter.mask=0;
}
void BotwForgetDepth(LatteTextureViewVk* view){
    if(BotwMotion::Hud::state.pending==view) BotwMotion::Hud::state.pending=nullptr;
    if(BotwMotion::depth==view) BotwMotion::depth=nullptr;
}
void BotwMotionDevice(bool available){
    using namespace BotwMotion;
    supported=available;
    if(!available){
        ToneProbe::highlights.release();
        ToneProbe::capture.release();
        BotwBench::meter.close();
        BotwSL::stop();
        Hud::state.destroy();
        Hud::enabled=Hud::capture=false;
        if(Hud::log.is_open()) Hud::log.close();
        gpu.destroy();
        buffers[0].clear(); buffers[1].clear();
        if(output.is_open()) output.close();
        failed=enabled=history=trace=false;
        frame=last=~0ull;
        depth=nullptr;
    }
}
