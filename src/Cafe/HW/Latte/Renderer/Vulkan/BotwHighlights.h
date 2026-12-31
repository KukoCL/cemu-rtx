#pragma once
// Included in BotwMotion. Both images are private, device-local and reused
// on the graphics queue. Neither resource changes the game's render targets.
namespace ToneProbe {
struct Highlights {
    BotwSL::Image guide, reference;
    VkImageView clean{};
    VkDevice device{};
    uint64 serial=~0ull;
    bool failed{}, logged{};

    void release(){
        if(device){
            guide.release(device);
            reference.release(device);
        }
        *this={};
    }

    bool copy(VulkanRenderer& r, VkCommandBuffer cmd, LatteTextureViewVk* view,
              BotwSL::Image& dst, VkFormat format){
        if(!view || view->firstMip || view->firstSlice || view->dim!=Latte::E_DIM::DIM_2D) return false;
        auto* tex=view->GetBaseImage();
        if(tex->GetFormat()!=format) return false;
        sint32 w,h;
        tex->GetEffectiveSize(w,h,0);
        if(w<320 || h<180 || w>8192 || h>8192) return false;
        if(!dst.image){
            device=r.GetLogicalDevice();
            VkPhysicalDeviceMemoryProperties props;
            vkGetPhysicalDeviceMemoryProperties(r.GetPhysicalDevice(),&props);
            auto alloc=[&](VkMemoryRequirements req,VkMemoryPropertyFlags flags,VkDeviceMemory& memory){
                for(unsigned i=0;i<props.memoryTypeCount;i++){
                    if(!(req.memoryTypeBits&(1u<<i)) || (props.memoryTypes[i].propertyFlags&flags)!=flags) continue;
                    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
                    return vkAllocateMemory(device,&ai,nullptr,&memory)==VK_SUCCESS;
                }
                return false;
            };
            if(!dst.create(device,alloc,w,h,format,VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT)){
                dst.release(device);
                failed=true;
                return false;
            }
        }
        // Never retire an in-flight view on a transient resolution change.
        if(dst.width!=unsigned(w) || dst.height!=unsigned(h)) return false;
        r.draw_endRenderPass();
        VkImageCopy region{};
        region.srcSubresource=region.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        region.extent={dst.width,dst.height,1};
        using R=VulkanRenderer;
        constexpr auto accesses=R::ANY_TRANSFER|R::IMAGE_READ|R::IMAGE_WRITE;
        tex->GetImageObj()->flagForCurrentCommandBuffer();
        r.barrier_image<accesses,R::TRANSFER_READ>(tex,region.srcSubresource,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        BotwSL::transition(cmd,dst.image,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyImage(cmd,tex->GetImageObj()->m_image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       dst.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
        BotwSL::transition(cmd,dst.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);
        r.barrier_image<R::TRANSFER_READ,accesses>(tex,region.srcSubresource,tex->GetDefaultLayout());
        return true;
    }

    void afterDraw(VulkanRenderer& r,VkCommandBuffer cmd,uint64 hash,LatteTextureViewVk* scene,LatteTextureViewVk* dst){
        if(hash==0x37040a485a29d54eULL){
            clean=nullptr;
            serial=~0ull;
            if(failed || HdrOutput::format.load()==HdrOutput::Format::SDR ||
               !BotwRtxMode::IsBotw(CafeSystem::GetForegroundTitleId())) return;
            const auto preview=HdrOutput::preview.load();
            if(!(preview ? preview->botwHighlights : GetConfig().hdrBotwHighlights.GetValue())) return;
            if(copy(r,cmd,scene,guide,VK_FORMAT_B10G11R11_UFLOAT_PACK32))
                serial=LatteGPUState.frameCounter;
        }else if((hash==0xf14bb57cd5c9cb77ULL || hash==0x0f2b9ee517917425ULL) &&
                 serial==LatteGPUState.frameCounter && !clean && dst){
            // Reuse the immutable reconstructed image when available. For
            // native FXAA or non-packed DLSS without FG take our own snapshot.
            if(BotwSL::pacing.scene && BotwSL::ready && !BotwSL::failed && !BotwSL::pacing.blocked)
                clean=BotwSL::packed ? BotwSL::output.view : BotwSL::preHud.view;
            if(!clean && copy(r,cmd,dst,reference,VK_FORMAT_A2B10G10R10_UNORM_PACK32))
                clean=reference.view;
        }
    }
};
inline Highlights highlights;
}
