#pragma once
// Included in BotwShadowRT. Keep FP32 operations close to the camera.
// The CPU subtracts eye * homogeneous W from the inverse matrices in FP64.
inline constexpr char reconstructShader[] = R"glsl(#version 450
layout(local_size_x=64) in;
layout(binding=0,std430) readonly buffer Feedback { vec4 clip[]; };
layout(binding=1,std430) writeonly buffer Vertices { vec4 world[]; };
layout(push_constant) uniform Transform { mat4 relative; uvec4 range; uint material; float threshold; };
void main() {
    uint t = gl_GlobalInvocationID.x;
    if (t >= range.z) return;
    vec3 p[3];
    bool valid = true;
    for (uint i=0; i<3; ++i) {
        vec4 h = relative * clip[(range.x+t)*3+i];
        if (abs(h.w)<1e-8 || any(isnan(h)) || any(isinf(h))) { valid=false; break; }
        p[i] = h.xyz/h.w;
        if (any(greaterThan(abs(p[i]),vec3(100000)))) { valid=false; break; }
    }
    // Degenerate triangles keep the direct build count fixed even for bad W.
    // The BLAS reads RGB only. Store a UV triangle offset, sampler index and
    // alpha reference in the three unused W components of a cutout.
    uint stride = (material & 65536u) != 0u ? 4u : 1u;
    vec3 info = vec3(float(range.w+t*stride), float(material), threshold);
    for (uint i=0; i<3; ++i)
        world[(range.y+t)*3+i] = vec4(valid ? p[i] : vec3(0), info[i]);
}
)glsl";

