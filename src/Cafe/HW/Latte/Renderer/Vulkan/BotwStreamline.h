#pragma once
#include "config/BotwRtxMode.h"
#include "config/BotwFps.h"
#include "WindowSystem.h"
#include "BotwFramePolicy.h"
#include "sl.h"
#include "sl_dlss.h"

#include "sl_reflex.h"
#include "sl_pcl.h"
#include "sl_dlss_g.h"
namespace BotwSL {
inline unsigned outW=1280,outH=720;
inline unsigned w=outW,h=outH;
inline bool packed{}, initialized{},ready{},sr{},failed{};
inline HMODULE module{};
inline sl::ViewportHandle viewport{0};
inline sl::Feature feature=sl::kFeatureDLSS;
inline sl::DLSSOptions options;
inline PFun_slDLSSSetOptions* setOptions{};
inline uint64 completed{},pending=~0ull;
inline glm::dmat4 projection,invView;
inline fs::path dllPath,logPath;
// NGX reports overrides on a worker thread. Keep just the preset, never the log.
inline std::atomic<char> appliedPreset{};
inline void onMessage(sl::LogType, const char* message){
    if(!message) return;
    constexpr std::string_view marker="Feature [SuperSampling] Override Reported: ModelPreset, Value: ";
    std::string_view line(message);
    auto pos=line.find(marker);
    if(pos==line.npos) return;
    line.remove_prefix(pos+marker.size());
    auto id=line.substr(0,line.find(','));
    char preset=id=="10"?'J':id=="11"?'K':id=="12"?'L':id=="13"?'M':0;
    appliedPreset.store(line.find("Applied: Yes")!=line.npos?preset:0);
}
inline const wchar_t* paths[1]{};
#define RTX_API(X) X(slInit) X(slShutdown) X(slIsFeatureSupported) X(slGetFeatureFunction) X(slGetNewFrameToken) X(slSetConstants) X(slSetTagForFrame) X(slEvaluateFeature)
#define DECLARE_API(fn) inline PFun_##fn* fn{};
RTX_API(DECLARE_API)
#undef DECLARE_API
#define RTX_HOOKS(X) X(vkCreateWin32SurfaceKHR) X(vkDeviceWaitIdle) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)
#define BACKUP(fn) inline PFN_##fn native_##fn{};
RTX_HOOKS(BACKUP)
#undef BACKUP
inline bool check(sl::Result result,const char* op){
    if(result==sl::Result::eOk) return true;
    cemuLog_log(LogType::Force,"RTX Lab {} failed: SL {}",op,int(result));
    failed=true;
    return false;
}
#include "BotwPresentation.h"
inline bool loadUnlocker(){
    static HMODULE mod=nullptr;
    if(mod) return true;
    const auto path=dllPath/"MFGUnlocker.dll";
    std::error_code error;
    if(!fs::is_regular_file(path,error)) return false;
    // MFG Unlocker 1.7.2 opens its editor once in each install. Keep the hotkey,
    // the user's other INI keys and the mod's separate control file intact.
    const auto ui=ActiveSettings::GetExecutablePath().parent_path()/"RTX40MFG-UI.ini";
    if(!GetPrivateProfileIntW(L"Overlay",L"FirstLaunchMenuShown",0,ui.c_str()) &&
       !WritePrivateProfileStringW(L"Overlay",L"FirstLaunchMenuShown",L"1",ui.c_str()))
        cemuLog_log(LogType::Force,"RTX Lab could not suppress MFG first-launch menu: {}",GetLastError());
    mod=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(mod){ if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab MFG Unlocker loaded"); }
    else cemuLog_log(LogType::Force,"RTX Lab MFG Unlocker unavailable {}, using native limits",GetLastError());
    return mod!=nullptr;
}
inline bool start(){
    if(!BotwRtxMode::runtimeVerified || !BotwRtxMode::IsBotw(CafeSystem::GetForegroundTitleId())) return false;
    const auto settings=BotwRtxMode::Read();
    const auto selected=BotwRtxMode::Modes[settings.mode];
    options=sl::DLSSOptions{};
    if(selected=="DLAA") options.mode=sl::DLSSMode::eDLAA;
    else if(selected=="DLSS Quality") options.mode=sl::DLSSMode::eMaxQuality;
    else if(selected=="DLSS Balanced") options.mode=sl::DLSSMode::eBalanced;
    else if(selected=="DLSS Performance") options.mode=sl::DLSSMode::eMaxPerformance;
    else if(selected=="DLSS Ultra Performance") options.mode=sl::DLSSMode::eUltraPerformance;
    else return false;
    // Leave all overrides at eDefault unless explicitly requested. Never edit DRS.
    const auto model=BotwRtxMode::Models[settings.model];
    const auto preset=model=="J"?sl::DLSSPreset::ePresetJ:model=="K"?sl::DLSSPreset::ePresetK:
                      model=="L"?sl::DLSSPreset::ePresetL:model=="M"?sl::DLSSPreset::ePresetM:sl::DLSSPreset::eDefault;
    options.dlaaPreset=options.qualityPreset=options.balancedPreset=
        options.performancePreset=options.ultraPerformancePreset=preset;
    sr=options.mode!=sl::DLSSMode::eDLAA;
    logPath=ActiveSettings::GetUserDataPath("streamline-logs");
    dllPath=BotwRtxMode::Runtime();
    std::error_code ec;
    if(BotwRtxMode::Diagnostics()){
        fs::create_directories(logPath,ec);
        if(ec) return false;
    }
    pacing.request=settings.generation;
    // Check saved settings and launcher overrides too, before loading Streamline.
    if(pacing.request==BotwRtxMode::Dynamic || pacing.request>BotwRtxMode::X2){
        const auto gpu=BotwRtxMode::DeviceName();
        const bool unlocked=settings.unlocker && BotwRtxMode::IsAda(gpu) && loadUnlocker();
        pacing.request=BotwRtxMode::LimitGeneration(settings.generation,BotwRtxMode::GenerationLimit(gpu,unlocked));
        if(pacing.request!=settings.generation)
            cemuLog_log(LogType::Force,"RTX Lab MFG unavailable, requested {} -> {}",
                BotwRtxMode::Generations[settings.generation],BotwRtxMode::Generations[pacing.request]);
    }
    pacing.target=settings.target;
    pacing.generation=pacing.request!=BotwRtxMode::Off;
    const auto reflex=BotwRtxMode::EffectiveReflex(settings.reflex,pacing.generation);
    pacing.reflex=reflex!=BotwRtxMode::Reflex::Off;
    pacing.boost=reflex==BotwRtxMode::Reflex::Boost;
    module=LoadLibraryExW((dllPath/"sl.interposer.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!module){ cemuLog_log(LogType::Force,"RTX Lab interposer unavailable {}",GetLastError()); return false; }
#define IMPORT_API(fn) fn=reinterpret_cast<PFun_##fn*>(GetProcAddress(module,#fn)); if(!fn) return false;
    RTX_API(IMPORT_API)
#undef IMPORT_API
#undef RTX_API
    sl::Preferences p{};
    p.flags=sl::PreferenceFlags::eUseManualHooking|sl::PreferenceFlags::eDisableCLStateTracking|sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    p.renderAPI=sl::RenderAPI::eVulkan;
    p.engine=sl::EngineType::eCustom;
    p.engineVersion="1.0.0";
    p.projectId="bf27f78b-f1e3-4917-9273-ca4abb5ff9b9";
    static constexpr sl::Feature features[]={sl::kFeatureDLSS,sl::kFeatureReflex,sl::kFeaturePCL,sl::kFeatureDLSS_G};
    auto installed=[](const wchar_t* name){
        std::error_code error;
        return fs::is_regular_file(dllPath/name,error);
    };
    if(pacing.reflex && (!installed(L"sl.reflex.dll") || !installed(L"sl.pcl.dll"))){
        pacing.reflex=false;
        cemuLog_log(LogType::Force,"RTX Lab missing Reflex runtime");
    }
    if(pacing.generation && (!pacing.reflex || !installed(L"sl.dlss_g.dll") || !installed(L"nvngx_dlssg.dll"))){
        pacing.generation=false;
        cemuLog_log(LogType::Force,"RTX Lab missing FG dependencies");
    }
    p.featuresToLoad=features;
    p.numFeaturesToLoad=pacing.generation?4:pacing.reflex?3:1;
    paths[0]=dllPath.c_str();
    p.pathsToPlugins=paths;
    p.numPathsToPlugins=1;
    appliedPreset.store(0);
    p.logMessageCallback=onMessage;
    p.pathToLogsAndData=BotwRtxMode::Diagnostics()?logPath.c_str():nullptr;
    initialized=check(slInit(p,sl::kSDKVersion),"slInit");
    if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab Streamline 2.14.16 init={} mode={} model={}",initialized,selected,model);
    return initialized;
}
inline bool selectRenderSize(const sl::DLSSOptimalSettings& settings){
    if(!sr){ w=outW; h=outH; return true; }
    const unsigned xOpt=settings.optimalRenderWidth, yOpt=settings.optimalRenderHeight;
    auto legal=[&](unsigned x,unsigned y){
        return x>=32 && y>=32 && x<=outW && y<=outH &&
            x>=settings.renderWidthMin && y>=settings.renderHeightMin &&
            (!settings.renderWidthMax || x<=settings.renderWidthMax) &&
            (!settings.renderHeightMax || y<=settings.renderHeightMax);
    };
    if(!legal(xOpt,yOpt)) return false;
    // Fixed-ratio modes and unusual aspects can require partial workgroups.
    w=xOpt; h=yOpt;
    if(options.mode==sl::DLSSMode::eUltraPerformance) return true;
    // Prefer exact aspect and whole 4x4 patches near NGX's recommendation.
    // For Quality stay within its pixel budget. Never force a wide aspect.
    unsigned distance=std::min(128u,xOpt/16+1);
    for(unsigned x=32;x<outW;x+=32){
        if(options.mode==sl::DLSSMode::eMaxQuality && x>xOpt) break;
        unsigned y=x*outH/outW;
        if(y%4 || y*outW!=x*outH || !legal(x,y)) continue;
        unsigned delta=x>xOpt?x-xOpt:xOpt-x;
        if(delta<distance){ w=x; h=y; distance=delta; }
    }
    return true;
}
inline bool displaySize(){
    // Graphic pack shader constants, textures and DLSS must agree for the
    // whole title session. Window resizes only change the presentation pass.
    auto hwnd=static_cast<HWND>(WindowSystem::GetWindowInfo().window_main.surface);
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DEVMODEW mode{};
    mode.dmSize=sizeof(mode);
    if(!GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info) ||
       !EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)) return false;
    unsigned x=mode.dmPelsWidth,y=mode.dmPelsHeight;
    if(BotwRtxMode::Diagnostics()){
        if(const char* value=std::getenv("CEMU_RTX_OUTPUT")){
            char extra;
            if(std::sscanf(value,"%ux%u%c",&x,&y,&extra)!=2) return false;
        }
    }
    if(x<320 || y<180 || x>16384 || y>16384) return false;
    w=outW=x; h=outH=y;
    return true;
}
inline void attach(VkPhysicalDevice physical){
    if(!initialized) return;
#define HOOK(fn) native_##fn=fn; fn=reinterpret_cast<PFN_##fn>(GetProcAddress(module,#fn)); if(!fn) fn=native_##fn;
    RTX_HOOKS(HOOK)
#undef HOOK
    sl::AdapterInfo adapter{};
    adapter.vkPhysicalDevice=physical;
    if(!check(slIsFeatureSupported(feature,adapter),"DLSS support")) return;
    void* fn=nullptr;
    if(!check(slGetFeatureFunction(feature,"slDLSSSetOptions",fn),"DLSS options function") || !fn) return;
    setOptions=reinterpret_cast<PFun_slDLSSSetOptions*>(fn);
    if(!displaySize()){
        cemuLog_log(LogType::Force,"RTX Lab cannot determine a valid monitor size");
        failed=true;
        return;
    }
    options.outputWidth=outW; options.outputHeight=outH;

    options.colorBuffersHDR=sl::eFalse;
    options.useAutoExposure=sl::eTrue;
    if(!check(slGetFeatureFunction(feature,"slDLSSGetOptimalSettings",fn),"DLSS settings function") || !fn) return;
    sl::DLSSOptimalSettings optimal{};
    if(!check(reinterpret_cast<PFun_slDLSSGetOptimalSettings*>(fn)(options,optimal),"optimal settings")) return;
    if(!selectRenderSize(optimal)){
        cemuLog_log(LogType::Force,"RTX Lab no legal render size for {}x{} in {}x{}..{}x{}, using native rendering",
            optimal.optimalRenderWidth,optimal.optimalRenderHeight,optimal.renderWidthMin,optimal.renderHeightMin,optimal.renderWidthMax,optimal.renderHeightMax);
        w=outW; h=outH; failed=true; return;
    }
    if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab DLSS supported, optimal {}x{}, requested {}x{} -> {}x{}, limits {}x{}..{}x{}",
        optimal.optimalRenderWidth,optimal.optimalRenderHeight,w,h,outW,outH,
        optimal.renderWidthMin,optimal.renderHeightMin,optimal.renderWidthMax,optimal.renderHeightMax);
    pacing.init(adapter);
    VkFormatProperties props{};
    vkGetPhysicalDeviceFormatProperties(physical,VK_FORMAT_A2B10G10R10_UNORM_PACK32,&props);
    constexpr auto need=VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT|VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    // FG receives the TV shader's result, so Quality can use the usual 10-bit path.
    packed=options.mode==sl::DLSSMode::eMaxQuality && (props.optimalTilingFeatures&need)==need;
    if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab packed DLSS output={}",packed);
    ready=true;
}
inline void stop(){
    if(initialized){
        if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab {} frames written: {}",sr?"DLSS SR":"DLAA",completed);
#define RESTORE(fn) if(native_##fn) fn=native_##fn;
        RTX_HOOKS(RESTORE)
#undef RESTORE
#undef RTX_HOOKS
        pacing.enable(false);
        slShutdown();
        if(completed){
            const auto path=ActiveSettings::GetUserDataPath("rtx-last-model.txt");
            const char preset=appliedPreset.load();
            if(preset) std::ofstream(path).put(preset);
            else {
                std::error_code ec;
                fs::remove(path,ec);
            }
        }
    }
    if(module) FreeLibrary(module);
    BotwFps::state.store({});
    BotwFps::counts.store(0);
    packed=false;
    pacing={};
    module=nullptr;
    initialized=ready=failed=sr=false;
    completed=0; pending=~0ull;
    w=outW=1280; h=outH=720;
}
struct Image {
    VkImage image{};
    VkImageView view{};
    VkDeviceMemory memory{};
    VkFormat format{};
    unsigned width{},height{};
    static constexpr VkImageUsageFlags usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    template<class Alloc> bool create(VkDevice d,Alloc alloc,unsigned x,unsigned y,VkFormat f,VkImageUsageFlags flags=usage){
        width=x; height=y; format=f;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType=VK_IMAGE_TYPE_2D;
        ci.format=f;
        ci.extent={x,y,1};
        ci.mipLevels=ci.arrayLayers=1;
        ci.samples=VK_SAMPLE_COUNT_1_BIT;
        ci.usage=flags;
        if(vkCreateImage(d,&ci,nullptr,&image)) return false;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(d,image,&req);
        if(!alloc(req,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,memory)||vkBindImageMemory(d,image,memory,0)) return false;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=image; vi.viewType=VK_IMAGE_VIEW_TYPE_2D; vi.format=f;
        vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        return vkCreateImageView(d,&vi,nullptr,&view)==VK_SUCCESS;
    }
    void release(VkDevice d){
        vkDestroyImageView(d,view,nullptr);
        vkDestroyImage(d,image,nullptr);
        vkFreeMemory(d,memory,nullptr);
        *this={};
    }
};
inline Image color,z,output,preHud;
inline void transition(VkCommandBuffer cmd,VkImage img,VkImageLayout from,VkImageLayout to){
    constexpr auto rw=VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,nullptr,from==VK_IMAGE_LAYOUT_UNDEFINED?0u:rw,rw,
        from,to,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,img,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&b);
}
inline sl::Resource resource(const Image& image,VkImageUsageFlags usage=Image::usage){
    sl::Resource r{sl::ResourceType::eTex2d,image.image,image.memory,image.view,VK_IMAGE_LAYOUT_GENERAL};
    r.width=image.width; r.height=image.height;
    r.nativeFormat=image.format; r.mipLevels=1; r.arrayLayers=1; r.flags=0; r.usage=usage;
    return r;
}
inline sl::float4x4 rows(const glm::dmat4& m){
    sl::float4x4 result{};
    // GLM's column-vector transform becomes a row-vector transform in SL.
    for(int i=0;i<4;i++) result[i]={float(m[i].x),float(m[i].y),float(m[i].z),float(m[i].w)};
    return result;
}
inline void evaluate(VkCommandBuffer cmd,uint64 frame,bool valid,const glm::dmat4& prevFromCurrent,
                     glm::vec2 jitter,const Image& velocity){
    if(!ready || failed) return;
    pacing.draw();
    sl::FrameToken* token=pacing.token;
    uint32 number=uint32(frame);
    if(!token && (!check(slGetNewFrameToken(token,&number),"frame token") || !token)) return;
    if(!check(setOptions(viewport,options),"set options")) return;
    sl::Constants c{};
    glm::dmat4 convert(1);
    convert[2][2]=convert[3][2]=.5;
    auto p=convert*projection;
    auto reproj=convert*prevFromCurrent*glm::inverse(convert);
    c.cameraViewToClip=rows(p);
    c.clipToCameraView=rows(glm::inverse(p));
    c.clipToPrevClip=rows(reproj);
    c.prevClipToClip=rows(glm::inverse(reproj));
    auto vec=[](glm::dvec4 v){return sl::float3(float(v.x),float(v.y),float(v.z));};
    c.cameraPos=vec(invView[3]); c.cameraRight=vec(invView[0]); c.cameraUp=vec(invView[1]); c.cameraFwd=vec(-invView[2]);
    c.cameraNear=float(p[3][2]/p[2][2]); c.cameraFar=float(p[3][2]/(p[2][2]+1.));
    c.cameraFOV=float(2*std::atan(1./p[1][1])); c.cameraAspectRatio=float(w)/h;
    c.mvecScale={1.f/w,1.f/h}; c.jitterOffset={jitter.x,jitter.y};
    c.cameraPinholeOffset={0,0}; c.depthInverted=sl::eFalse; c.cameraMotionIncluded=sl::eTrue;
    c.motionVectors3D=sl::eFalse; c.reset=valid && completed?sl::eFalse:sl::eTrue;
    if(!check(slSetConstants(c,*token,viewport),"constants")) return;
    auto a=resource(color),b=resource(z),o=resource(output);
    auto v=resource(velocity,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
    sl::Extent input{0,0,w,h},dest{0,0,outW,outH};
    constexpr auto life=sl::ResourceLifecycle::eValidUntilEvaluate;
    auto shared=pacing.generation?sl::ResourceLifecycle::eValidUntilPresent:life;
    sl::ResourceTag tags[]={{&a,sl::kBufferTypeScalingInputColor,life,&input},
        {&b,sl::kBufferTypeDepth,shared,&input},{&v,sl::kBufferTypeMotionVectors,shared,&input},
        {&o,sl::kBufferTypeScalingOutputColor,life,&dest}};
    if(!check(slSetTagForFrame(*token,viewport,tags,4,cmd),"tag")) return;
    const sl::BaseStructure* inputs[]={&viewport};
    transition(cmd,output.image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL);
    if(check(slEvaluateFeature(feature,*token,inputs,1,cmd),"evaluate")) pending=frame;
}
inline void resolve(VkCommandBuffer cmd,LatteTextureViewVk* dst,uint64 frame){
    if(pending!=frame || !dst) return;
    pending=~0ull;
    auto* image=dst->GetBaseImage();
    auto* obj=image->GetImageObj();
    obj->flagForCurrentCommandBuffer();
    auto layout=image->GetDefaultLayout();
    if(pacing.generation && pacing.compatible && !pacing.blocked){
        // The bottom scanlines can fade to black with jitter. FG reprojects
        // that edge into the scene on vertical pans. Pad before the HUD and
        // HUD-less paths diverge, without changing the viewport or motion.
        constexpr int rowsToPad=4;
        VkImageCopy strips[rowsToPad]{};
        for(int i=0;i<rowsToPad;++i){
            auto& strip=strips[i];
            strip.srcSubresource=strip.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
            strip.srcOffset.y=int(outH)-rowsToPad-1;
            strip.dstOffset.y=int(outH)-rowsToPad+i;
            strip.extent={outW,1,1};
        }
        transition(cmd,output.image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL);
        vkCmdCopyImage(cmd,output.image,VK_IMAGE_LAYOUT_GENERAL,output.image,VK_IMAGE_LAYOUT_GENERAL,rowsToPad,strips);
    }
    transition(cmd,output.image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    transition(cmd,obj->m_image,layout,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit region{};
    region.srcSubresource=region.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
    region.dstSubresource.mipLevel=dst->firstMip;
    region.dstSubresource.baseArrayLayer=dst->firstSlice;
    region.srcOffsets[1]=region.dstOffsets[1]={int(outW),int(outH),1};
    if(packed && image->GetFormat()==output.format){
        VkImageCopy copy{};
        copy.srcSubresource=region.srcSubresource;
        copy.dstSubresource=region.dstSubresource;
        copy.extent={outW,outH,1};
        vkCmdCopyImage(cmd,output.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,obj->m_image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    }else{
        vkCmdBlitImage(cmd,output.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,obj->m_image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region,VK_FILTER_NEAREST);
        // Keep the same 10-bit quantization as the game's TV texture before HUD
        // drawing. Quality already has an immutable copy in the correct format.
        if(preHud.image && !pacing.blocked){
            region.dstSubresource=region.srcSubresource;
            transition(cmd,preHud.image,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdBlitImage(cmd,output.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,preHud.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region,VK_FILTER_NEAREST);
            transition(cmd,preHud.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);
        }
    }
    transition(cmd,obj->m_image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,layout);
    transition(cmd,output.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);
    pacing.scene=true;
    ++completed;
    if(completed==1 || completed==60)
        if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab {} evaluate OK, frame {} ({}x{} -> {}x{}) before HUD, count {}",sr?"DLSS SR":"DLAA",frame,w,h,outW,outH,completed);
}
}
PFN_vkCreateInstance BotwStartSL(){
    if(BotwSL::start()) return reinterpret_cast<PFN_vkCreateInstance>(GetProcAddress(BotwSL::module,"vkCreateInstance"));
    return vkCreateInstance;
}
PFN_vkCreateDevice BotwDeviceSL(){
    return BotwSL::initialized?reinterpret_cast<PFN_vkCreateDevice>(GetProcAddress(BotwSL::module,"vkCreateDevice")):vkCreateDevice;
}
void BotwAttachSL(VkPhysicalDevice physical){BotwSL::attach(physical);}
bool BotwJitterActive(){ return BotwSL::ready; }
bool BotwGetRenderSize(unsigned& width,unsigned& height){
    if(!BotwSL::ready) return false;
    width=BotwSL::w; height=BotwSL::h;
    return true;
}
void BotwGetOutputSize(unsigned& width,unsigned& height){
    width=BotwSL::outW; height=BotwSL::outH;
}
bool BotwGetSRSize(unsigned& width,unsigned& height){
    if(!BotwSL::ready || !BotwSL::sr) return false;
    width=BotwSL::w; height=BotwSL::h;
    return true;
}
PFN_vkEnumeratePhysicalDevices BotwEnumerateSL(){
    return BotwSL::initialized?reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(GetProcAddress(BotwSL::module,"vkEnumeratePhysicalDevices")):vkEnumeratePhysicalDevices;
}

bool BotwFGRequested(){ return BotwSL::ready && BotwSL::pacing.generation; }
void BotwSurface(VkExtent2D size,bool immediate){
    using namespace BotwSL;
    pacing.enable(false);
    pacing.compatible=immediate && size.width>=pacing.minimum && size.height>=pacing.minimum;
    pacing.resolved=false;
    if(pacing.generation && BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG surface {}x{} compatible={}",size.width,size.height,pacing.compatible);
}
void BotwBeforePresent(){ BotwSL::pacing.before(); }
void BotwAfterPresent(){
    BotwSL::pacing.after();
    static const bool benchmark=std::getenv("CEMU_RTX_BENCH")!=nullptr;
    if(benchmark){
        static auto start=std::chrono::steady_clock::now();
        static unsigned count=0;
        if(++count==120){
            auto now=std::chrono::steady_clock::now();
            cemuLog_log(LogType::Force,"RTX Lab benchmark base={:.2f} FPS",count/std::chrono::duration<double>(now-start).count());
            start=now; count=0;
        }
    }
}

// The TV pass applies scaling, sRGB encoding, gamma and any output shader.
// DLSS-G compares the HUD-less input with the presented image. Both need
// exactly that pass, including the same viewport and black bars.
namespace BotwSL {
struct Display {
    Image color;
    VkRenderPass pass{};
    VkFramebuffer framebuffer{};
    static constexpr VkImageUsageFlags usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

    bool create(const SwapchainInfoVk& chain,VkRenderPassCreateInfo info){
        const auto d=chain.m_logicalDevice;
        const auto size=chain.getExtent();
        // The pipeline is shared with the TV pass. Only the final layout differs.
        auto attachment=*info.pAttachments;
        attachment.finalLayout=VK_IMAGE_LAYOUT_GENERAL;
        info.pAttachments=&attachment;
        if(vkCreateRenderPass(d,&info,nullptr,&pass)!=VK_SUCCESS) return false;
        VkPhysicalDeviceMemoryProperties props{};
        vkGetPhysicalDeviceMemoryProperties(chain.m_physicalDevice,&props);
        auto alloc=[&](VkMemoryRequirements req,VkMemoryPropertyFlags flags,VkDeviceMemory& memory){
            for(unsigned i=0;i<props.memoryTypeCount;++i){
                if(!(req.memoryTypeBits&(1u<<i)) || (props.memoryTypes[i].propertyFlags&flags)!=flags) continue;
                VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
                return vkAllocateMemory(d,&ai,nullptr,&memory)==VK_SUCCESS;
            }
            return false;
        };
        if(!color.create(d,alloc,size.width,size.height,attachment.format,usage)) return false;
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass=pass;
        fb.attachmentCount=1;
        fb.pAttachments=&color.view;
        fb.width=size.width;
        fb.height=size.height;
        fb.layers=1;
        return vkCreateFramebuffer(d,&fb,nullptr,&framebuffer)==VK_SUCCESS;
    }
    void release(VkDevice d){
        vkDestroyFramebuffer(d,framebuffer,nullptr);
        vkDestroyRenderPass(d,pass,nullptr);
        color.release(d);
        *this={};
    }
};
inline Display display;
}

void BotwCreateDisplay(const SwapchainInfoVk& chain,const VkRenderPassCreateInfo& info){
    using namespace BotwSL;
    if(!pacing.generation || !pacing.compatible || pacing.blocked) return;
    if(!display.create(chain,info)){
        display.release(chain.m_logicalDevice);
        pacing.disable();
        return;
    }
    if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG HUD-less TV pass {}x{} format={}",display.color.width,display.color.height,int(display.color.format));
}
void BotwDestroyDisplay(VkDevice d){
    using namespace BotwSL;
    pacing.enable(false);
    pacing.baseFrames=0;
    pacing.compatible=pacing.resolved=false;
    if(display.framebuffer) display.release(d);
}
VkImageView BotwPrepareDisplay(VkRenderPassBeginInfo& info,const VkViewport& area){
    using namespace BotwSL;
    pacing.resolved=false;
    if(!display.framebuffer || !pacing.scene || !pacing.token || pacing.blocked || failed ||
       area.x<0 || area.y<0 || area.width<pacing.minimum || area.height<pacing.minimum ||
       area.x+area.width>display.color.width || area.y+area.height>display.color.height) return VK_NULL_HANDLE;
    info.renderPass=display.pass;
    info.framebuffer=display.framebuffer;
    return packed?output.view:preHud.view;
}
void BotwTagDisplay(VkCommandBuffer cmd,const VkViewport& area){
    using namespace BotwSL;
    transition(cmd,display.color.image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL);
    auto scene=resource(display.color,Display::usage);
    sl::Extent rect{unsigned(area.y),unsigned(area.x),unsigned(area.width),unsigned(area.height)};
    sl::ResourceTag tags[]={{nullptr,sl::kBufferTypeBackbuffer,sl::ResourceLifecycle{},&rect},
        {&scene,sl::kBufferTypeHUDLessColor,sl::ResourceLifecycle::eValidUntilPresent,&rect}};
    pacing.resolved=BotwSL::slSetTagForFrame(*pacing.token,viewport,tags,2,cmd)==sl::Result::eOk;
    if(!pacing.resolved) pacing.disable();
}
