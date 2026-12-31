#pragma once
// Optional one-shot, native-format readback after BOTW's tone pass.
// Included inside BotwMotion. Never retain a game texture across draws.
namespace ToneProbe {
struct Capture {
    VkDevice device{};
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    uint64 submission{};
    uint32 header[10]{}; // frame, (width, height, VkFormat) x 3
    VkDeviceSize bytes{};

    void release(){
        if(device){
            vkDestroyBuffer(device,buffer,nullptr);
            vkFreeMemory(device,memory,nullptr);
        }
        *this={};
    }
    bool allocate(VulkanRenderer& r){
        device=r.GetLogicalDevice();
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=bytes;
        info.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if(vkCreateBuffer(device,&info,nullptr,&buffer)) return false;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,buffer,&req);
        VkPhysicalDeviceMemoryProperties props;
        vkGetPhysicalDeviceMemoryProperties(r.GetPhysicalDevice(),&props);
        constexpr auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for(unsigned i=0;i<props.memoryTypeCount;i++){
            if(!(req.memoryTypeBits&(1u<<i)) || (props.memoryTypes[i].propertyFlags&flags)!=flags) continue;
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
            if(!vkAllocateMemory(device,&ai,nullptr,&memory))
                return vkBindBufferMemory(device,buffer,memory,0)==VK_SUCCESS;
        }
        return false;
    }
    void sample(VulkanRenderer& r,VkCommandBuffer cmd,LatteTextureViewVk* a,LatteTextureViewVk* b,LatteTextureViewVk* dst){
        static const bool enabled=std::getenv("CEMU_BOTW_TONE_PROBE")!=nullptr;
        if(!enabled || !BotwRtxMode::IsBotw(CafeSystem::GetForegroundTitleId())) return;
        if(buffer){
            if(!r.HasCommandBufferFinished(submission)) return;
            void* data{};
            if(!vkMapMemory(device,memory,0,bytes,0,&data)){
                std::ofstream file(ActiveSettings::GetUserDataPath("tone.bin"),std::ios::binary);
                file.write(reinterpret_cast<char*>(header),sizeof(header));
                file.write(static_cast<char*>(data),bytes);
                vkUnmapMemory(device,memory);
            }
            release();
            return;
        }
        std::error_code ec;
        auto trigger=ActiveSettings::GetUserDataPath("tone.on");
        if(!fs::is_regular_file(trigger,ec)) return;
        LatteTextureViewVk* views[]={a,b,dst};
        header[0]=uint32(LatteGPUState.frameCounter);
        bytes=0;
        for(unsigned i=0;i<3;i++){
            auto* view=views[i];
            if(!view || view->firstMip || view->firstSlice) return;
            auto* tex=view->GetBaseImage();
            auto* h=header+1+3*i;
            sint32 w,hgt;
            tex->GetEffectiveSize(w,hgt,0);
            h[0]=w; h[1]=hgt;
            h[2]=uint32(tex->GetFormat());
            if(h[2]!=(i==2 ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_B10G11R11_UFLOAT_PACK32)
                || !h[0] || !h[1] || h[0]>8192 || h[1]>8192) return;
            bytes+=4ull*h[0]*h[1];
        }
        if(!fs::remove(trigger,ec)) return;
        if(!allocate(r)){ release(); return; }
        r.draw_endRenderPass();
        using R=VulkanRenderer;
        constexpr auto accesses=R::ANY_TRANSFER|R::IMAGE_READ|R::IMAGE_WRITE;
        VkBufferImageCopy region{};
        region.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        for(unsigned i=0;i<3;i++){
            auto* tex=views[i]->GetBaseImage();
            auto* h=header+1+3*i;
            region.imageExtent={h[0],h[1],1};
            tex->GetImageObj()->flagForCurrentCommandBuffer();
            r.barrier_image<accesses,R::TRANSFER_READ>(tex,region.imageSubresource,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            vkCmdCopyImageToBuffer(cmd,tex->GetImageObj()->m_image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer,1,&region);
            r.barrier_image<R::TRANSFER_READ,accesses>(tex,region.imageSubresource,tex->GetDefaultLayout());
            region.bufferOffset+=4ull*h[0]*h[1];
        }
        r.barrier_bufferRange<R::TRANSFER_WRITE,R::HOST_READ>(buffer,0,bytes);
        submission=r.GetCurrentCommandBufferId();
    }
};
inline Capture capture;
}