inline constexpr char solarShader[] = R"glsl(#version 460
#extension GL_EXT_ray_query : require
#ifdef MATERIAL_COUNT
#extension GL_EXT_nonuniform_qualifier : require
layout(binding=5,std430) readonly buffer Coordinates { vec2 uv[]; };
layout(binding=6) uniform sampler2D textures[MATERIAL_COUNT];
#endif
layout(local_size_x=8,local_size_y=8) in;
layout(binding=1,std430) readonly buffer Vertices { vec4 world[]; };
layout(binding=2) uniform accelerationStructureEXT scene;
layout(binding=3) uniform sampler2D depthMap;
layout(binding=4,std430) writeonly buffer Mask { uint result[]; };
layout(binding=7,std140) uniform Settings {
    mat4 lightVP[2];
    uvec4 params; // far cutout start, complete near cascades, sequence, sample count
    vec4 disk; // tangent of angular radius, ray limit, reserved, far cascade available
};
#ifdef FILTER
layout(binding=8,std430) writeonly buffer Samples { uvec2 raw[]; };
#endif
#ifdef CAPTURE
layout(binding=11,std430) writeonly buffer Diagnostics { uint diagnostic[]; };
#endif
layout(push_constant) uniform Camera {
    mat4 relative;
    vec4 viewport;
    vec4 sun;
    vec2 jitter;
    uint probes;
    uint test;
    uvec4 starts;
};
#ifdef MATERIAL_COUNT
vec2 interpolateUV(uint base, uint stride, vec3 weights) {
    return uv[base]*weights.x + uv[base+stride]*weights.y + uv[base+2*stride]*weights.z;
}
float opacity(uint tex, vec2 st) {
    if (tex >= MATERIAL_COUNT || any(isnan(st)) || any(isinf(st))) return 0.;
    return textureLod(textures[nonuniformEXT(tex)],st,0.).a;
}
bool blocks(uint face, vec2 bc) {
    uint v = 3u*face;
    uint a = 3u*uint(world[v].w);
    uint m = uint(world[v+1].w);
    float ref = world[v+2].w;
    vec3 weights = vec3(1.-bc.x-bc.y,bc);
    if ((m & 65536u) == 0u)
        return opacity(m,interpolateUV(a,1u,weights)) >= ref;
    // Instanced draws use Sem8.xy[zw] and three independently interpolated
    // factors. The last factor is applied *after* the guest's saturation.
    float alpha = opacity(m & 255u,interpolateUV(a,4u,weights));
    uint second = (m >> 8) & 255u;
    if (second != 0u) alpha *= opacity(second-1u,interpolateUV(a+1u,4u,weights));
    vec2 factors = interpolateUV(a+2u,4u,weights);
    float fade = interpolateUV(a+3u,4u,weights).x;
    return fade*clamp(factors.x*(factors.y*alpha),0.,1.) > ref;
}
#ifdef MATERIAL_PROBES
// One directed test per cutout, including objects outside the camera. Force
// candidate traversal so an overlapping cascade cannot answer for this face.
// Save the raw taps at the known point for an independent host comparison.
void probeMaterial(uint face, uint dst) {
    uint group = face < starts.w-starts.z ? 2u : 4u;
    if (group==4u) face -= starts.w-starts.z;
    uint first = group==2u ? starts.z : params.x;
    uint v = 3u*(first+face);
    vec3 a=world[v].xyz, b=world[v+1].xyz, c=world[v+2].xyz;
    vec3 n=cross(b-a,c-a);
    diagnostic[dst]=0u;
    diagnostic[dst+1]=0u;
    diagnostic[dst+2]=0u;
    if (dot(n,n)<1e-12) return;
    n=normalize(n);
    const vec3 w=vec3(.5,.25,.25);
    uint m=uint(world[v+1].w), base=3u*uint(world[v].w);
    uint stride=(m & 65536u)!=0u ? 4u : 1u;
    uint second=(m>>8)&255u;
    diagnostic[dst+1]=floatBitsToUint(opacity(m&255u,interpolateUV(base,stride,w)));
    diagnostic[dst+2]=floatBitsToUint(second==0u ? 1. : opacity(second-1u,interpolateUV(base+1u,stride,w)));
    rayQueryEXT q;
    rayQueryInitializeEXT(q,scene,gl_RayFlagsNoOpaqueEXT | gl_RayFlagsTerminateOnFirstHitEXT,
                          255, a*w.x+b*w.y+c*w.z+n*.02,.019,-n,.021);
    bool found=false;
    while (rayQueryProceedEXT(q)) {
        if (rayQueryGetIntersectionTypeEXT(q,false)!=gl_RayQueryCandidateIntersectionTriangleEXT ||
            rayQueryGetIntersectionInstanceCustomIndexEXT(q,false)!=group ||
            rayQueryGetIntersectionPrimitiveIndexEXT(q,false)!=face) continue;
        found=true;
        if (blocks(first+face,rayQueryGetIntersectionBarycentricsEXT(q,false)))
            rayQueryConfirmIntersectionEXT(q);
    }
    diagnostic[dst]=!found ? 3u : (rayQueryGetIntersectionTypeEXT(q,true)==gl_RayQueryCommittedIntersectionTriangleEXT ? 1u : 2u);
}
#endif
#endif
// The far BLAS has a different instance mask. Never let distant LODs
// become a second copy of a nearby character or its contact shadow.
uint firstFace(uint group) { return group == 4u ? params.x : starts[min(group,3u)]; }
uint traceSun(vec3 origin, vec3 dir, float start, float end, uint mask, out float blocker) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q,scene,gl_RayFlagsTerminateOnFirstHitEXT,mask,origin,start,dir,end);
    uint rejected = 0u;
    while (rayQueryProceedEXT(q)) {
#ifdef MATERIAL_COUNT
        if (rayQueryGetIntersectionTypeEXT(q,false)!=gl_RayQueryCandidateIntersectionTriangleEXT) continue;
        uint group = rayQueryGetIntersectionInstanceCustomIndexEXT(q,false);
        uint face = firstFace(group) + rayQueryGetIntersectionPrimitiveIndexEXT(q,false);
        if (blocks(face,rayQueryGetIntersectionBarycentricsEXT(q,false)))
            rayQueryConfirmIntersectionEXT(q);
        else
            rejected = 4u;
#endif
    }
    blocker = 0.;
    if (rayQueryGetIntersectionTypeEXT(q,true)!=gl_RayQueryCommittedIntersectionTriangleEXT) return rejected;
    blocker = rayQueryGetIntersectionTEXT(q,true);
    uint value = 1u | rejected;
