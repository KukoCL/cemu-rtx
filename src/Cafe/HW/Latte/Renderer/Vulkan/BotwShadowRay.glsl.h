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
    uint v = 3u*(starts.z+face);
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
    uint v = 3u*(starts.z+face);
    vec3 a=world[v].xyz, b=world[v+1].xyz, c=world[v+2].xyz;
    vec3 n=cross(b-a,c-a);
    result[dst]=0u;
    result[dst+1]=0u;
    result[dst+2]=0u;
    if (dot(n,n)<1e-12) return;
    n=normalize(n);
    const vec3 w=vec3(.5,.25,.25);
    uint m=uint(world[v+1].w), base=3u*uint(world[v].w);
    uint stride=(m & 65536u)!=0u ? 4u : 1u;
    uint second=(m>>8)&255u;
    result[dst+1]=floatBitsToUint(opacity(m&255u,interpolateUV(base,stride,w)));
    result[dst+2]=floatBitsToUint(second==0u ? 1. : opacity(second-1u,interpolateUV(base+1u,stride,w)));
    rayQueryEXT q;
    rayQueryInitializeEXT(q,scene,gl_RayFlagsNoOpaqueEXT | gl_RayFlagsTerminateOnFirstHitEXT,
                          255, a*w.x+b*w.y+c*w.z+n*.02,.019,-n,.021);
    bool found=false;
    while (rayQueryProceedEXT(q)) {
        if (rayQueryGetIntersectionTypeEXT(q,false)!=gl_RayQueryCandidateIntersectionTriangleEXT ||
            rayQueryGetIntersectionInstanceCustomIndexEXT(q,false)!=2 ||
            rayQueryGetIntersectionPrimitiveIndexEXT(q,false)!=face) continue;
        found=true;
        if (blocks(face,rayQueryGetIntersectionBarycentricsEXT(q,false)))
            rayQueryConfirmIntersectionEXT(q);
    }
    result[dst]=!found ? 3u : (rayQueryGetIntersectionTypeEXT(q,true)==gl_RayQueryCommittedIntersectionTriangleEXT ? 1u : 2u);
}
#endif
#endif
uint traceSun(vec3 origin, vec3 dir, float start, float end, uint lit) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, scene, gl_RayFlagsTerminateOnFirstHitEXT,
                          255, origin, start, dir, end);
    uint rejected = 0u;
    while (rayQueryProceedEXT(q)) {
#ifdef MATERIAL_COUNT
        // Only the cutout BLAS has non-opaque triangles. Rejected candidates
        // must leave traversal running (there may be a second leaf behind).
        if (rayQueryGetIntersectionTypeEXT(q,false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
        if (blocks(rayQueryGetIntersectionPrimitiveIndexEXT(q,false),rayQueryGetIntersectionBarycentricsEXT(q,false)))
            rayQueryConfirmIntersectionEXT(q);
        else
            rejected = 4u;
#endif
    }
    bool hit = rayQueryGetIntersectionTypeEXT(q,true) == gl_RayQueryCommittedIntersectionTriangleEXT;
    uint value = hit ? 1u : lit;
    // Diagnostics only. Attribute the committed face and count rays which
    // passed through at least one transparent texel, including eventual hits.
    if (test != 0u) {
        value |= rejected;
        if (hit) {
            uint group = rayQueryGetIntersectionInstanceCustomIndexEXT(q,true);
            uint face = starts[group] + rayQueryGetIntersectionPrimitiveIndexEXT(q,true);
            value |= (face+1u)<<3;
        }
    }
    return value;
}
vec3 receiver(ivec2 p, ivec2 size, float z) {
    vec2 xy = ((vec2(p)+.5-jitter)/vec2(size)*2.-1.)*vec2(1,viewport.z);
    vec4 h = relative * vec4(xy,z*viewport.x+viewport.y,1);
    return h.xyz/h.w;
}
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size = textureSize(depthMap,0);
    if (any(greaterThanEqual(p,size))) return;
    uint idx = uint(p.y*size.x+p.x);
#ifdef MATERIAL_PROBES
    if (idx<probes) probeMaterial(idx,uint(size.x*size.y)+1u+idx*3u);
#endif
    if (idx==0 && test!=0u) {
        // The centroid is strictly inside a non-degenerate captured face.
        // Two short rays from the same origin, first into it, then away.
        uint bits=0u;
        for (uint i=0; i<min(starts.z,256u); ++i) {
            vec3 a=world[i*3].xyz, b=world[i*3+1].xyz, c=world[i*3+2].xyz;
            vec3 n=cross(b-a,c-a);
            if (dot(n,n)<1e-6) continue;
            n=normalize(n);
            vec3 o=(a+b+c)/3. + n*.02;
            bits=4u | (traceSun(o,-n,.019,.021,0u)&1u) | ((traceSun(o,n,.019,.021,0u)&1u)<<1);
            break;
        }
        result[size.x*size.y]=bits;
    }
    // Zero means "keep the native visibility". Only the diagnostic isolation
    // pass forces misses to fully lit, independently of the game's map.
    uint lit = sun.w > 0.5 ? 2u : 0u;
    float d = texelFetch(depthMap,p,0).x;
    vec3 point = receiver(p,size,d);
    // Camera-to-receiver range is independent of the receiver-to-sun ray.
    if (d>=1.0 || d<=0.0 || any(isnan(point)) || dot(point,point)>viewport.w*viewport.w) {
        result[idx]=lit;
        return;
    }
    // Bias along the local depth normal. Avoid bridging silhouette edges.
    ivec2 x = min(p+ivec2(1,0),size-1), y = min(p+ivec2(0,1),size-1);
    vec3 dx=receiver(x,size,texelFetch(depthMap,x,0).x)-point;
    vec3 dy=receiver(y,size,texelFetch(depthMap,y,0).x)-point;
    vec3 n=cross(dx,dy);
    if (dot(n,n)>1e-16 && dot(dx,dx)<.25 && dot(dy,dy)<.25) {
        n=normalize(n);
        point+=n*sign(dot(n,sun.xyz))*.018;
    }
    result[idx]=traceSun(point,sun.xyz,.035,100.,lit);
}
)glsl";
