#pragma once
// GPU timestamps, read asynchronously eight frames later. Enabled only for Lab measurements.

namespace BotwBench {
inline const bool enabled=std::getenv("CEMU_RTX_BENCH")!=nullptr;
struct Meter {
    static constexpr unsigned N=8, slots=8;
    VkQueryPool pool{};
    VkDevice device{};
    PFN_vkCmdWriteTimestamp stamp{};
    PFN_vkGetQueryPoolResults read{};
    double tick{},sum[N]{},pose{},host{},evaluate{};
    unsigned index{},mask{},count{},used{};
    uint64 previous{};
    using Clock=std::chrono::steady_clock;
    void mark(VkCommandBuffer cmd,unsigned n){
        if(!pool || (!mask && n) || (mask & (1u<<n))) return;
        stamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,pool,index*N+n);
        mask|=1u<<n;
    }
    void start(VulkanRenderer& r,VkCommandBuffer cmd){
        if(!enabled) return;

        if(!device){
            device=r.GetLogicalDevice();
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(r.GetPhysicalDevice(),&props);
            tick=props.limits.timestampPeriod*1e-6;
            stamp=(PFN_vkCmdWriteTimestamp)vkGetDeviceProcAddr(device,"vkCmdWriteTimestamp");
            read=(PFN_vkGetQueryPoolResults)vkGetDeviceProcAddr(device,"vkGetQueryPoolResults");
            VkQueryPoolCreateInfo ci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            ci.queryType=VK_QUERY_TYPE_TIMESTAMP;
            ci.queryCount=slots*N;
            if(!stamp || !read || !props.limits.timestampComputeAndGraphics ||
               vkCreateQueryPool(device,&ci,nullptr,&pool)!=VK_SUCCESS) return;
        }
        if(!pool) return;
        index=(index+1)%slots;
        if(used++>=slots){
            uint64 t[N]{};
            if(read(device,pool,index*N,N,sizeof(t),t,sizeof(uint64),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS){
                if(previous && t[0]>=previous && (t[0]-previous)*tick<100){
                    sum[0]+=(t[0]-previous)*tick;
                    for(unsigned i=1;i<N;i++) sum[i]+=(t[i]-t[i-1])*tick;
                    if(++count==120){
                        cemuLog_log(LogType::Force,"RTX GPU ms scene={:.3f} setup={:.3f} flow={:.3f} barrier={:.3f} dlss={:.3f} fxaa={:.3f} blit={:.3f} hudTV={:.3f} CPU pose={:.3f} evaluate={:.3f} host={:.3f}",
                            sum[0]/count,sum[1]/count,sum[2]/count,sum[3]/count,sum[4]/count,sum[5]/count,sum[6]/count,sum[7]/count,pose/count,evaluate/count,host/count);
                        for(auto& s:sum) s=0;
                        pose=host=evaluate=0; count=0;
                    }
                }
                previous=t[N-1];
            }else previous=0;
        }
        vkCmdResetQueryPool(cmd,pool,index*N,N);
        mask=0;
        mark(cmd,0);
    }
    void close(){
        if(pool) vkDestroyQueryPool(device,pool,nullptr);
        *this={};
    }
};
inline Meter meter;
}