#ifdef CAPTURE
    if (test != 0u) {
        uint group = rayQueryGetIntersectionInstanceCustomIndexEXT(q,true);
        uint face = firstFace(group) + rayQueryGetIntersectionPrimitiveIndexEXT(q,true);
        value |= (face+1u)<<3;
    }
#endif
    return value;
}
vec3 receiver(ivec2 p, ivec2 size, float z) {
    vec2 xy = ((vec2(p)+.5-jitter)/vec2(size)*2.-1.)*vec2(1,viewport.z);
    vec4 h = relative * vec4(xy,z*viewport.x+viewport.y,1);
    return h.xyz/h.w;
}
// Prefer the neighbour on the same surface at silhouette discontinuities.
vec3 tangent(ivec2 p, ivec2 stepXY, ivec2 size, vec3 center) {
    ivec2 a = max(p-stepXY,ivec2(0)), b = min(p+stepXY,size-1);
    vec3 l = center-receiver(a,size,texelFetch(depthMap,a,0).x);
    vec3 r = receiver(b,size,texelFetch(depthMap,b,0).x)-center;
    return a==p || (b!=p && dot(r,r)<dot(l,l)) ? r : l;
}
vec2 octEncode(vec3 v) {
    v /= dot(abs(v),vec3(1));
    return v.z>=0. ? v.xy : (1.-abs(v.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(v.xy,vec2(0)));
}
// Feather inside the old validity bounds. Overlap between layers must not
// reduce coverage when the receiver leaves just one of them.
float coverageAt(vec3 point) {
    float weight=0.;
    for (uint i=0u;i<2u;++i) {
        if ((params.y & (1u<<i))==0u) continue;
        vec4 c = lightVP[i]*vec4(point,1.);
        if (c.w<=0.) continue;
        vec3 q=abs(c.xyz)/c.w;
        float edge=min(.96-max(q.x,q.y),2.*(1.-q.z));
        weight=max(weight,smoothstep(0.,.12,edge));
    }
    return weight;
}
float noise(ivec2 p) {
    // Interleaved gradient noise with a low-discrepancy temporal shift.
    return fract(52.9829189*fract(dot(vec2(p),vec2(.06711056,.00583715))));
}
vec3 sampleDirection(vec3 u, vec3 v, uint i, uint count, vec2 shift) {
    float angle = 6.2831853*fract(float(i)*.618033989+shift.x);
    float radius = disk.x*sqrt((float(i)+shift.y)/float(count));
    return normalize(sun.xyz+radius*(cos(angle)*u+sin(angle)*v));
}
void storeSample(uint idx, float vis, float fade, float coverage, bool valid, vec3 n, float blocker, float ref, float footprint) {
    // Range and geometry confidence are independent. During a dump the
    // other seven raw sample bits travel in the diagnostic face word.
    uint sampleBits=uint(round(255.*vis));
    uint packed = sampleBits | (uint(round(127.*fade))<<8) | (valid?32768u:0u)
                | (uint(round(127.*coverage))<<16) | ((sampleBits&128u)<<16) | (uint(round(255.*ref))<<24);
#ifdef FILTER
    float span=clamp(disk.x*blocker/max(footprint,.0001),0.,1.);
    uint features=packUnorm4x8(vec4(.5+.5*octEncode(n),sqrt(clamp(blocker/100.,0.,1.)),0.));
    raw[idx] = uvec2(packed,features | (uint(round(span*127.))<<24) | (params.w==1u?0x80000000u:0u));
#else
    result[idx] = packed;
#endif
}
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size = textureSize(depthMap,0);
    if (any(greaterThanEqual(p,size))) return;
    uint idx = uint(p.y*size.x+p.x);
#ifdef MATERIAL_PROBES
    if (idx<probes) probeMaterial(idx,uint(size.x*size.y)+1u+idx*3u);
#endif
#ifdef CAPTURE
    if (test!=0u) diagnostic[idx]=127u<<23; // untraced pixels have raw visibility 255
    if (idx==0 && test!=0u) {
        uint bits=0u;
        for (uint i=0; i<min(starts.z,256u); ++i) {
            vec3 a=world[i*3].xyz, b=world[i*3+1].xyz, c=world[i*3+2].xyz;
            vec3 n=cross(b-a,c-a);
            if (dot(n,n)<1e-6) continue;
            n=normalize(n);
            vec3 o=(a+b+c)/3. + n*.02;
            float ignored;
            bits=4u | (traceSun(o,-n,.019,.021,1u,ignored)&1u) | ((traceSun(o,n,.019,.021,1u,ignored)&1u)<<1);
            break;
        }
        diagnostic[size.x*size.y]=bits;
    }
#endif
    bool solo = sun.w>.5;
    float d = texelFetch(depthMap,p,0).x;
    vec3 point = receiver(p,size,d);
    float dist = length(point);
    if (!(d>0. && d<1. && dist<viewport.w)) {
        storeSample(idx,1.,solo?1.:0.,solo?1.:0.,false,vec3(0,0,1),0.,1.,1.);
        return;
    }
    vec3 dx=tangent(p,ivec2(1,0),size,point), dy=tangent(p,ivec2(0,1),size,point);
    vec3 n=cross(dx,dy);
    float footprint=max(length(dx),length(dy));
    float limit=clamp(.035*dist,.05,1.5);
    bool valid=dot(n,n)>1e-16 && footprint<limit;
    n=valid?normalize(n):sun.xyz;
    if (dot(n,sun.xyz)<0.) n=-n;
    float slope=1.-dot(n,sun.xyz);
    float bias=clamp(.002+.22*footprint+.005*slope,.003,.024);
    float start=valid ? clamp(.004+.45*footprint+.004*slope,.006,.04) : .035;
    vec3 origin=point+n*(valid?bias:0.);
    // Transition to the distant LOD over 12 units. Far misses are never
    // allowed to erase a shadow from an unrepresented material.
    float farMix = disk.w>0. ? smoothstep(68.,80.,dist) : 0.;
    uint mask=farMix==1.?3u:1u;
    float fade=solo?1.:1.-smoothstep(.85*viewport.w,viewport.w,dist);
    float coverage=solo ? 1. : (valid ? coverageAt(point)*(1.-smoothstep(.75*limit,limit,footprint)) : 0.);
    float blocker=0.;
    float sum=0.;
    vec3 u=normalize(cross(sun.xyz,abs(sun.y)<.95?vec3(0,1,0):vec3(1,0,0)));
    vec3 v=cross(sun.xyz,u);
    vec2 shift=vec2(0.,.5);
#ifdef FILTER
    shift=fract(vec2(noise(p),noise(p.yx+37))+float(params.z & 1023u)*vec2(.754877666,.569840296));
#endif
    for (uint i=0u;i<params.w;++i) {
        vec3 dir=sampleDirection(u,v,i,params.w,shift);
        float t;
        uint ray=traceSun(origin,dir,start,disk.y,mask,t);
        float visible=(ray&1u)==0u?1.:0.;
        if (visible>0. && farMix>0. && farMix<1.) {
            float tf;
            uint distant=traceSun(origin,dir,start,disk.y,2u,tf);
            if ((distant&1u)!=0u) { visible-=farMix; t=tf; }
        }
        if (t>0.) blocker=blocker==0.?t:min(blocker,t);
        sum+=visible;
    }
    float vis=sum/float(params.w);
    float ref=vis;
#ifdef CAPTURE
    if (test!=0u) {
        float t;
        uint center=traceSun(origin,sun.xyz,start,disk.y,farMix>0.?3u:1u,t);
        diagnostic[idx]=center | ((center&1u)==0u && coverage>0.?2u:0u)
                      | ((uint(round(255.*vis))&127u)<<23);
        if (disk.x>0.) {
            ref=0.;
            for (uint i=0u;i<32u;++i) {
                vec3 dir=sampleDirection(u,v,i,32u,vec2(0.,.5));
                uint ray=traceSun(origin,dir,start,disk.y,mask,t);
                float lit=(ray&1u)==0u?1.:0.;
                if (lit>0. && farMix>0. && farMix<1. && (traceSun(origin,dir,start,disk.y,2u,t)&1u)!=0u) lit-=farMix;
                ref+=lit/32.;
            }
        }
    }
#endif
    storeSample(idx,vis,fade,coverage,valid && !solo,n,blocker,ref,valid?footprint:1.);
}
)glsl";

