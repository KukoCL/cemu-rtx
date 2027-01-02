#pragma once
// One invocation per 4x4 block. Residuals point into the previous frame.
constexpr auto shader=R"glsl(#version 450
layout(local_size_x=8,local_size_y=8) in;
layout(binding=0) uniform sampler2D depthTex;
layout(binding=1,rg16f) uniform image2D velocity;
layout(binding=2,std430) buffer Samples {
    vec4 grid[GRID_SIZE];
    vec4 seed[];
};
layout(binding=3) uniform sampler2D colorTex;
layout(binding=4,std430) buffer History { uint frames[]; };
layout(push_constant) uniform Params { mat4 reproj; vec4 viewport; int mode; vec2 jitter; vec2 oldJitter; };
#ifdef RTX
#ifdef PACKED
layout(binding=5,rgb10_a2)
#else
layout(binding=5,rgba16f)
#endif
 uniform writeonly image2D dlssColor;
layout(binding=6,r32f) uniform writeonly image2D dlssDepth;
#endif
#define size imageSize(velocity)
#define area (size.x*size.y)
int addr(ivec2 p){ return p.y*size.x+p.x; }
bool inside(ivec2 p){ return all(greaterThanEqual(p,ivec2(0))) && all(lessThan(p,size)); }
vec2 old(ivec2 p){
    return unpackHalf2x16(frames[(1-int(viewport.w))*area+addr(clamp(p,ivec2(0),size-1))]);
}
vec2 now(ivec2 p){
    return vec2(dot(texelFetch(colorTex,p,0).rgb,vec3(.2126,.7152,.0722)),texelFetch(depthTex,p,0).r);
}
vec3 camera(ivec2 p,float d){
    vec2 xy=((vec2(p)+.5-jitter)/vec2(size)*2-1)*vec2(1,viewport.z);
    vec4 prev=reproj*vec4(xy,d*viewport.x+viewport.y,1);
    if(prev.w<=1e-6) return vec3(0,0,-1);
    return vec3((prev.xy/prev.w-xy)*vec2(1,viewport.z)*.5*vec2(size)+oldJitter-jitter,
                (prev.z/prev.w-viewport.y)/viewport.x);
}
bool consistent(float a,float b){
    return abs(a-b)<max(.0015,.10*(1.-a));
}
bool valid(ivec2 p,vec3 c){
    if(any(greaterThan(abs(c.xy),vec2(256,144))) || c.z<0 || c.z>1.001) return false;
    ivec2 q=p+ivec2(round(c.xy));
    return inside(q) && consistent(c.z,old(q).y);
}
const ivec2 samples[5]=ivec2[](ivec2(0),ivec2(-2,-2),ivec2(1,-2),ivec2(-2,1),ivec2(1,1));
vec2 patchData[5];
float score(ivec2 q,float dz){
    if(any(lessThan(q,ivec2(2)))||any(greaterThanEqual(q,size-1))) return 10.;
    float cost=0.;
    for(int i=0;i<5;i++){
        vec2 v=old(q+samples[i]);
        float z=patchData[i].y+dz;
        cost+=abs(v.x-patchData[i].x)+min(.16,abs(v.y-z)/max(.01,1.-z));
    }
    return cost*.2;
}
#if defined(RTX) && !defined(PIXELS) && !defined(LEGACY_FLOW)
// A subpixel shift can change the nearest texel on a stationary detail.
// Test the full 2x2 history footprint before trusting a block displacement.
bool patchMoved(ivec2 origin,float dz){
    int changed=0;
    for(int i=0;i<5;i++){
        ivec2 q=origin+samples[i];
        vec2 a=old(q), b=old(q+ivec2(1,0)), c=old(q+ivec2(0,1)), d=old(q+1);
        vec2 lo=min(min(a,b),min(c,d)), hi=max(max(a,b),max(c,d));
        vec2 v=patchData[i]+vec2(0,dz);
        vec2 nearest=clamp(v,lo,hi);
        if(abs(v.x-nearest.x)>.018 || !consistent(v.y,nearest.y)) ++changed;
    }
    return changed>=2;
}
#endif
void main(){
    ivec2 id=ivec2(gl_GlobalInvocationID.xy);
#ifdef PIXELS
    ivec2 a=id;
    if(!inside(a)) return;
    ivec2 blockID=a/4;
    vec2 correction=unpackHalf2x16(frames[2*area+blockID.y*((size.x+3)/4)+blockID.x]);
    ivec2 p=min(blockID*4+2,size-1);
#else
    if(mode==2){
        ivec2 p=id*8+4;
        if(any(greaterThanEqual(id,(size+7)/8))) return;
        p=min(p,size-1);
        vec2 t=now(p), v=imageLoad(velocity,p).xy;
#ifdef FG_EDGE_DEPTH
        t.y=texelFetch(depthTex,ivec2(p.x,clamp(p.y,4,size.y-5)),0).r;
#endif
        vec3 c=camera(p,t.y);
        int k=3*(id.y*((size.x+7)/8)+id.x);
#ifdef RTX
        // Reapply sample offsets only for comparisons to the jittered history.
        vec2 lookup=v+oldJitter-jitter;
        ivec2 q=p+ivec2(round(lookup));
        vec2 prior=old(q);
        ivec2 block=p/4;
        vec2 delta=unpackHalf2x16(frames[2*area+block.y*((size.x+3)/4)+block.x]);
        grid[k]=vec4(v,t.y,valid(p,c)?1.:0.);
        grid[k+1]=vec4(c.xy-oldJitter+jitter,delta);
        grid[k+2]=vec4(t.x,abs(t.x-prior.x),abs(prior.y-c.z)/max(.0015,.1*(1.-c.z)),inside(q)?1.:0.);
#else
        grid[k]=vec4(v,t.y,valid(p,c)?1.:0.);
        grid[k+1]=vec4(c.xy,abs(t.x-old(p).x),abs(t.x-old(p+ivec2(round(v))).x));
        vec4 hint=seed[(p.y/32)*((size.x+31)/32)+p.x/32];
        grid[k+2]=vec4(abs(t.x-old(p+ivec2(round(clamp(c.xy,vec2(-512),vec2(512))))).x),hint.w,t.x,old(p).x);
#endif
        return;
    }
    ivec2 base=id*4,p=base+2;
#ifdef RTX
    if(!inside(base)) return;
    int blockIndex=2*area+id.y*((size.x+3)/4)+id.x;
    // Edge blocks have no full search patch. Use geometric motion there.
    if(!inside(base+3)){
        frames[blockIndex]=0u;
        return;
    }
#endif
    if(!inside(p)) return;
    vec2 t=now(p), correction=vec2(0);
    vec3 c=camera(p,t.y);
    float expected=c.z-t.y;
    if((mode==1 || mode==3) && all(lessThan(abs(c.xy),vec2(256,144))) && c.z>=0 && c.z<=1.001){
        ivec2 q=p+ivec2(round(c.xy));
        if(inside(q) && abs(old(q).x-t.x)>.018){
            for(int i=0;i<5;i++) patchData[i]=now(p+samples[i]);
            float initial=score(q,expected),best=initial;
            ivec2 choice=q;
            vec4 hint=seed[(p.y/32)*((size.x+31)/32)+p.x/32];
            if(hint.w>0 && consistent(t.y,hint.z)){
                ivec2 a=q+ivec2(round(hint.xy));
                float cost=score(a,expected);
                if(cost<best){ best=cost; choice=a; }
            }
            for(int stepSize=8;stepSize>0;stepSize/=2){
                ivec2 origin=choice;
                for(int axis=0;axis<4;axis++){
                    ivec2 a=origin+ivec2(axis==0?1:axis==1?-1:0,axis==2?1:axis==3?-1:0)*stepSize;
                    float cost=score(a,expected)+.001*length(vec2(a-q));
                    if(cost<best){ best=cost; choice=a; }
                }
            }
            if(best<.55*initial && best<.06 && consistent(c.z,old(choice).y)){
                correction=vec2(choice-q);
#if defined(RTX) && !defined(LEGACY_FLOW)
                // Only filter residuals at rest or during very slow camera
                // movement. The pixel pass still exports geometric motion.
                if(length(c.xy-oldJitter+jitter)<.5 && !patchMoved(p+ivec2(floor(c.xy)),expected))
                    correction=vec2(0);
#endif
            }
        }
    }
#ifdef RTX
    frames[blockIndex]=packHalf2x16(correction);
    return;
#endif
#endif
#ifdef PIXELS
    {
#else
    for(int y=0;y<4;y++) for(int x=0;x<4;x++){
        ivec2 a=base+ivec2(x,y);
        if(!inside(a)) continue;
#endif
        vec3 rgb=texelFetch(colorTex,a,0).rgb;
        vec2 v=vec2(dot(rgb,vec3(.2126,.7152,.0722)),texelFetch(depthTex,a,0).r);
#ifdef RTX
#ifdef FG_EDGE_DEPTH
        // Jitter can expose clear depth along the horizontal edges. Use the
        // nearest interior depth for both reprojection and the tagged depth
        // buffer, keeping each pixel's own coordinates and scene color.
        if(a.y<4 || a.y>=size.y-4){
            ivec2 edge=ivec2(a.x,clamp(a.y,4,size.y-5));
            v.y=texelFetch(depthTex,edge,0).r;
        }
#endif
        imageStore(dlssColor,a,vec4(rgb,1.0));
        imageStore(dlssDepth,a,vec4(v.y));
#endif
        frames[int(viewport.w)*area+addr(a)]=packHalf2x16(v);
        // Identity reprojection leaves only jitter, which cancels on export.
        // Still search all blocks and validate moving objects normally.
        if(mode==3 && all(equal(correction,vec2(0)))){
            imageStore(velocity,a,vec4(0));
            return;
        }
        vec3 m=camera(a,v.y);
        vec2 result=vec2(0);
        bool matched=false;
        if(mode==1 || mode==3){
            if(valid(a,m)){ result=m.xy; matched=true; }
            if(any(notEqual(correction,vec2(0))) && consistent(texelFetch(depthTex,p,0).r,v.y)){
                vec3 candidate=m+vec3(correction,0);
                if(valid(a,candidate) && abs(old(a+ivec2(round(candidate.xy))).x-v.x)+.003 <
                    abs(old(a+ivec2(round(result))).x-v.x)){ result=candidate.xy; matched=true; }
            }
#ifdef RTX
#ifndef LEGACY_FLOW
            // A rounded lookup can land just across a silhouette. For slow
            // pans retain geometric motion only when another tap of the
            // projected footprint agrees in depth and luminance.
            if(!matched && m.z>=0. && m.z<=1.001){
                vec2 motion=m.xy-oldJitter+jitter;
                float speed=length(motion);
                if(speed>=.5 && speed<float(size.x)/320.){
                    ivec2 q=a+ivec2(round(m.xy));
                    vec2 fraction=m.xy-round(m.xy);
                    ivec2 axis=abs(fraction.x)>abs(fraction.y)
                        ?ivec2(sign(fraction.x),0):ivec2(0,sign(fraction.y));
                    if(inside(q+axis)){
                        vec2 tap=old(q+axis);
                        if(consistent(m.z,tap.y) && abs(tap.x-v.x)<.035){
                            result=m.xy;
                            matched=true;
                        }
                    }
                }
            }
#endif
            // Failed depth matches on thin silhouettes must not pin history
            // to the screen during pans. Preserve any successful local match.
            // Threshold in render pixels: 16 at native width, 8 in Performance.
            if(!matched && m.z>=0. && all(lessThan(abs(m.xy),vec2(size))) &&
               length(m.xy-oldJitter+jitter)>=float(size.x)/320.){
                result=m.xy;
                matched=true;
            }
#endif
        }
        // Lookup uses jittered samples. Export geometric motion only.
        if(matched) result-=oldJitter-jitter;
        imageStore(velocity,a,vec4(result,0,0));
    }
}
)glsl";
