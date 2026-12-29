#pragma once
// Included inside BotwSL. All frame state belongs to the Latte renderer thread.
struct Presentation {
    PFun_slReflexGetState* report{};
    PFun_slReflexSleep* sleep{};
    PFun_slReflexSetOptions* set{};
    unsigned intervalUs{};
    PFun_slPCLSetMarker* marker{};
    PFun_slDLSSGSetOptions* configure{};
    PFun_slDLSSGGetState* query{};
    sl::FrameToken* token{};
    unsigned minimum{}, request{}, target{}, maximum{1}, multiplier{1}, running{1};
    bool nativeDynamic{}, adaptive{}, boost{};
    unsigned baseFrames{};
    BotwFramePolicy::AdaptiveHistory history{};
    std::chrono::steady_clock::time_point baseStart{};
    bool scene{}, reflex{}, generation{}, drawing{}, resolved{}, active{}, blocked{}, compatible{};
    uint32 serial{}, samples{}, presented{};
    std::chrono::steady_clock::time_point start{};

    template<class T> bool load(sl::Feature id,const char* name,T*& target){
        void* ptr=nullptr;
        if(slGetFeatureFunction(id,name,ptr)!=sl::Result::eOk || !ptr) return false;
        target=reinterpret_cast<T*>(ptr);
        return true;
    }
    void init(const sl::AdapterInfo& adapter){
        if(!reflex) return;

        sl::ReflexOptions opts{};
        opts.mode=boost?sl::ReflexMode::eLowLatencyWithBoost:sl::ReflexMode::eLowLatency;
        sl::ReflexState info{};
        reflex=slIsFeatureSupported(sl::kFeatureReflex,adapter)==sl::Result::eOk &&
            slIsFeatureSupported(sl::kFeaturePCL,adapter)==sl::Result::eOk &&
            load(sl::kFeatureReflex,"slReflexSetOptions",set) &&
            load(sl::kFeatureReflex,"slReflexGetState",report) &&
            load(sl::kFeatureReflex,"slReflexSleep",sleep) &&
            load(sl::kFeaturePCL,"slPCLSetMarker",marker) &&
            report(info)==sl::Result::eOk && info.lowLatencyAvailable;
        if(reflex && set(opts)!=sl::Result::eOk){
            if(boost) cemuLog_log(LogType::Force,"RTX Lab Reflex Boost rejected, retrying standard Reflex");
            opts.mode=sl::ReflexMode::eLowLatency;
            reflex=boost && set(opts)==sl::Result::eOk;
            boost=false;
        }
        if(generation){
            auto support=slIsFeatureSupported(sl::kFeatureDLSS_G,adapter);
            generation=reflex && support==sl::Result::eOk &&
                load(sl::kFeatureDLSS_G,"slDLSSGSetOptions",configure) &&
                load(sl::kFeatureDLSS_G,"slDLSSGGetState",query);
            sl::DLSSGState limits{};
            if(generation){
                if(query(viewport,limits,nullptr)!=sl::Result::eOk) generation=false;
                else {
                    minimum=limits.minWidthOrHeight;
                    maximum=BotwFramePolicy::maximum(limits.numFramesToGenerateMax);
                    const unsigned selected=BotwRtxMode::LimitGeneration(request,maximum);
                    nativeDynamic=selected==BotwRtxMode::Dynamic && limits.bIsDynamicMFGSupported==sl::eTrue;
                    adaptive=selected==BotwRtxMode::Dynamic && !nativeDynamic;
                    generation=selected!=BotwRtxMode::Off;
                    multiplier=selected==BotwRtxMode::Dynamic?2u:std::max(1u,selected);
                    if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG max={}x nativeDynamic={} requested={} backend={} target={} (0=monitor)",
                        maximum,limits.bIsDynamicMFGSupported==sl::eTrue,BotwRtxMode::Generations[request],
                        nativeDynamic?"Streamline Dynamic":adaptive?"Cemu adaptive":"fixed",target);
                    if(selected!=request) cemuLog_log(LogType::Force,"RTX Lab FG limited to {}x by Streamline",maximum);
                }
            }
            if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG minimum dimension {}",minimum);
            if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG support SL={} available={}",int(support),generation);
        }
        const auto mode=!generation?BotwFps::Mode::Off:adaptive?BotwFps::Mode::Adaptive:
                        nativeDynamic?BotwFps::Mode::Dynamic:BotwFps::Mode::Fixed;
        BotwFps::state.store({mode,reflex,reflex && boost});
        if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab Reflex low latency={} boost={}",reflex,reflex && boost);
    }
    void limitPresentation(unsigned factor){
        // Vulkan FG uses immediate presentation. Leave 5% headroom for VRR.
        // Reflex accounts for generated slots itself. At 240 Hz, 8772 us
        // limited 2x to 57 rendered / 114 presented FPS instead of 228.
        unsigned next=0;
        if(factor>1 && !nativeDynamic){
            const unsigned hz=refreshRate();
            if(hz>=60*factor)
                next=unsigned(std::ceil(1e6/(.95*hz)));
        }
        if(next==intervalUs || !set) return;
        sl::ReflexOptions opts{};
        opts.mode=boost?sl::ReflexMode::eLowLatencyWithBoost:sl::ReflexMode::eLowLatency;
        opts.frameLimitUs=next;
        if(set(opts)==sl::Result::eOk){
            intervalUs=next;
            if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG {}x Reflex interval {} us",factor,next);
        } else cemuLog_log(LogType::Force,"RTX Lab Reflex interval rejected");
    }
    void disable(){
        limitPresentation(1);
        if(!blocked){
            cemuLog_log(LogType::Force,"RTX Lab presentation error, disabling FG");
            BotwFps::state.store({BotwFps::Mode::Off,reflex,reflex && boost});
        }
        blocked=true;
    }
    void mark(sl::PCLMarker m){
        if(reflex && token && marker(m,*token)!=sl::Result::eOk) disable();
    }
    void begin(){
        if(!ready || failed || !reflex || token) return;
        ++serial;
        if(slGetNewFrameToken(token,&serial)!=sl::Result::eOk || !token){
            token=nullptr; disable(); return;
        }
        if(sleep(*token)!=sl::Result::eOk) disable();
        mark(sl::PCLMarker::eSimulationStart);
    }
    void draw(){
        begin();
        if(!token || drawing) return;
        mark(sl::PCLMarker::eSimulationEnd);
        mark(sl::PCLMarker::eRenderSubmitStart);
        drawing=true;
    }
    unsigned refreshRate() const {
        auto hwnd=static_cast<HWND>(WindowSystem::GetWindowInfo().window_main.surface);
        MONITORINFOEXW monitor{};
        monitor.cbSize=sizeof(monitor);
        DEVMODEW mode{};
        mode.dmSize=sizeof(mode);
        if(GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&monitor) &&
           EnumDisplaySettingsW(monitor.szDevice,ENUM_CURRENT_SETTINGS,&mode) && mode.dmDisplayFrequency>1)
            return mode.dmDisplayFrequency;
        return 60;
    }
    void adapt(bool valid){
        if(!adaptive || !generation) return;
        // Keep measuring rendered frames even while interpolation is suspended at 1x.
        auto now=std::chrono::steady_clock::now();
        if(!valid || !baseFrames){
            history={};
            baseStart=now;
            baseFrames=valid?1:0;
            return;
        }
        double seconds=std::chrono::duration<double>(now-baseStart).count();
        ++baseFrames;
        if(seconds<1.0) return;
        unsigned goal=target?target:refreshRate();
        double base=(baseFrames-1)/seconds;
        if(seconds<2.0 && baseFrames>=10){
            unsigned next=history.update(multiplier,maximum,base,goal);
            if(next!=multiplier)
                if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab Cemu adaptive {:.1f} base, target {} FPS: {}x -> {}x",base,goal,multiplier,next);
            multiplier=next;
        }else history={};
        baseStart=now;
        baseFrames=1;
    }
    void enable(bool on){
        if(!generation) return;
        unsigned desired=on?multiplier:1;
        if(running==desired) return;
        sl::DLSSGOptions opts{};
        opts.mode=desired==1?sl::DLSSGMode::eOff:nativeDynamic?sl::DLSSGMode::eDynamic:sl::DLSSGMode::eOn;
        opts.numFramesToGenerate=std::max(1u,desired-1);
        if(nativeDynamic) opts.dynamicTargetFrameRate=float(target);
        if(adaptive && on) opts.flags=sl::DLSSGFlags::eRetainResourcesWhenOff;
        opts.onErrorCallback=[](const sl::APIError& error){
            cemuLog_log(LogType::Force,"RTX Lab FG async Vulkan result {}",int(error.vkRes));
        };
        auto result=configure(viewport,opts);
        if(result!=sl::Result::eOk){
            cemuLog_log(LogType::Force,"RTX Lab FG options rejected SL={}",int(result));
            disable();
            return;
        }
        running=desired;
        limitPresentation(running);
        active=running>1;
        BotwFps::counts.store(0);
        samples=presented=0;
        start=std::chrono::steady_clock::now();
        if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG {} active={}",nativeDynamic?"Dynamic":fmt::format("{}x",running),active);
    }
    void before(){
        draw();
        mark(sl::PCLMarker::eRenderSubmitEnd);
        const bool valid=resolved && compatible && !failed && !blocked && token;
        adapt(valid);
        enable(valid);
        mark(sl::PCLMarker::ePresentStart);
    }
    // The guest runs independently. This is a renderer interval, not input latency.
    void measure(){
        sl::ReflexState info{};
        double total=0;
        unsigned count=0;
        if(report(info)==sl::Result::eOk && info.latencyReportAvailable){
            for(const auto& f:info.frameReport){
                if(!f.simStartTime || f.gpuRenderEndTime<=f.simStartTime) continue;
                total+=double(f.gpuRenderEndTime-f.simStartTime);
                ++count;
            }
        }
        if(count)
            cemuLog_log(LogType::Force,"RTX Lab Reflex renderer start to GPU end {:.2f} ms over {} frames, FG={}",total/count/1000.,count,active);
        else if(serial<=240) cemuLog_log(LogType::Force,"RTX Lab Reflex no complete driver timing reports");
    }
    void after(){
        mark(sl::PCLMarker::ePresentEnd);
        if(active){
            sl::DLSSGState state{};
            if(query(viewport,state,nullptr)!=sl::Result::eOk) disable();
            else {
                presented+=state.numFramesActuallyPresented;
                if(++samples==120){
                    auto now=std::chrono::steady_clock::now();
                    double seconds=std::chrono::duration<double>(now-start).count();
                    if(BotwRtxMode::Diagnostics()) cemuLog_log(LogType::Force,"RTX Lab FG status={} real={:.1f} presented={:.1f} FPS ({}/{})",
                        int(state.status),samples/seconds,presented/seconds,presented,samples);
                    if(state.status==sl::DLSSGStatus::eFailResolutionTooLow) compatible=false;
                    else if(state.status!=sl::DLSSGStatus::eOk) disable();
                    else BotwFps::publish(samples/seconds,presented/seconds);
                    start=now; samples=presented=0;
                }
            }
        }
        if(reflex && token && serial%240==0 && BotwRtxMode::Diagnostics()) measure();
        token=nullptr;
        drawing=scene=resolved=false;
        begin();
    }
};
inline Presentation pacing;