// The motion vectors used by DLSS are generated after lighting. Reproject
// from the two unjittered camera transforms here, also when DLSS is off.
inline constexpr char solarHistoryShader[] = R"glsl(#version 450
layout(local_size_x=8,local_size_y=8) in;
layout(binding=3) uniform sampler2D depthMap;
layout(binding=4,std430) writeonly buffer Output { uint result[]; };
layout(binding=8,std430) readonly buffer Samples { uvec2 raw[]; };
layout(binding=9,std430) readonly buffer Previous { uvec2 old[]; };
layout(binding=10,std430) writeonly buffer Current { uvec2 nextSample[]; };
layout(push_constant) uniform History {
    mat4 toPrevious;
    vec4 viewport; // depth scale, offset, Y sign, history valid
    vec4 jitter;   // current, previous
    vec4 inverseW;
};
vec3 normal(vec2 oct) {
    vec2 xy=oct*2.-1.;
    vec3 n=vec3(xy,1.-dot(abs(xy),vec2(1)));
    n.xy+=mix(vec2(1),vec2(-1),greaterThanEqual(n.xy,vec2(0)))*max(0.,-n.z);
    return normalize(n);
}
vec4 clip(ivec2 p,ivec2 size) {
    vec2 xy=((vec2(p)+.5-jitter.xy)/vec2(size)*2.-1.)*vec2(1,viewport.z);
    return vec4(xy,texelFetch(depthMap,p,0).x*viewport.x+viewport.y,1.);
}
void main() {
    ivec2 p=ivec2(gl_GlobalInvocationID.xy), size=textureSize(depthMap,0);
    if (any(greaterThanEqual(p,size))) return;
    int k=p.y*size.x+p.x;
    uvec2 current=raw[k];
    if ((current.x & 32512u)==0u) {
        nextSample[k]=uvec2(0);
        result[k]=current.x;
        return;
    }
    vec4 c=clip(p,size);
    float z=1./dot(c,inverseW);
    if (!(z>0. && z<10000.)) {
        nextSample[k]=uvec2(0);
        result[k]=current.x;
        return;
    }
    vec4 meta=unpackUnorm4x8(current.y);
    vec3 feature=meta.xyz;
    vec3 n=normal(feature.xy);
    float vis=float(current.x&255u)/255.;
    float lo=vis, hi=vis, sum=vis, weights=1.;
    float mixedTaps=0.;
    float span=float((current.y>>24)&127u)/127.;
    // Respect depth breaks, surface orientation, and the native fallback.
    // A nearby blocker needs a much narrower kernel than a distant leaf.
    float contact=feature.z>0. ? 1.-smoothstep(.015,.055,feature.z) : 0.;
    for (int y=-1;y<=1;++y) for (int x=-1;x<=1;++x) {
        ivec2 q=p+ivec2(x,y);
        if ((x==0 && y==0) || any(lessThan(q,ivec2(0))) || any(greaterThanEqual(q,size))) continue;
        uvec2 tap=raw[q.y*size.x+q.x];
        if ((tap.x&32512u)==0u || ((tap.x^current.x)&32768u)!=0u) continue;
        vec3 f=unpackUnorm4x8(tap.y).xyz;
        float alignment=dot(n,normal(f.xy));
        float delta=abs(z-1./dot(clip(q,size),inverseW));
        if (!(alignment>.86 && delta<max(.012,z*.008))) continue;
        float value=float(tap.x&255u)/255.;
        mixedTaps+=4.*value*(1.-value);
        span=max(span,float((tap.y>>24)&127u)/127.);
        lo=min(lo,value);
        hi=max(hi,value);
        float nearTap=f.z>0. ? 1.-smoothstep(.015,.055,f.z) : 0.;
        float w=(x*y==0?.42:.20)*smoothstep(.86,.99,alignment)*(1.-.94*max(contact,nearTap));
        sum+=value*w;
        weights+=w;
    }
    // A high-contrast edge alone is not evidence of a penumbra. Give
    // unanimous rays precedence unless nearby disk samples disagree too.
    float uncertainty=max(4.*vis*(1.-vis),smoothstep(.3,4.,mixedTaps));
    if ((current.y&0x80000000u)!=0u) uncertainty=1.;
    // Keep subpixel penumbrae sharp, particularly during a fast camera pan.
    uncertainty*=mix(.20,1.,smoothstep(.1,.95,span));
    float filtered=mix(vis,sum/weights,mix(.015,.84,uncertainty));
    float age=1.;
    float coverage=float((current.x>>16)&127u)/127.;
    vec4 h=toPrevious*c;
    vec2 pixel=(h.xy/h.w*vec2(1,viewport.z)+1.)*.5*vec2(size)+jitter.zw;
    if (viewport.w>0. && h.w>0. && all(greaterThanEqual(pixel,vec2(0))) && all(lessThan(pixel,vec2(size)))) {
        ivec2 q=ivec2(pixel);
        uvec2 previous=old[q.y*size.x+q.x];
        vec2 prior=unpackHalf2x16(previous.x);
        vec4 f=unpackUnorm4x8(previous.y);
        // Split the existing history byte between age (1..8) and coverage.
        // Reproject the weight, never an old shadow onto newly visible geometry.
        float oldAge=float((previous.y>>24)&15u);
        bool sameSurface=oldAge>0. && abs(prior.x-h.w*z)<max(.012,.004*z) && dot(n,normal(f.xy))>.90;
        if (sameSurface && (current.x&32768u)!=0u) {
            float previousCoverage=float(previous.y>>28)/15.;
            coverage=clamp(coverage,previousCoverage-2./15.,previousCoverage+1./15.);
        }
        bool sameCaster=feature.z==0. || f.z==0. || abs(feature.z-f.z)<.035;
        if (sameSurface && sameCaster && prior.y>=lo-.05 && prior.y<=hi+.05) {
            age=min(oldAge+1.,8.);
            float weight=min(1.-1./age,mix(.86,.25,contact));
            // Limit lag when a blocker moves independently of the receiver.
            weight*=mix(.025,1.,uncertainty)*(1.-.75*smoothstep(.40,.85,abs(prior.y-filtered)));
            filtered=mix(filtered,clamp(prior.y,lo,hi),weight);
        }
    }
    uint metaBits=uint(age) | (uint(round(coverage*15.))<<4);
    nextSample[k]=uvec2(packHalf2x16(vec2(z,filtered)),(current.y&0xffffffu) | (metaBits<<24));
    result[k]=(current.x&~0x007f00ffu) | (uint(round(coverage*127.))<<16) | uint(round(filtered*255.));
}
)glsl";
