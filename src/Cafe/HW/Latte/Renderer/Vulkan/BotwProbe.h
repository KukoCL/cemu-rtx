#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "BotwMatch.h"
#include <unordered_map>
#include <fstream>
#include <iomanip>
#include <unordered_set>
#include "config/ActiveSettings.h"
#include "config/BotwRtxMode.h"

// Diagnostic only. No GPU writes or readbacks. Use with portable BOTW EU v208.
namespace BotwProbe {
// Validate the bounds of mapped Wii U uniform buffers, including extended memory.
inline bool copyUniform(float* dest,uint32 addr,size_t bytes) {
    if (addr<0x10000000 || uint64(addr)+bytes>0x100000000ULL) return false;
    __try { std::memcpy(dest,memory_base+addr,bytes); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ?
        EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return false; }
    return true;
}
inline void sample(CachedFBOVk* fb, LatteDecompilerShader* vs, LatteDecompilerShader* ps,
                   LatteTextureViewVk** textures, uint32 indexAddr, uint32 count, uint32 baseVertex)
{
    static uint64 last = ~uint64(0);
    static bool enabled = false;
    static std::ofstream trace;
    static std::unordered_set<uint32> seen;
    static unsigned draws = 0;
    const uint64 frame = LatteGPUState.frameCounter;
    if (frame != last) {
        last = frame;
        if (enabled) trace.flush();
        enabled = false;
        if (frame % 120 > 3 || !BotwRtxMode::IsBotw(CafeSystem::GetForegroundTitleId())) return;
        std::error_code ec;
        if (!fs::exists(ActiveSettings::GetUserDataPath("probe.on"),ec)) return;
        if (!trace.is_open()) {
            trace.open(ActiveSettings::GetUserDataPath("probe.tsv"),std::ios::trunc);
            trace << std::setprecision(9);
        }
        if (!trace || trace.tellp() >= std::streampos(96*1024*1024)) return;
        draws = 0;
        seen.clear();
        enabled = true;
    }
    if (!enabled || !fb || !vs) return;
    ++draws;
    const auto extent = fb->GetExtend();
    // Read only the candidate camera data within mapped emulated memory.
    for (unsigned slot=0; slot<16; ++slot) {
        const auto* reg = LatteGPUState.contextRegister + mmSQ_VTX_UNIFORM_BLOCK_START + slot*7;
        uint32 addr = reg[0], size = reg[1]+1;
        if (size < 2304 || size > 2560 ||
            seen.size()>=64 || seen.contains(addr)) continue;
        float data[140];
        if (!copyUniform(data,addr,sizeof(data))) continue;
        seen.insert(addr);
        trace << "M\t" << frame << '\t' << draws << '\t' << slot << '\t' << addr << '\t' << size;
        for (float v:data) trace << '\t' << v;
        trace << '\n';
    }
    // Compare draw identities across a two-frame sample. Heuristic, not pixel coverage.
    struct Item { MvecRec rec{}; bool taken=false; };
    using Table = std::unordered_map<uint64,std::vector<Item>>;
    static Table previous;
    static unsigned eligible=0, matched=0, changed=0, unique=0;
    static uint64 firstFrame=~uint64(0);
    if (draws==1 && frame%120==0) {
        previous.clear();
        firstFrame=frame;
        eligible=matched=changed=unique=0;
    }
    if (draws==1 && frame%120==2 && firstFrame+2==frame)
        trace << "S\t" << frame-1 << '\t' << eligible << '\t' << matched << '\t' << changed << '\t' << unique << '\n';
    if (frame%120<2 && draws<=25000 && fb->hasDepthBuffer() && fb->calculateNumColorBuffers() && extent.width>=1000 && extent.width>extent.height) {
        // Context is often at 0 in uking materials, or 2 for GSys common.
        const auto* blocks=LatteGPUState.contextRegister+mmSQ_VTX_UNIFORM_BLOCK_START;
        unsigned shapeSlot=(blocks[8]+1==0x920 || blocks[1]+1==2320 || blocks[1]+1==2560)?2:1;
        const auto* reg=blocks+shapeSlot*7;
        uint32 addr=reg[0], size=reg[1]+1;
        auto* fetch=LatteSHRC_GetActiveFetchShader();
        Item item;
        if (size>=48 && size<=65536 && fetch && copyUniform(item.rec.feat,addr,48)) {
            auto& r=item.rec;
            r.prev=-1;
            r.nfeat=12;

            r.huge=mvec_huge(r.feat,12);
            uint64 key=vs->baseHash;
            auto mix=[&](uint64 v){ key=(key^v)*1099511628211ULL; };
            mix(shapeSlot); mix(ps?ps->baseHash:0); mix(indexAddr); mix(count); mix(baseVertex);
            for (const auto& group:fetch->bufferGroups)
                if (group.hasVtxIndexAccess)
                    mix(LatteGPUState.contextRegister[mmSQ_VTX_ATTRIBUTE_BLOCK_START+7*group.attributeBufferIndex]);
            if (frame%120==0) previous[key].push_back(item);
            else if (firstFrame+1==frame) {
                ++eligible;
                auto it=previous.find(key);
                if (it!=previous.end()) {
                    auto& bucket=it->second;
                    float best=1.01f,dist,jump;
                    Item* chosen=nullptr;
                    for (auto& old:bucket) {
                        if (!old.taken && mvec_candidate(&r,&old.rec,best,bucket.size()==1,1.f,&dist,&jump)) {
                            chosen=&old;
                            best=dist;
                            if (best==0) break;
                        }
                    }
                    if (chosen) {
                        chosen->taken=true;
                        ++matched;
                        if (best>0) ++changed;
                        if (bucket.size()==1) ++unique;
                    }
                }
            }
        }
    }
    if (frame%120!=0 || draws>25000) return;
    trace << "D\t" << frame << '\t' << draws << '\t' << extent.width << '\t' << extent.height
          << '\t' << std::hex << vs->baseHash << '\t' << (ps?ps->baseHash:0);
    auto logView = [](char kind,int idx,LatteTextureView* view) {
        if (!view || !view->baseTexture) return;
        auto* t=view->baseTexture;
        trace << '\t' << kind << idx << ':' << uint32(t->physAddress) << ':' << uint32(t->format)
              << ':' << uint32(view->firstMip) << ':' << uint32(view->firstSlice);
    };
    for (unsigned s=0;s<10;s++) {
        const auto* reg=LatteGPUState.contextRegister+mmSQ_VTX_UNIFORM_BLOCK_START+s*7;
        if (reg[0] && reg[1]<65536) trace << '\t' << 'B' << s << ':' << reg[1]+1 << ':' << reg[0];
    }
    logView('Z',0,fb->depthBuffer.texture);
    for (int i=0;i<8;++i) logView('C',i,fb->colorBuffer[i].texture);
    if (ps) for (int i=0;i<ps->resourceMapping.getTextureCount();++i) {
        auto unit=ps->resourceMapping.getRelativeTextureUnitFromRelativeBindingPoint(i);
        logView('T',unit,textures[LATTE_CEMU_PS_TEX_UNIT_BASE+unit]);
    }
    trace << std::dec << '\n';
}
}
