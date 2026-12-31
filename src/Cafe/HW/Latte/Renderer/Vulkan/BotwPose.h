#pragma once
// Included in BotwMotion. A projected matrix origin is only a search hint.
// The shader checks the observed image and depth before changing any vector.
// Keep dense per-frame storage. Reuse capacity, including the transform palettes.
struct Pose {
    uint64 key;
    unsigned first,count;
    bool duplicate;
};
struct Poses {
    static constexpr unsigned mask=16383;
    uint16_t table[mask+1]{};
    std::vector<Pose> items;
    std::vector<glm::vec3> points;
    unsigned slot(uint64 key) const {
        unsigned i=unsigned((key^(key>>32)) * 11400714819323198485ull >> 50);
        while(table[i] && items[table[i]-1].key!=key) i=(i+1)&mask;
        return i;
    }
    void clear(){
        if(items.empty()) return;
        std::memset(table,0,sizeof(table));
        items.clear(); points.clear();
    }
};
inline Poses buffers[2];
inline unsigned current{};
inline Poses& currentPoses(){return buffers[current];}
inline void recordPose(LatteDecompilerShader* vs,uint32 index,uint32 count,uint32 base){
    auto& poses=currentPoses();
    if(!vs || poses.items.size()>=6000) return;
    auto* b=LatteGPUState.contextRegister+mmSQ_VTX_UNIFORM_BLOCK_START+14;
    unsigned size=b[1]+1;
    if(size<48 || size>0x1800) return;
    auto* fetch=LatteSHRC_GetActiveFetchShader();
    if(!fetch) return;
    uint64 key=vs->baseHash;
    auto mix=[&](uint32 v){key=(key^v)*1099511628211ULL;};
    mix(index); mix(count); mix(base); mix(size);
    for(auto& group:fetch->bufferGroups)
        if(group.hasVtxIndexAccess)
            mix(LatteGPUState.contextRegister[mmSQ_VTX_ATTRIBUTE_BLOCK_START+7*group.attributeBufferIndex]);
    auto& slot=poses.table[poses.slot(key)];
    if(slot){ poses.items[slot-1].duplicate=true; return; }
    poses.items.push_back({key,unsigned(poses.points.size()),0,false});
    slot=uint16_t(poses.items.size());
    // Small Shape blocks start with one transform. Larger blocks can be palettes.
    float data[0x1800/4];
    unsigned n=size>=0xa00?size/48:1;
    if(!BotwProbe::copyUniform(data,b[0],n*48)) return;
    for(unsigned i=0;i<n;i++){
        auto* a=data+i*12;
        glm::dvec3 x(a[0],a[1],a[2]),y(a[4],a[5],a[6]),z(a[8],a[9],a[10]);
        double det=std::abs(glm::dot(glm::cross(x,y),z));
        if(!(det>.001 && det<1000)) break;
        ++poses.items.back().count;
        poses.points.emplace_back(a[3],a[7],a[11]);
    }
}
inline void projectPoses(void* buf,bool valid){
    // Mapped upload memory may be write-combined. Do all random accesses in cached RAM.
    static std::vector<glm::vec4> cells;
    const int cols=seedColumns(), rows=seedRows();
    cells.assign(cols*rows,glm::vec4(0));
    auto& poses=currentPoses();
    auto& oldPoses=buffers[1-current];
    if(valid) for(auto& pose:poses.items){
        if(pose.duplicate || !pose.count) continue;
        auto idx=oldPoses.table[oldPoses.slot(pose.key)];
        if(!idx) continue;
        auto& prior=oldPoses.items[idx-1];
        if(prior.duplicate || prior.count!=pose.count) continue;
        for(unsigned i=0;i<pose.count;i++){
            auto& p=poses.points[pose.first+i];
            auto& q=oldPoses.points[prior.first+i];
            if(p==q) continue;
            auto a=glm::dvec4(p,1),b=glm::dvec4(q,1);
            auto cur=vp*a, ref=previous*a, old=previous*b;
            if(!(cur.w>.01 && ref.w>.01 && old.w>.01)) continue;
            cur/=cur.w; ref/=ref.w; old/=old.w;
            if(!(std::abs(cur.x)<1 && std::abs(cur.y)<1 && std::abs(cur.z)<=1)) continue;
            glm::dvec2 delta((old.x-ref.x)*W*.5,(old.y-ref.y)*viewport.z*H*.5);
            if(!(glm::length(delta)>.6 && glm::length(delta)<96)) continue;
            int x=int((cur.x+1)*W/64),y=int((cur.y*viewport.z+1)*H/64);
            float d=float((cur.z-viewport.y)/viewport.x);
            for(int j=std::max(0,y-1);j<=std::min(rows-1,y+1);j++)
                for(int k=std::max(0,x-1);k<=std::min(cols-1,x+1);k++){
                    auto& cell=cells[j*cols+k];
                    if(!cell.w || cell.z>d)
                        cell={float(delta.x),float(delta.y),d,pose.count>1?2.f:1.f};
                }
        }
    }
    std::memcpy(static_cast<char*>(buf)+sampleBytes,cells.data(),cells.size()*sizeof(glm::vec4));
    current=1-current;
}
