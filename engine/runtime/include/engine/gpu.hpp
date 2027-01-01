#pragma once
#include "streams.hpp"
#include <webgpu/webgpu.h>
#include <string>
#include <cstdio>
#include <atomic>
#include <chrono>
#include <memory>
namespace engine::render::gpu {
inline constexpr auto shader=R"WGSL(
struct Vertex {
    pos: vec4f,
    uv: vec2f,
    color: u32,
    image: u32
}
struct Raster {
    @builtin(position) pos: vec4f,
    @location(0) uv: vec2f,
    @location(1) color: vec4f,
    @location(2) @interpolate(flat) image: u32,
    @location(3) world:vec3f,
    @location(4) smoothNormal:vec3f
}
@group(0) @binding(0) var<storage,read> vertices: array<Vertex>;
@group(0) @binding(1) var<storage,read> pixels: array<u32>;
@vertex fn vs(@builtin(vertex_index) i: u32) -> Raster {
    return staticVertex(i);
}
fn staticVertex(i:u32)->Raster {
    let p=vertices[i];
    return Raster(p.pos,p.uv,unpack4x8unorm(p.color)*(255.0/128.0),p.image,worldPoint(p.pos,p.image),vec3f(0));
}
struct SourcePoint {
    position:vec4f,
    joints:u32,
    weights:u32,
    normal:vec2u
}
@group(0) @binding(2) var<storage,read> points:array<SourcePoint>;
@group(0) @binding(3) var<storage,read> instances:array<vec4u>;
// One group per instance, scanning the projected scene probes already
// uploaded for lighting. Reject only if every corner lies outside the
// same side plane. Leave near-plane crossings and rounding margins alone.
@group(0) @binding(1) var<storage,read_write> candidates:array<vec4u>;
var<workgroup> outside:atomic<u32>;
@compute @workgroup_size(64) fn rejectInstances(@builtin(workgroup_id) group:vec3u,
                                          @builtin(local_invocation_index) lane:u32){
    let index=arrayLength(&candidates)-1u-group.x;
    let entry=candidates[index];
    // A curved patch can extend outside its original control hull.
    if(lane==0u){atomicStore(&outside,15u);}
    workgroupBarrier();
    var mask=15u;
    for(var k=lane;k<entry.w;k+=64u){
        let p=vertices[entry.y+k].pos;
        let limit=p.w+max(0.01,abs(p.w)*0.002);
        mask &= select(1u,0u,p.x<=limit) | select(2u,0u,-p.x<=limit)
              | select(4u,0u,p.y<=limit) | select(8u,0u,-p.y<=limit);
        if(!(p.w>0.0) || any(p.xy!=p.xy)){mask=0u;}
        if(mask==0u){break;}
    }
    atomicAnd(&outside,mask);
    storageBarrier();
    workgroupBarrier();
    if(lane==0u && atomicLoad(&outside)!=0u && ((entry.z>>24u)&3u)==0u){candidates[index].w=0u;}
}
@vertex fn skin(@builtin(vertex_index) i:u32,@builtin(instance_index) instance:u32) -> Raster {
    return skinnedVertex(i,instance);
}
// Cubic PN triangles in posed space. One bit per directed edge identifies
// manifold neighbours with identical source positions, normals and bindings.
fn pnWeights(index:u32,rate:u32)->vec3f {
    let tri=index/3u;
    let row=u32(sqrt(f32(tri)));
    let column=tri-row*row;
    let corner=index%3u;
    let flip=(column&1u)!=0u;
    let r=row+select(0u,1u,corner==1u || (corner==2u && !flip));
    let c=column/2u+select(0u,1u,corner==2u || (corner==1u && flip));
    return vec3f(f32(rate-r),f32(r-c),f32(c))/f32(rate);
}
fn pnEdge(info:vec4u,i:u32,a:Raster,b:Raster,u:f32,v:f32,uvw:f32)->vec3f {
    let bit=info.z+i;
    let word=instances[info.y+bit/128u][(bit/32u)%4u];
    if((word&(1u<<(bit%32u)))==0u){return vec3f(0);}
    let n=a.smoothNormal;
    let m=b.smoothNormal;
    let d=a.pos-b.pos;
    let edge=triple(8u)*d.x-triple(11u)*d.y+triple(14u)*d.w;
    // Reject folded edges. Bound the displacement on coarse silhouettes.
    // Limit displacement on front-facing surfaces where small offsets can
    // push the body through close-fitting trim. Use only edge endpoints so
    // both incident triangles always evaluate the same curve.
    let deltaEye=triple(5u)-0.5*(a.world+b.world);
    let view=deltaEye*inverseSqrt(max(dot(deltaEye,deltaEye),1e-12));
    let facing=max(abs(dot(n,view)),abs(dot(m,view)));
    let bend=smoothstep(0.35,0.8,dot(n,m))*bitcast<f32>(info.w)*0.7*
             (1.0-0.97*smoothstep(0.12,0.55,facing));
    let ab=n*dot(edge,n);
    let ba=-m*dot(edge,m);
    // The PN centre control is the corner centroid plus one quarter
    // of the sum of the six cubic boundary control displacements.
    return bend*(u*v*(u*ab+v*ba)+0.5*uvw*(ab+ba));
}
fn skinnedVertex(i:u32,instance:u32)->Raster {
    var entry=instances[instance];
    if(entry.w==0u){return Raster(vec4f(2,2,2,1),vec2f(0),vec4f(0),0u,vec3f(0),vec3f(0));}
    let rate=1u+((entry.z>>24u)&3u);
    if(rate==1u){return poseVertex(i,entry);}
    let info=instances[entry.x];
    entry.x=info.x;
    entry.z &= 0x80ffffffu;
    let start=entry.z&0xffffffu;
    let size=3u*rate*rate;
    let local=i-start;
    let base=3u*(local/size);
    let w=pnWeights(local%size,rate);
    let a=poseVertex(start+base,entry);
    let b=poseVertex(start+base+1u,entry);
    let c=poseVertex(start+base+2u,entry);
    let xyz=w.x*w.y*w.z;
    let offsetPN=pnEdge(info,base,a,b,w.x,w.y,xyz)+pnEdge(info,base+1u,b,c,w.y,w.z,xyz)+
             pnEdge(info,base+2u,c,a,w.z,w.x,xyz);
    let right=triple(8u);
    let down=triple(11u);
    let depth=dot(offsetPN,triple(14u));
    let delta=vec4f(dot(offsetPN,right)/max(dot(right,right),1e-12),
        -dot(offsetPN,down)/max(dot(down,down),1e-12),depth*scalar(4u)/65535.0,depth);
    let pos=a.pos*w.x+b.pos*w.y+c.pos*w.z+delta;
    return Raster(pos,a.uv*w.x+b.uv*w.y+c.uv*w.z,a.color*w.x+b.color*w.y+c.color*w.z,
        a.image,worldPoint(pos,a.image),a.smoothNormal*w.x+b.smoothNormal*w.y+c.smoothNormal*w.z);
}
fn poseVertex(i:u32,entry:vec4u)->Raster {
    let src=points[i];
    var clip=vec4f(0);
    var axes:array<vec4f,3>;
    for(var shift=0u;shift<32u;shift+=8u){
        let weight=(src.weights>>shift)&255u;
        if(weight==0u){continue;}
        let row=entry.x+4u*((src.joints>>shift)&63u);
        for(var j=0u;j<4u;j++){
            let column=bitcast<vec4f>(instances[row+j]);
            clip+=column*(src.position[j]*f32(weight));
            if(j<3u){axes[j]+=column*f32(weight);}
        }
    }
    let p=vertices[entry.y+(i-(entry.z&0x7fffffffu))];
    // Intermediate presentations already have interpolated clip positions.
    if((entry.z&0x80000000u)!=0u){clip=p.pos;}
    var smoothNormal=vec3f(0);
    if((p.image&0x10000000u)!=0u && any(src.normal!=vec2u(0))){
        let local=vec3f(unpack2x16snorm(src.normal.x),unpack2x16snorm(src.normal.y).x);
        // Undo perspective scaling before taking the inverse transpose of
        // the blended linear transform. Translation never affects normals.
        let basis=mat3x3f(triple(8u),-triple(11u),triple(14u));
        let a=basis*axes[0].xyw;
        let b=basis*axes[1].xyw;
        let c=basis*axes[2].xyw;
        let bc=cross(b,c);
        let det=dot(a,bc);
        let dir=mat3x3f(bc,cross(c,a),cross(a,b))*local;
        if(abs(det)>1e-12 && dot(dir,dir)>1e-18){
            smoothNormal=normalize(dir)*sign(det);
        }
    }
    return Raster(clip,p.uv,unpack4x8unorm(p.color)*(255.0/128.0),p.image,worldPoint(clip,p.image),smoothNormal);
}
fn fetch(image:u32, dims:vec2u, p:vec2i) -> vec4f {
    let base=image&0x00ffffffu;
    var at=vec2u(clamp(p,vec2i(0),vec2i(dims)-vec2i(1)));
    if((image&0x01000000u)!=0u){
        let split=dims.y>>1u;
        at.y=select((at.y>>1u)+(at.y&1u)*split,dims.y-1u,at.y==2u*split);
    }
    return unpack4x8unorm(pixels[base+1u+at.y*dims.x+at.x]);
}
// The native pass stores immutable per-frame lighting data before the atlas.
// Offsets in words match Frame::packLighting. Vertices use reverse depth.
fn scalar(i:u32)->f32 { return bitcast<f32>(pixels[i]); }
fn triple(i:u32)->vec3f { return vec3f(scalar(i),scalar(i+1u),scalar(i+2u)); }
fn worldPoint(c:vec4f,image:u32)->vec3f {
    if((image&0x10000000u)==0u){return vec3f(0);}
    let v=c.xyz/max(0.0000001,c.w);
    let depth=scalar(3u)/max(0.001,v.z*65535.0-scalar(4u));
    return triple(5u)+(triple(8u)*v.x-triple(11u)*v.y+triple(14u))*depth;
}
fn lightSpace(p:vec3f)->vec3f {
    let d=p-triple(23u);
    let center=f32(pixels[1])/2;
    return vec3f(dot(d,triple(26u))+center,dot(d,triple(29u))+center,dot(d,triple(32u)));
}
fn mapIndex(q:vec3f)->u32 {
    return 176u+2u*(u32(q.y)*pixels[1]+u32(q.x));
}
fn visibility(q:vec3f)->f32 {
    let side=pixels[1];
    if(any(q.xy<vec2f(1)) || any(q.xy>=vec2f(f32(side)-1))){return 1;}
    let i=mapIndex(q);
    if(side==192u){return select(1.0,0.0,scalar(i)>q.z+3);}
    let f=fract(q.xy);
    let x=vec3f(1-f.x,1,f.x);
    let y=vec3f(1-f.y,1,f.y);
    var blocked=0.0;
    for(var a=0u;a<3u;a++){
        for(var b=0u;b<3u;b++){
            let z=scalar(i+2u*(a+b*side)-2u*(side+1u));
            blocked+=select(0.0,x[a]*y[b],z>q.z+2);
        }
    }
    return 1-blocked*0.25;
}
fn environment(p:vec3f,ray:vec3f)->vec3f {
    let side=f32(pixels[1]);
    let start=lightSpace(p);
    let steps=select(24u,8u,side<300);
    let step=(lightSpace(p+ray*48)-start)/f32(steps);
    for(var i=0u;i<steps;i++){
        let q=start+step*(f32(i)+0.5);
        if(any(q.xy<vec2f(0)) || any(q.xy>=vec2f(side))){break;}
        let k=mapIndex(q);
        if(abs(scalar(k)-q.z)<max(0.8,abs(step.z)*0.5)){
            return unpack4x8unorm(pixels[k+1u]).rgb*255;
        }
    }
    return mix(vec3f(62,65,74),vec3f(153,167,200),clamp(ray.z,0.0,1.0));
}
fn slopePair(start:u32,dims:vec2u,coord:vec2i)->vec2f {
    let p=vec2u(clamp(coord,vec2i(0),vec2i(dims)-1));
    let i=p.y*dims.x+p.x;
    let packed=pixels[start+i/2u]>>((i&1u)*16u);
    return unpack4x8snorm(packed).xy;
}
// Linear-light GGX with correlated Smith masking and Schlick Fresnel.
// The input material's channels are roughness, dielectric specular,
// metallic and normal strength. Diffuse receives only unreflected energy.
fn fresnelSchlick(f0:vec3f,cosine:f32)->vec3f {
    let t=1-clamp(cosine,0.0,1.0);
    return f0+(1-f0)*(t*t*t*t*t);
}
fn directBRDF(n:vec3f,v:vec3f,l:vec3f,base:vec3f,f0:vec3f,m:vec4f)->vec3f {
    let nl=clamp(dot(n,l),0.0,1.0);
    if(nl<=0){return vec3f(0);}
    let nv=clamp(dot(n,v),0.001,1.0);
    let h=(l+v)*inverseSqrt(max(1e-7,dot(l+v,l+v)));
    let nh=clamp(dot(n,h),0.0,1.0);
    let alpha=max(0.045,m.x*m.x);
    let a2=alpha*alpha;
    let den=1+(a2-1)*nh*nh;
    let distribution=a2/(3.141593*den*den);
    let masking=0.5/max(0.0001,nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
    let f=fresnelSchlick(f0,dot(v,h));
    return nl*((1-f)*(1-m.z)*base/3.141593+f*distribution*masking);
}
fn falloffAt(t:f32)->f32 {
    let window=max(0.0,1-t*t);
    return window*window/(1+4*t);
}
fn localVisibility(world:vec3f,k:u32)->f32 {
    if(k!=pixels[41]){return 1;}
    let d=world-triple(k);
    let z=-d.z;
    if(z<=0.5){return 1;}
    let uv=0.5+vec2f(d.x,-d.y)/(4*z);
    let edge=min(uv,1-uv);
    let fade=smoothstep(0.01,0.12,min(edge.x,edge.y))*smoothstep(0.5,2.0,z);
    if(fade<=0){return 1;}
    let dims=vec2i(textureDimensions(localDepth));
    let pos=uv*vec2f(dims);
    let at=vec2i(pos);
    // Continuous tent weights avoid stepping a whole row at texel boundaries.
    let phase=fract(pos);
    let referenceDepth=0.5/max(0.5,z-0.14-0.007*z);
    var litCount=0.0;
    for(var y=-1;y<=1;y++){
        for(var x=-1;x<=1;x++){
            let depth=textureLoad(localDepth,clamp(at+vec2i(x,y),vec2i(0),dims-1),0);
            let w=1.5-abs(vec2f(f32(x),f32(y))+0.5-phase);
            litCount+=select(0.0,w.x*w.y,referenceDepth>=depth);
        }
    }
    return mix(1.0,litCount/4,fade*0.85);
}
var<private> receiver:vec4f;
fn lit(p:Raster,albedo:vec3f,dims:vec2u)->vec4f {
    let dx=dpdx(p.world);
    let dy=dpdy(p.world);
    let du=dpdx(p.uv);
    let dv=dpdy(p.uv);
    let footprint=max(length(du*vec2f(dims)),length(dv*vec2f(dims)));
    let n=cross(dpdx(p.world),dpdy(p.world));
    if((p.image&0x10000000u)==0u || dot(n,n)<1e-14){return vec4f(albedo*p.color.rgb,p.color.a);}
    let flags=pixels[0];
    let eye=normalize(triple(5u)-p.world);
    var normal=normalize(n)*select(-1.0,1.0,dot(n,eye)>=0);
    let glossy=(p.image&0x08000000u)!=0u;
    let base=p.image&0xffffffu;
    let extra=base+1u+dims.x*dims.y;
    let mapped=(pixels[base]&0x40000000u)!=0u;
    let finishOn=(flags&134217728u)!=0u;
    if(dot(p.smoothNormal,p.smoothNormal)>1e-6){
        normal=normalize(p.smoothNormal);
    }
    let baseNormal=normal;
    var finish=select(vec4f(0.8,0.2,0,0),vec4f(0.36,0.68,0,0),glossy);
    if(mapped){finish=unpack4x8unorm(pixels[extra]);}
    let determinant=du.x*dv.y-du.y*dv.x;
    if(finish.w>0 && abs(determinant)>1e-12 && footprint<4.0){
        let uv=clamp(p.uv,vec2f(0),vec2f(1))*vec2f(dims)-0.5;
        let at=vec2i(floor(uv));
        let f=fract(uv);
        let start=extra+2u;
        var grad=slopePair(start,dims,at);
        if((flags&32768u)==0u){
            grad=mix(mix(grad,slopePair(start,dims,at+vec2i(1,0)),f.x),
                     mix(slopePair(start,dims,at+vec2i(0,1)),slopePair(start,dims,at+vec2i(1)),f.x),f.y);
        }
        // Project the texture gradients into the interpolated tangent plane.
        let tangent=dx*dv.y-dy*du.y;
        let bitangent=dy*du.x-dx*du.x;
        let t=tangent-baseNormal*dot(tangent,baseNormal);
        let b=bitangent-baseNormal*dot(bitangent,baseNormal);
        let strength=finish.w*sign(determinant)*(1.0-smoothstep(1.0,4.0,footprint));
        normal=normalize(baseNormal+(t*grad.x*inverseSqrt(max(dot(t,t),1e-20))+
                               b*grad.y*inverseSqrt(max(dot(b,b),1e-20)))*strength);
    }
    var vis=1.0;
    // Keep receiver bias continuous across a curved surface. Use the
    // unperturbed vertex normal so texture relief cannot ripple the shadow.
    if((flags&262144u)!=0u){vis=gpuVisibility(p.world,baseNormal);}
    else if((flags&4096u)!=0u && pixels[1]>0u){vis=visibility(lightSpace(p.world));}
    let sun=triple(17u);
    let dynamic=(flags&2048u)!=0u;
    let reflective=(flags&8192u)!=0u && (glossy || (finishOn && finish.z>0.2));
    let facing=clamp(dot(normal,eye),0.0,1.0);
    if(reflective){
        let weight=select(finish.y,max(finish.y,finish.z),finishOn);
        receiver=vec4f(normal*0.5+0.5,weight*(1-finish.x));
    }
    if(finishOn && mapped){
        let baseColour=albedo*albedo;
        let f0=mix(vec3f(0.08*finish.y),baseColour,finish.z);
        let f=fresnelSchlick(f0,facing);
        // Disc colours already contain painted ambient light. Retain that
        // term, reducing its diffuse share on conductive materials.
        let baked=p.color.rgb*p.color.rgb;
        var energy=baseColour*baked*(1-f0)*(1-finish.z)*mix(0.48,0.90,vis);
        let direct=triple(38u);
        let tint=select(vec3f(1),clamp(direct/128,vec3f(0.25),vec3f(1.5)),dot(direct,direct)>0);
        energy+=directBRDF(normal,eye,sun,baseColour,f0,finish)*vis*tint*select(0.45,0.92,dynamic);
        var ambient=vec3f(0.37);
        if(reflective && pixels[1]>0u){ambient=environment(p.world+normal*2,reflect(-eye,normal))/255;}
        // Keep the environment response proportional to the painted
        // illumination on rough dielectrics, especially in dark interiors.
        let ambientGain=mix(clamp(baked,vec3f(0),vec3f(1)),vec3f(1),finish.z);
        energy+=ambientGain*ambient*ambient*mix(f,f0,finish.x)*(1-0.7*finish.x);
        if(dynamic){
            for(var i=0u;i<pixels[2];i++){
                let k=48u+8u*i;
                let d=triple(k)-p.world;
                let t=dot(d,d)*scalar(k+3u);
                if(t>=1 || dot(d,d)<0.00001 || dot(normal,d)<=0){continue;}
                let power=triple(k+4u)*(falloffAt(t)*localVisibility(p.world,k)/32);
                energy+=directBRDF(normal,eye,normalize(d),baseColour,f0,finish)*power;
            }
        }
        energy+=baseColour*(f32(pixels[extra+1u])/255.0);
        // Soft shoulder for bright highlights before display-space bloom.
        let excess=max(energy-0.72,vec3f(0));
        energy=min(energy,vec3f(0.72))+excess/(1+excess/0.28);
        let shaded=sqrt(max(energy,vec3f(0)));
        let painted=albedo*p.color.rgb*mix(0.68,1.0,vis);
        return vec4f(mix(shaded,painted,0.45*finish.x*(1-finish.z)),p.color.a);
    }
    var rgb=p.color.rgb*mix(0.68,1.0,vis);
    if(!dynamic){
        rgb*=1.0+0.55*dot(normal-baseNormal,sun)*vis;
    }else{
        let lambert=max(0.0,dot(normal,sun));
        let tint=triple(35u)+triple(38u)*lambert*vis;
        rgb*=vec3f(1)+(tint-vec3f(dot(tint,vec3f(1.0/3.0))))/1024;
        rgb*=0.86+0.26*lambert;
        if(glossy && lambert>0){
            rgb+=vec3f(1,0.96,0.9)*pow(max(0.0,dot(normal,normalize(sun+eye))),24)*vis*0.195;
        }
        for(var i=0u;i<pixels[2];i++){
            let k=48u+8u*i;
            let d=triple(k)-p.world;
            let t=dot(d,d)*scalar(k+3u);
            if(t>=1 || dot(d,d)<0.00001){continue;}
            let l=normalize(d);
            let diffuse=max(0.0,dot(normal,l));
            if(diffuse<=0){continue;}
            var spec=0.0;
            if(glossy){spec=0.7*pow(max(0.0,dot(normal,normalize(l+eye))),24);}
            rgb+=(p.color.rgb*diffuse+vec3f(spec))*triple(k+4u)*(falloffAt(t)*localVisibility(p.world,k)/128);
        }
    }
    if(glossy && (flags&8192u)!=0u && pixels[1]>0u){
        let ray=reflect(-eye,normal);
        rgb+=(environment(p.world+normal*2,ray)-vec3f(90))*((0.09+0.18*(1-dot(normal,eye)))/128);
    }
    if((flags&16384u)!=0u){
        let range=dot(p.world-triple(5u),triple(14u));
        let fog=0.2*clamp((range-240)/420,0.0,1.0)*clamp((scalar(22u)+28-p.world.z)/55,0.0,1.0);
        rgb=mix(rgb,vec3f(133,143,153)/128,fog);
    }
    return vec4f(albedo*clamp(rgb,vec3f(0),vec3f(255.0/128.0)),p.color.a);
}
fn bilinear(base:u32,dims:vec2u,uv:vec2f)->vec4f {
    let pos=clamp(uv,vec2f(0),vec2f(1))*vec2f(dims)-0.5;
    let a=vec2i(floor(pos));
    let f=fract(pos);
    return mix(mix(fetch(base,dims,a),fetch(base,dims,a+vec2i(1,0)),f.x),
               mix(fetch(base,dims,a+vec2i(0,1)),fetch(base,dims,a+vec2i(1)),f.x),f.y);
}
fn anisotropic(base:u32,dims:vec2u,uv:vec2f,dx:vec2f,dy:vec2f)->vec4f {
    // Principal axes of the projected texel footprint. Choosing the longer
    // screen derivative instead can flip sampling directions on a camera pan.
    let a=dot(dx,dx);
    let b=dot(dx,dy);
    let c=dot(dy,dy);
    let gap=length(vec2f(a-c,2*b));
    let peak=0.5*(a+c+gap);
    let axis=select(vec2f(b,peak-a),vec2f(peak-c,b),a>=c);
    let span=sqrt(peak);
    let narrow=sqrt(max(0.0,0.5*(a+c-gap)));
    let major=(dx*axis.x+dy*axis.y)/max(length(axis),1e-7);
    let minor=max(1.0,max(narrow,span*0.25));
    // Fade in a small prefilter as texels shrink. At isotropy the axis
    // becomes arbitrary so continuously collapse the directional taps.
    let lod=log2(minor)+0.38*smoothstep(1.0,2.0,span);
    let extent=major*smoothstep(1.0,1.75,span/minor);
    var offset=base;
    var skip=0u;
    if((pixels[base]&0x40000000u)!=0u){
        let count=dims.x*dims.y;
        skip=2u+select(0u,(count+1u)/2u,(pixels[base+1u+count]>>24u)!=0u);
    }
    var size=dims;
    for(var i=0u;i<u32(min(lod,12.0)) && all(size>=vec2u(2));i++){
        offset+=size.x*size.y+skip;skip=0u;
        size/=2u;
    }
    let taps=select(4u,1u,span<=minor);
    var sum=vec4f(0);
    for(var i=0u;i<taps;i++){
        let sampleUV=uv+extent/vec2f(dims)*((f32(i)+0.5)/f32(taps)-0.5);
        var c=bilinear(offset,size,sampleUV);
        if(fract(lod)>0.0 && all(size>=vec2u(2))){
            c=mix(c,bilinear(offset+size.x*size.y+skip,size/2u,sampleUV),fract(lod));
        }
        sum+=c;
    }
    return sum/f32(taps);
}
// Keep the depth-writing pass, light-space mask and fractional
// edge pass complementary at the same texture alpha.
const cutoutThreshold=0.49;
fn usesReference(image:u32)->bool {return (image&0x44000000u)==0x44000000u;}
fn rejected(p:Raster,a:f32)->bool {
    let image=p.image;
    if(usesReference(image)){return a>=p.color.a*(128.0/255.0);}
    return ((image&0x04000000u)!=0u && a>=127.0/255.0) ||
           ((image&0x80000000u)!=0u && a<select(cutoutThreshold,0.25,(image&0x40000000u)!=0u));
}
// Directional atlas: square near tile on the left, smaller tiles
// stacked down the right. Snap in absolute light space, since the
// environment map's moving origin is not a stable quantization grid.
fn cascadeSide(level:u32)->f32 {
    return f32(pixels[43]>>level);
}
fn cascadeSpan(level:u32)->f32 {
    return f32(384u<<level);
}
fn shadowCoord(world:vec3f,level:u32)->vec3f {
    let center=triple(44u);
    let relative=world-center;
    let scale=cascadeSide(level)/cascadeSpan(level);
    let x=normalize(triple(26u));
    let y=normalize(triple(29u));
    let origin=vec2f(dot(center,x),dot(center,y));
    let xy=vec2f(dot(world,x),dot(world,y))-round(origin*scale)/scale;
    return vec3f(xy,dot(relative,triple(32u)));
}
fn projectCaster(p:Raster,level:u32)->Raster {
    var out=p;
    let q=shadowCoord(p.world,level);
    out.pos=vec4f(q.xy*vec2f(2,-2)/cascadeSpan(level),0.5+q.z/4096,1);
    if((p.image&0x10000000u)==0u || p.pos.w<=0){out.pos=vec4f(2,2,2,1);}
    return out;
}
// Indexed instance records occupy the low 24 bits. The draw supplies
// the projection in the high byte, without duplicating skin or pose data.
@vertex fn castStatic(@builtin(vertex_index) i:u32,@builtin(instance_index) id:u32)->Raster {
    return projectCaster(staticVertex(i),id>>24u);
}
@vertex fn castSkin(@builtin(vertex_index) i:u32,@builtin(instance_index) id:u32)->Raster {
    return projectCaster(skinnedVertex(i,id&0xffffffu),id>>24u);
}
// One bounded reverse-Z perspective map below the selected local light.
fn projectLocal(p:Raster)->Raster {
    var out=p;
    let d=p.world-triple(pixels[41]);
    out.pos=vec4f(d.xy*0.5,0.5,-d.z);
    if((p.image&0x10000000u)==0u || p.pos.w<=0){out.pos=vec4f(2,2,2,1);}
    return out;
}
@vertex fn localStatic(@builtin(vertex_index) i:u32)->Raster {
    return projectLocal(staticVertex(i));
}
@vertex fn localSkin(@builtin(vertex_index) i:u32,@builtin(instance_index) id:u32)->Raster {
    return projectLocal(skinnedVertex(i,id));
}
@fragment fn shadowMask(p:Raster) {
    if((p.image&0x84000000u)!=0u){
        let base=p.image&0xffffffu;
        let word=pixels[base];
        let dims=vec2u(word&65535u,(word>>16u)&16383u);
        let alpha=bilinear(p.image,dims,p.uv).a*select(p.color.a,1.0,usesReference(p.image));
        if(rejected(p,alpha)){discard;}
    }
}
@group(0) @binding(4) var sunDepth:texture_depth_2d;
@group(0) @binding(8) var localDepth:texture_depth_2d;
fn cascadeVisibility(q:vec3f,n:vec3f,level:u32,uv:vec2f)->f32 {
    let size=cascadeSide(level);
    let span=cascadeSpan(level)/size;
    let high=level==0u && size>512;
    // Compare against the receiver plane at each sample. A single
    // depth for all neighbours self-shadows steep walls in a lattice.
    let nz=dot(n,triple(32u));
    let slope=1-abs(nz);
    let bias=min(4.0,(0.48+1.2*slope)*max(1.0,span/0.375));
    let plane=-vec2f(dot(n,normalize(triple(26u))),dot(n,normalize(triple(29u))))*sign(nz)/max(abs(nz),0.1);
    let z=0.5+(q.z+bias)/4096;
    let origin=vec2i(i32(pixels[43]),select(0,i32(pixels[43]/2u),level==2u));
    let center=vec2i(uv)+select(vec2i(0),origin,level>0u);
    // A short blocker search keeps nearby contacts crisp and widens
    // the filtered penumbra with separation in light space.
    var radius=1.0;
    if(high){
        var gap=0.0;
        for(var k=0;k<4;k++){
            let delta=array<vec2i,4>(vec2i(-1,0),vec2i(1,0),vec2i(0,-1),vec2i(0,1))[k];
            gap+=max(0.0,textureLoad(sunDepth,center+delta,0)-z);
        }
        radius+=smoothstep(0.0,12.0,gap*1024);
    }
    var result=0.0;
    var weights=0.0;
    for(var y=-1;y<=1;y++){
        for(var x=-1;x<=1;x++){
            let offset=vec2i(round(vec2f(f32(x),f32(y))*radius));
            let delta=abs(vec2f(offset)+0.5-fract(uv))/radius;
            let weight=(1.5-delta.x)*(1.5-delta.y);
            let sampleZ=textureLoad(sunDepth,center+offset,0);
            let displacement=vec2f(offset)+0.5-fract(uv);
            let correction=clamp(dot(plane,displacement)*span,0.0,select(12.0,3.0,high));
            result+=select(0.0,weight,z+correction/4096>=sampleZ);
            weights+=weight;
        }
    }
    return result/weights;
}
fn gpuVisibility(world:vec3f,n:vec3f)->f32 {
    var visibilityLeft=1.0;
    var result=0.0;
    for(var level=0u;level<min(3u,pixels[42]);level++){
        let size=cascadeSide(level);
        let q=shadowCoord(world,level);
        let uv=(q.xy/cascadeSpan(level)+0.5)*size;
        let border=min(uv,vec2f(size)-uv);
        // Keep all filter taps inside their tile. Only sample a second
        // cascade in the overlap. The final tile fades to unshadowed.
        let edge=min(border.x,border.y);
        if(edge<=3.0){continue;}
        let weight=visibilityLeft*smoothstep(3.0,size*0.125,edge);
        result+=weight*cascadeVisibility(q,n,level,uv);
        visibilityLeft-=weight;
        if(visibilityLeft<=0.0){break;}
    }
    return result+visibilityLeft;
}
// Reconstruct a smooth implicit outline from an atlas without needing a
// character code. Both the ink and the outer silhouette have contours.
// The local signed distance is (coverage - threshold) / screen gradient.
// Clamp the transition for very thin strokes and retain authored fades.
fn curve(t:f32)->vec4f {
    let t2=t*t;
    let t3=t2*t;
    return 0.5*vec4f(-t+2*t2-t3,2-5*t2+3*t3,t+4*t2-3*t3,t3-t2);
}
fn atlasCurve(image:u32,dims:vec2u,pos:vec2i,f:vec2f)->vec4f {
    let wx=curve(f.x);
    let wy=curve(f.y);
    var sum=vec4f(0);
    for(var j=0;j<4;j++){
        for(var i=0;i<4;i++){
            let s=fetch(image,dims,pos+vec2i(i-1,j-1));
            sum+=vec4f(s.rgb*s.a,s.a)*wx[i]*wy[j];
        }
    }
    return clamp(vec4f(sum.rgb/max(sum.a,0.001),sum.a),vec4f(0),vec4f(1));
}
fn filtered(p:Raster) -> vec4f {
    let base=p.image&0x00ffffffu;
    let header=pixels[base];
    let dims=vec2u(header&65535u,(header>>16u)&16383u);
    let xy=clamp(p.uv,vec2f(0),vec2f(1))*vec2f(dims)-vec2f(0.5);
    let a=vec2i(floor(xy));
    var f=fract(xy);
    // Sharpen only magnified type. Preserve normal bilinear filtering at
    // one-to-one resolution and when shrinking the interface.
    let pixelSize=fwidth(xy);
    let footprint=max(pixelSize,vec2f(0.5));
    let ui=(p.image&0x10000000u)==0u;
    let enhanced=(p.image&0x22000000u)==0x22000000u;
    if(ui && (p.image&0x08000000u)!=0u){
        f=clamp((f-0.5)/clamp(pixelSize,vec2f(0.18),vec2f(1))+0.5,vec2f(0),vec2f(1));
    }else if(enhanced || ((p.image&0x24000000u)==0x20000000u)){
        f=clamp((f-0.5)/min(footprint,vec2f(1))+0.5,vec2f(0),vec2f(1));
    }
    let dx=dpdx(p.uv)*vec2f(dims);
    let dy=dpdy(p.uv)*vec2f(dims);
    var texel=vec4f(0);
    let minified=(header&0x80000000u)!=0u && max(length(dx),length(dy))>1.0;
    if(minified){
        texel=anisotropic(base,dims,p.uv,dx,dy);
    }else{
        let ab=mix(fetch(p.image,dims,a),fetch(p.image,dims,a+vec2i(1,0)),f.x);
        let cd=mix(fetch(p.image,dims,a+vec2i(0,1)),fetch(p.image,dims,a+vec2i(1,1)),f.x);
        texel=mix(ab,cd,f.y);
    }
    let outline=ui && (p.image&0x2e000000u)==0x2e000000u;
    let hd=ui && (p.image&0x2c000000u)==0x0c000000u;
    let magnification=1.0-max(pixelSize.x,pixelSize.y);
    if((outline || hd) && magnification>0.0){
        let s=atlasCurve(p.image,dims,a,fract(xy));
        texel=mix(texel,s,smoothstep(0.0,0.55,magnification));
    }
    // Evaluate derivatives outside non-uniform control flow.
    let span=clamp(fwidth(texel),vec4f(0.18),vec4f(1));
    if(outline && magnification>0.0){
        // Colour button artwork shares the type atlas. Do not quantize
        // its RGB channels independently or alter the icon's hue.
        let chroma=max(texel.r,max(texel.g,texel.b))-min(texel.r,min(texel.g,texel.b));
        let neutral=1.0-smoothstep(0.02,0.12,chroma);
        let weight=smoothstep(0.0,0.65,magnification);
        // Pull the outer silhouette in farther than the ink so the dark
        // rim also narrows. Keep the original falloff on coloured icons.
        let inset=neutral*weight;
        let threshold=vec4f(0.5)+inset*vec4f(0.19,0.19,0.19,0.34);
        let distance=(texel-threshold)/span;
        let coverage=smoothstep(vec4f(-0.65),vec4f(0.65),distance);
        texel=mix(texel,coverage,weight*vec4f(vec3f(neutral*0.82),0.68+0.16*inset));
    }
    let lighting=lit(p,texel.rgb,dims);
    var result=vec4f(lighting.rgb,texel.a*lighting.a);
    if(!minified && usesReference(p.image)){result.a=texel.a;}
    if (!outline && (p.image&0x22000000u)==0x22000000u) {
        return vec4f(result.rgb,min(1.0,result.a*1.45));
    }
    return result;
}
// The opaque target has no coverage alpha after the material test.
// Reserve its alpha for the depth-relief weight until atmosphere restores
// opacity. Blended layers use source alpha and retain their own coverage.
fn reliefWeight(p:Raster)->f32 {
    if((p.image&0x10000000u)!=0u && (pixels[0]&2u)!=0u && dot(p.smoothNormal,p.smoothNormal)>1e-6){
        return 0.0;
    }
    return 1.0;
}
@fragment fn fs(p:Raster) -> @location(0) vec4f {
    let color=filtered(p);
    if(rejected(p,color.a)){discard;}
    return vec4f(color.rgb,reliefWeight(p));
}
@fragment fn sprite(p:Raster) -> @location(0) vec4f {
    let color=clamp(filtered(p),vec4f(0),vec4f(1));
    if((p.image&0x42000000u)==0x42000000u){return vec4f(color.rgb,clamp(p.color.a,0.0,1.0));}
    if ((p.image&0x80000000u)!=0u) {
        if (color.a>=cutoutThreshold || color.a<=0.001) { discard; }
        return vec4f(color.rgb,color.a*(255.0/128.0));
    }
    return color;
}
// Opaque colour and depth are immutable inputs to the later passes.
// Pack the lit, normal-mapped world normal and specular weight together.
struct Receiver {
    @location(0) colour:vec4f,
    @location(1) surface:vec4f
}
@fragment fn capture(p:Raster)->Receiver {
    let c=filtered(p);
    if(rejected(p,c.a)){discard;}
    return Receiver(vec4f(c.rgb,reliefWeight(p)),receiver);
}
@fragment fn backdrop(p:Raster)->Receiver {
    return Receiver(clamp(filtered(p),vec4f(0),vec4f(1)),vec4f(0));
}
@group(0) @binding(5) var opaqueImage:texture_2d<f32>;
@group(0) @binding(6) var sceneZ:texture_depth_2d;
@group(0) @binding(7) var normals:texture_2d<f32>;
fn distanceAt(z:f32)->f32 {
    return scalar(3u)/max(0.001,z*65535.0-scalar(4u));
}
// Only additive scene sprites use this pass. Opaque depth is read-only.
@fragment fn softGlow(p:Raster)->@location(0) vec4f {
    var c=clamp(filtered(p),vec4f(0),vec4f(1));
    if((p.image&0x80000000u)!=0u){
        if(c.a>=cutoutThreshold || c.a<=0.001){discard;}
        return vec4f(c.rgb,c.a*(255.0/128.0));
    }
    let z=textureLoad(sceneZ,vec2i(p.pos.xy),0);
    if(z>0 && p.pos.z>0){
        let d=distanceAt(p.pos.z);
        let gap=distanceAt(z)-d;
        c.a*=smoothstep(0.0,clamp(0.008*d,0.2,2.0),gap);
    }
    return c;
}
fn cameraRay(uv:vec2f)->vec3f {
    return triple(14u)+triple(8u)*(2*uv.x-1)+triple(11u)*(2*uv.y-1);
}
// March in camera space, projecting each sample with the same basis as
// worldPoint. Accept only a front-to-back crossing close to a real surface.
fn traceSurface(origin:vec3f,dir:vec3f,rough:f32)->vec4f {
    let dims=vec2f(textureDimensions(opaqueImage));
    let r=triple(8u);
    let d=triple(11u);
    let f=triple(14u);
    let basis=mat3x3f(r/max(dot(r,r),1e-7),d/max(dot(d,d),1e-7),f);
    let start=origin*basis;
    let ray=dir*basis;
    let cheap=(pixels[0]&32768u)!=0u;
    let count=select(20,9,cheap);
    var previous=0.0;
    var clear=false;
    for(var i=1;i<=count;i++){
        let u=f32(i)/f32(count);
        let t=start.z*(0.006+0.58*u*u);
        let q=start+ray*t;
        if(q.z<=0.001){break;}
        let uv=q.xy*(0.5/q.z)+0.5;
        let edge=min(uv,1-uv);
        if(min(edge.x,edge.y)<0.002){break;}
        let at=vec2i(uv*dims);
        let z=textureLoad(sceneZ,at,0);
        let gap=q.z-distanceAt(z);
        if(z<=0 || gap<0){
            clear=true;
            previous=t;
            continue;
        }
        if(!clear){continue;}
        var hit=at;
        var error=gap;
        var end=t;
        for(var j=0;j<3;j++){
            let mid=(previous+end)*0.5;
            let v=start+ray*mid;
            let pixel=vec2i((v.xy*(0.5/v.z)+0.5)*dims);
            let depth=textureLoad(sceneZ,pixel,0);
            let diff=v.z-distanceAt(depth);
            if(depth>0 && diff>=0){end=mid;hit=pixel;error=diff;}
            else{previous=mid;}
        }
        let confidence=(1-smoothstep(0.003,0.023,error/start.z))*
            smoothstep(0.005,0.08,min(edge.x,edge.y))*(1-smoothstep(0.65,1.0,u));
        if(confidence<=0){break;}
        var colour=textureLoad(opaqueImage,hit,0).rgb;
        var weight=1.0;
        if(!cheap){
            let radius=i32(max(1.0,rough*dims.y*0.005));
            let center=textureLoad(sceneZ,hit,0);
            for(var k=0;k<4;k++){
                let offset=array<vec2i,4>(vec2i(1,0),vec2i(-1,0),vec2i(0,1),vec2i(0,-1))[k];
                let tap=clamp(hit+offset*radius,vec2i(0),vec2i(dims)-1);
                if(abs(textureLoad(sceneZ,tap,0)-center)<center*0.02){
                    colour+=textureLoad(opaqueImage,tap,0).rgb;
                    weight+=1;
                }
            }
        }
        return vec4f(colour/weight,confidence);
    }
    return vec4f(0);
}
@fragment fn resolveSurface(@builtin(position) pos:vec4f)->@location(0) vec4f {
    let at=vec2i(pos.xy);
    let base=textureLoad(opaqueImage,at,0);
    let material=textureLoad(normals,at,0);
    if(material.w==0){return base;}
    let view=cameraRay(pos.xy/vec2f(textureDimensions(opaqueImage)));
    let n=normalize(material.xyz*2-1);
    let v=normalize(view);
    let hit=traceSurface(view*distanceAt(textureLoad(sceneZ,at,0)),reflect(v,n),1-material.w);
    let grazing=1-clamp(-dot(n,v),0.0,1.0);
    // The existing environment lookup in lit is the offscreen fallback.
    return vec4f(mix(base.rgb,hit.rgb,hit.a*material.w*(0.20+0.32*grazing*grazing)),base.a);
}
@fragment fn wetSprite(p:Raster)->@location(0) vec4f {
    var c=clamp(filtered(p),vec4f(0),vec4f(1));
    if((p.image&0x42000000u)==0x42000000u){c.a=clamp(p.color.a,0.0,1.0);}
    let depth=distanceAt(p.pos.z);
    let dims=vec2f(textureDimensions(opaqueImage));
    let uv=p.pos.xy/dims;
    let position=cameraRay(uv)*depth;
    let normal=cross(dpdx(position),dpdy(position));
    if((p.image&0x46000000u)==0x46000000u){return c;}
    if((p.image&0x80000000u)!=0u){
        if(c.a>=cutoutThreshold || c.a<=0.001){discard;}
        return vec4f(c.rgb,c.a*(255.0/128.0));
    }
    if((p.image&0x02000000u)==0u || c.a<=0 || p.pos.z<=0 || dot(normal,normal)<1e-18){return c;}
    let at=vec2i(p.pos.xy);
    let z=textureLoad(sceneZ,at,0);
    let thickness=select(48.0,clamp(distanceAt(z)-depth,0.0,48.0),z>0);
    let v=normalize(position);
    let flat=normalize(normal)*select(-1.0,1.0,dot(v,normal)<0);
    // The adapter has already animated the UVs from the signed height grid.
    let header=pixels[p.image&0xffffffu];
    let ripple=clamp((p.uv-0.5)*vec2f(f32(header&65535u),f32((header>>16u)&16383u)),vec2f(-1),vec2f(1));
    let n=normalize(flat+0.22*(normalize(triple(8u))*ripple.x+normalize(triple(11u))*ripple.y));
    let cosine=clamp(-dot(n,v),0.0,1.0);
    let physical=(pixels[0]&134217728u)!=0u;
    let fresnel=select(0.06+0.46*pow(1-cosine,4.0),fresnelSchlick(vec3f(0.02),cosine).x,physical);
    let warp=vec2f(dot(n,normalize(triple(8u))),dot(n,normalize(triple(11u))));
    let offset=(warp*0.006+ripple*0.012)*dims.y*smoothstep(0.0,6.0,thickness);
    var tap=clamp(vec2i(p.pos.xy+offset),vec2i(0),vec2i(dims)-1);
    let behind=textureLoad(sceneZ,tap,0);
    if(behind>=p.pos.z || behind<=0){tap=at;}
    let transmitted=textureLoad(opaqueImage,tap,0).rgb;
    let absorption=exp(-thickness*vec3f(0.032,0.023,0.019));
    var rgb=mix(c.rgb,transmitted,absorption*0.66);
    let ray=reflect(v,n);
    var sky=c.rgb;
    if(pixels[1]>0u){sky=environment(position+triple(5u)+n*2,ray)/255;}
    if((pixels[0]&8192u)!=0u){
        let hit=traceSurface(position,ray,0.18);
        sky=mix(sky,hit.rgb,hit.a);
    }
    rgb=mix(rgb,sky,fresnel);
    if(physical){
        let world=position+triple(5u);
        let surface=vec4f(0.22,0.25,0,0);
        var visibility=1.0;
        if((pixels[0]&262144u)!=0u){visibility=gpuVisibility(world,flat);}
        var spec=directBRDF(n,-v,triple(17u),vec3f(0),vec3f(0.02),surface)*visibility;
        if((pixels[0]&2048u)!=0u){
            for(var i=0u;i<pixels[2];i++){
                let k=48u+8u*i;
                let d=triple(k)-world;
                let t=dot(d,d)*scalar(k+3u);
                if(t>=1 || dot(d,d)<1e-5){continue;}
                spec+=directBRDF(n,-v,normalize(d),vec3f(0),vec3f(0.02),surface)*
                    triple(k+4u)*(falloffAt(t)*localVisibility(world,k)/64);
            }
        }
        rgb+=0.55*spec/(1+spec);
    }else{
        rgb+=vec3f(0.22)*pow(clamp(dot(ray,triple(17u)),0.0,1.0),48.0);
    }
    let shore=smoothstep(0.0,2.0,thickness);
    if((pixels[0]&32768u)==0u){
        // Keep flat shallows clear. Only disturbed edges catch light.
        let foam=shore*(1-smoothstep(1.5,5.0,thickness))*smoothstep(0.05,0.65,length(ripple))*0.14;
        rgb=mix(rgb,0.32+0.68*sqrt(max(c.rgb,vec3f(0))),foam);
    }
    return vec4f(rgb,shore*min(1.0,c.a*(1.0+0.45*(1-absorption.r))));
}
 )WGSL";
inline constexpr auto standardOutput=R"WGSL(
struct Output {
    width:u32, height:u32, start:u32, overlay:u32, samples:vec4u,
    extension: array<vec4u,4>, gain:f32, tone:u32
}
fn hud(pos:vec2u, base:vec4f)->vec4f {return base;}
)WGSL";
inline constexpr auto resolve=R"WGSL(
@group(0) @binding(0) var colorTarget: texture_2d<f32>;
@group(0) @binding(1) var<storage,read_write> screen: array<u32>;
@group(0) @binding(2) var<uniform> outputInfo: Output;
// Filter the resolved world before drawing the foreground. Reverse depth
// increases toward the camera. Use paired taps to reject planar slopes.
@group(0) @binding(1) var worldDepth: texture_depth_2d;
@vertex fn fullscreen(@builtin(vertex_index) i:u32) -> @builtin(position) vec4f {
    let uv=vec2f(f32((i<<1u)&2u),f32(i&2u));
    return vec4f(uv*2.0-1.0,0,1);
}
fn bounded(p:vec2i) -> vec2i {
    return clamp(p,vec2i(0),vec2i(textureDimensions(colorTarget))-1);
}
// Smooth highlight extraction in the scene's display-referred colour space.
// Include saturated emissive sources without lighting every bright midtone.
fn bright(rgb:vec3f) -> vec3f {
    let energy=mix(dot(rgb,vec3f(0.2126,0.7152,0.0722)),max(rgb.x,max(rgb.y,rgb.z)),0.65);
    return rgb*smoothstep(0.56,0.96,energy);
}
fn gradeScene(rgb:vec3f)->vec3f {
    let levels=outputInfo.tone;
    let y=dot(rgb,vec3f(0.2126,0.7152,0.0722));
    let boosted=clamp(rgb+(rgb-vec3f(y))*(0.10*f32(levels&7u)),vec3f(0),vec3f(1));
    // S-curve with fixed black, midpoint and white. Midpoint slope increases 10% per step.
    return boosted+boosted*(1.0-boosted)*(boosted-0.5)*(0.4*f32((levels>>3u)&7u));
}
// Estimate the view-space face slope from reverse depth. Use the
// shallower one-sided difference at silhouettes to avoid lighting across
// object boundaries. Scale to viewport fractions at every internal size.
fn slope(p:vec2i,d:vec2i,z:f32)->f32 {
    let a=z-textureLoad(worldDepth,bounded(p-d),0);
    let b=textureLoad(worldDepth,bounded(p+d),0)-z;
    return select(a,b,abs(b)<abs(a));
}
// The same packed lighting header as the surface pass, bound separately
// because the post pass uses binding 1 for scene depth.
@group(0) @binding(3) var<storage,read> medium:array<u32>;
fn mediumVec(i:u32)->vec3f {
    return bitcast<vec3f>(vec3u(medium[i],medium[i+1u],medium[i+2u]));
}
fn scatter(uv:vec2f,depth:f32,cheap:bool)->vec3f {
    let count=min(medium[2],select(8u,2u,cheap));
    if(count==0u){return vec3f(0);}
    let ray=mediumVec(14u)+mediumVec(8u)*(2*uv.x-1)+mediumVec(11u)*(2*uv.y-1);
    let len=length(ray);
    if(!(len>0.0001)){return vec3f(0);}
    let dir=ray/len;
    let eye=mediumVec(5u);
    var light=vec3f(0);
    for(var i=0u;i<count;i++){
        let k=48u+8u*i;
        // Integrate a radial quadratic density analytically in radius units.
        // Clip both ends to the visible ray, including when inside a volume.
        let inv=bitcast<f32>(medium[k+3u]);
        if(!(inv>0)){continue;}
        let radiusInv=1.65*sqrt(inv);
        let offset=(mediumVec(k)-eye)*radiusInv;
        let centre=dot(offset,dir);
        let lateral=offset-dir*centre;
        let h2=1-dot(lateral,lateral);
        if(h2<=0){continue;}
        let h=sqrt(h2);
        let a=max(-h,-centre);
        let b=min(h,depth*len*radiusInv-centre);
        if(b<=a){continue;}
        let integral=(b-a)*(h2-(a*a+a*b+b*b)/3);
        light+=clamp(mediumVec(k+4u)/128,vec3f(0),vec3f(1))*integral;
    }
    return 0.24*light/(1.0+light);
}
// Only treat stair steps and thin silhouettes. A single depth break is
// a straight edge and smooth slopes have little relative depth contrast.
// Never change coverage, depth or the subsequent foreground composite.
fn softenSteps(p:vec2i,z:f32,base:vec3f)->vec3f {
    let dirs=array<vec2i,4>(vec2i(1,0),vec2i(-1,0),vec2i(0,1),vec2i(0,-1));
    var weight=vec4f(0);
    for(var i=0u;i<4u;i++){
        let other=textureLoad(worldDepth,bounded(p+dirs[i]),0);
        weight[i]=smoothstep(0.012,0.06,abs(z-other)/max(max(z,other),0.000001));
    }
    let total=dot(weight,vec4f(1));
    if(total<=1){return base;}
    var sum=vec3f(0);
    for(var i=0u;i<4u;i++){
        sum+=weight[i]*textureLoad(colorTarget,bounded(p+dirs[i]),0).rgb;
    }
    let delta=sum/total-base;
    let contrast=max(abs(delta.r),max(abs(delta.g),abs(delta.b)));
    let amount=0.28*smoothstep(1.0,2.0,total)*smoothstep(0.035,0.15,contrast);
    return base+delta*amount;
}
@fragment fn atmosphere(@builtin(position) pos:vec4f) -> @location(0) vec4f {
    let p=vec2i(pos.xy);
    let bits=outputInfo.samples.x;
    let z=textureLoad(worldDepth,p,0);
    let scene=textureLoad(colorTarget,p,0);
    var rgb=scene.rgb;
    if((bits&16u)!=0u){rgb=softenSteps(p,z,rgb);}
    if(z>0 && (bits&2u)!=0u && scene.a>0){
        let dims=vec2f(textureDimensions(colorTarget));
        let gradient=vec2f(slope(p,vec2i(1,0),z),slope(p,vec2i(0,1),z))*dims;
        let face=vec3f(gradient.x*0.75,gradient.y,z-dot(pos.xy/dims-0.5,gradient));
        let diffuse=dot(normalize(face),vec3f(0.46,0.64,0.61));
        rgb*=mix(1.0,clamp(128.0+20.0*(diffuse-0.52),106.0,140.0)/128.0,scene.a);
    }
    // Opposing samples cancel projected slopes. Rotate successive rings to
    // avoid axial streaks and keep the pattern fixed between refreshes.
    let rays=array<vec2f,12>(
        vec2f(1,0),vec2f(0,1),vec2f(0.71,0.71),vec2f(-0.71,0.71),
        vec2f(0.92,0.38),vec2f(-0.38,0.92),vec2f(0.38,0.92),vec2f(-0.92,0.38),
        vec2f(0.98,0.20),vec2f(-0.20,0.98),vec2f(0.56,0.83),vec2f(-0.83,0.56));
    let cheap=(bits&32768u)!=0u;
    let aoOn=z>0 && (bits&64u)!=0u;
    let bloomOn=(bits&128u)!=0u;
    if(aoOn || bloomOn){
        let scale=max(0.75,f32(outputInfo.height)/448.0);
        var glow=vec3f(0);
        var darkness=0.0;
        let stepCount=select(4u,2u,cheap);
        for(var i=0u;i<3u*stepCount;i++){
            let ring=i/stepCount;
            let axis=rays[ring*4u+i%stepCount];
            let weight=vec3f(0.46,0.34,0.20)[ring]/f32(stepCount);
            if(aoOn){
                let d=vec2i(round(axis*scale*vec3f(1.6,4.0,9.0)[ring]));
                let a=textureLoad(worldDepth,bounded(p+d),0);
                let b=textureLoad(worldDepth,bounded(p-d),0);
                let dz=(vec2f(a,b)-vec2f(z))/max(z,0.00001);
                let fade=1.0-smoothstep(0.055,0.18,max(abs(dz.x),abs(dz.y)));
                darkness+=weight*fade*smoothstep(0.0015,0.032,dz.x+dz.y);
            }
            if(bloomOn){
                let d=vec2i(round(axis*scale*vec3f(1.6,4.8,10.5)[ring]));
                glow+=weight*0.5*(bright(textureLoad(colorTarget,bounded(p+d),0).rgb)
                                 +bright(textureLoad(colorTarget,bounded(p-d),0).rgb));
            }
        }
        rgb*=1.0-0.42*darkness;
        rgb+=0.38*glow*(vec3f(1)-rgb);
    }
    if(z>0 && (bits&8u)!=0u){rgb=gradeScene(rgb);}
    if((bits&256u)!=0u && z>0){
        let scale=bitcast<f32>(outputInfo.samples.y);
        let bias=bitcast<f32>(outputInfo.samples.z);
        let distance=scale/max(0.001,z*65535.0-bias);
        var fog=vec3f(0.50,0.55,0.62);
        if(outputInfo.samples.w!=0u){
            fog=mix(fog,unpack4x8unorm(outputInfo.samples.w).rgb,0.4);
        }
        rgb=mix(rgb,fog,0.34*smoothstep(240.0,850.0,distance));
        if((bits&2048u)!=0u){
            let s=scatter(pos.xy/vec2f(textureDimensions(colorTarget)),distance,(bits&32768u)!=0u);
            rgb+=s*(1.0-rgb);
        }
    }
    return vec4f(rgb,1);
}
@compute @workgroup_size(8,8) fn compose(@builtin(global_invocation_id) p:vec3u) {
    if(p.x>=outputInfo.width || p.y>=outputInfo.height){return;}
    let index=outputInfo.start+p.y*outputInfo.width+p.x;
    if(outputInfo.overlay==1u){
        let s=outputInfo.samples;
        let background=select(s.z,s.x,s.x==s.y || s.x==s.w || s.x==s.z);
        if(screen[index]!=background){return;}
    }
    var color=textureLoad(colorTarget,vec2i(p.xy),0);
    if(outputInfo.overlay==3u){
        // The inventory UI is premultiplied over a transparent target.
        // Preserve the original scene wherever no widget covers it.
        if(color.a==0.0){return;}
        color=vec4f(color.rgb+unpack4x8unorm(screen[index]).rgb*(1.0-color.a),1.0);
    }
    if(outputInfo.overlay==0u){color=hud(p.xy,color);}
    screen[index]=pack4x8unorm(vec4f(color.rgb*outputInfo.gain,color.a));
}
)WGSL";
// Integer copies preserve the exact vertex bit patterns. Keep this
// separate from the scene shader so other backends require no new pass.
static_assert(VertexUpdates::block==8192 && VertexUpdates::stride==18432*4);
inline constexpr auto unpackShader=R"WGSL(
@group(0) @binding(0) var<storage,read> updates: array<vec4u>;
@group(0) @binding(1) var<storage,read_write> outputVertices: array<vec4u>;
@compute @workgroup_size(128) fn unpack(@builtin(global_invocation_id) id:vec3u){
    let i=id.x;
    if(2u*i>=arrayLength(&outputVertices)){return;}
    let base=(i/8192u)*18432u;
    let code=updates[base+(i%8192u)/4u][i%4u];
    let pos=code&65535u;
    let attr=code>>16u;
    if(pos!=0u){outputVertices[2u*i]=updates[base+2048u+pos-1u];}
    if(attr!=0u){outputVertices[2u*i+1u]=updates[base+2048u+attr-1u];}
}
)WGSL";
struct Device {
    WGPUDevice g_device{};
    WGPUQueue g_queue{};
    bool stats{},cull=true;
    // Optional sampled pass timings. Never wait for the device and never
    // let a delayed callback access a destroyed renderer.
    float timestampNs{};
    struct Sample {
        WGPUQuerySet queries{};
        WGPUBuffer resolve{},read{};
        std::atomic<int> state{};
        unsigned count{};
        const char* names[12]{};
        ~Sample(){
            if(queries)wgpuQuerySetRelease(queries);
            if(resolve)wgpuBufferRelease(resolve);
            if(read)wgpuBufferRelease(read);
        }
    };
    std::shared_ptr<Sample> sample;
    unsigned profileFrame{};
    Sample* beginSample(){
        if(!timestampNs || profileFrame++%8)return nullptr;
        if(!sample){
            sample=std::make_shared<Sample>();
            WGPUQuerySetDescriptor d=WGPU_QUERY_SET_DESCRIPTOR_INIT;
            d.type=WGPUQueryType_Timestamp;d.count=24;
            sample->queries=wgpuDeviceCreateQuerySet(g_device,&d);
            sample->resolve=make_buffer(256,WGPUBufferUsage_QueryResolve|WGPUBufferUsage_CopySrc);
            sample->read=make_buffer(256,WGPUBufferUsage_MapRead|WGPUBufferUsage_CopyDst);
        }
        auto& s=*sample;
        int state=s.state.load();
        if(state==1)return nullptr;
        if(state==2){
            auto data=wgpuBufferGetConstMappedRange(s.read,0,s.count*16);
            if(data){
                std::uint64_t ticks[24];
                std::memcpy(ticks,data,s.count*16);
                for(unsigned i=0;i<s.count;i++)if(ticks[2*i+1]>=ticks[2*i])
                    std::fprintf(stderr,"[gpu-pass] %s %.4f ms\n",s.names[i],
                                 (ticks[2*i+1]-ticks[2*i])*double(timestampNs)/1e6);
            }
            wgpuBufferUnmap(s.read);
        }
        s.count=0;
        return &s;
    }
    void readSample(){
        sample->state.store(1);
        WGPUBufferMapCallbackInfo cb=WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        cb.mode=WGPUCallbackMode_AllowProcessEvents;
        cb.userdata1=new std::shared_ptr<Sample>(sample);
        cb.callback=[](WGPUMapAsyncStatus status,WGPUStringView,void* user,void*){
            auto owner=static_cast<std::shared_ptr<Sample>*>(user);
            (*owner)->state.store(status==WGPUMapAsyncStatus_Success?2:0);
            delete owner;
        };
        wgpuBufferMapAsync(sample->read,WGPUMapMode_Read,0,sample->count*16,cb);
    }
    const char* output=standardOutput;
    Device()=default;
    Device(const Device&)=delete;
    Device& operator=(const Device&)=delete;
    // Borrow device and queue. Release before shutting down the host device.
    ~Device(){
        clearDisplay();
        for(auto view:views)if(view)wgpuTextureViewRelease(view);
        if(displayPipeline)wgpuRenderPipelineRelease(displayPipeline);
        for(auto p:{capture,skinCapture,rearCapture,reflectPass,wet,skinned,pipeline,panels,transparent,additive,soft,post,casters,skinCasters,localCasters,localSkinCasters})if(p)wgpuRenderPipelineRelease(p);
        for(auto p:{compose,visibility,unpack})if(p)wgpuComputePipelineRelease(p);
        for(auto b:{geometry,updates,atlas,alternate,params,points,poses})if(b)wgpuBufferRelease(b);
        for(auto t:{color,depth,filteredColor,sunMap,surfaceMap,localMap})if(t)wgpuTextureRelease(t);

    }
    static WGPUStringView view(const char* s){return {s,std::strlen(s)};}
    WGPUBuffer make_buffer(size_t size,WGPUBufferUsage usage){
        WGPUBufferDescriptor desc=WGPU_BUFFER_DESCRIPTOR_INIT;
        desc.size=size;desc.usage=usage;
        return wgpuDeviceCreateBuffer(g_device,&desc);
    }
    // Borrow the caller's final viewport. The retained bind group owns
    // this frame's buffers until the presentation encoder has consumed it.
    WGPUTextureFormat displayFormat=WGPUTextureFormat_Undefined;
    WGPURenderPipeline displayPipeline{};
    WGPUBindGroup displayGroup{};
    unsigned displayFirst{},displayCount{};
    void clearDisplay(){
        if(displayGroup)wgpuBindGroupRelease(displayGroup);
        displayGroup=nullptr;
    }
    void display(WGPURenderPassEncoder pass)const{
        if(!displayGroup)return;
        wgpuRenderPassEncoderSetPipeline(pass,displayPipeline);
        wgpuRenderPassEncoderSetBindGroup(pass,0,displayGroup,0,nullptr);
        wgpuRenderPassEncoderDraw(pass,displayCount,1,displayFirst,0);
    }
    WGPUBuffer points{},poses{};
    std::size_t pointCapacity{},poseCapacity{};
    WGPURenderPipeline skinned{},pipeline{},panels{},transparent{},additive{},soft{},post{},casters{},skinCasters{},localCasters{},localSkinCasters{};
    WGPUComputePipeline compose{},visibility{};
    WGPUBuffer geometry{},atlas{},params{};
    unsigned lastParams[28]{};
    WGPUTexture sunMap{},localMap{};
    WGPURenderPipeline capture{},skinCapture{},rearCapture{},reflectPass{},wet{};
    WGPUTexture surfaceMap{};
    WGPUTexture color{},depth{},filteredColor{};
    // Each slot belongs to one device-owned attachment. Invalidate on
    // replacement even when the backend recycles a texture handle.
    WGPUTextureView views[6]{};
    void dropView(unsigned slot){
        if(views[slot])wgpuTextureViewRelease(views[slot]);
        views[slot]=nullptr;
    }
    WGPUTextureView attachment(unsigned slot,WGPUTexture texture){
        if(!views[slot])views[slot]=wgpuTextureCreateView(texture,nullptr);
        return views[slot];
    }
    unsigned width{},height{};
    std::size_t geometryBytes{},atlasBytes{};
    PageMirror atlasMirror;
    AtlasReuse reuse;
    WGPUBuffer alternate{};
    std::size_t alternateBytes{};
    // Zero means unversioned. The host changes the serial at publication,
    // including restore, even when frame storage or tick IDs repeat.
    std::uint64_t uploadedSerial{};
    BufferMirror<Vtx> geometryMirror;
    bool compactVertices{};
    VertexUpdates patches;
    WGPUBuffer updates{};
    std::size_t updateCapacity{};
    WGPUComputePipeline unpack{};
    void initUnpack(){
        if(unpack)return;
        WGPUShaderSourceWGSL source=WGPU_SHADER_SOURCE_WGSL_INIT;
        source.code=view(unpackShader);
        WGPUShaderModuleDescriptor md=WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
        md.nextInChain=&source.chain;
        auto module=wgpuDeviceCreateShaderModule(g_device,&md);
        WGPUComputePipelineDescriptor cs=WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        cs.compute.module=module;cs.compute.entryPoint=view("unpack");
        unpack=wgpuDeviceCreateComputePipeline(g_device,&cs);
        wgpuShaderModuleRelease(module);
    }
    void expand(WGPUCommandEncoder enc,unsigned count,WGPUComputePassDescriptor& cd){
        WGPUBindGroupEntry entries[2]={WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT};
        entries[0].buffer=updates;entries[0].size=updateCapacity;
        entries[1].binding=1;entries[1].buffer=geometry;entries[1].size=count*sizeof(Vtx);
        WGPUBindGroupDescriptor bg=WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bg.layout=wgpuComputePipelineGetBindGroupLayout(unpack,0);
        bg.entryCount=2;bg.entries=entries;
        auto group=wgpuDeviceCreateBindGroup(g_device,&bg);
        wgpuBindGroupLayoutRelease(bg.layout);
        auto pass=wgpuCommandEncoderBeginComputePass(enc,&cd);
        wgpuComputePassEncoderSetPipeline(pass,unpack);
        wgpuComputePassEncoderSetBindGroup(pass,0,group,0,nullptr);
        wgpuComputePassEncoderDispatchWorkgroups(pass,(count+127)/128,1,1);
        wgpuComputePassEncoderEnd(pass);wgpuComputePassEncoderRelease(pass);
        wgpuBindGroupRelease(group);
    }
    void uploadAtlas(const std::vector<unsigned>& words,const AtlasOffsets* offsets,auto submitGeometry){
        // Write gaps into a separate destination. Queue writes precede the
        // encoder, so writing the source in place would corrupt later copies.
        auto reuseWords=offsets?reuse.plan(*offsets,atlasMirror.prior,words):0;
        if(reuseWords){
            submitGeometry();
            std::swap(atlas,alternate);
            std::swap(atlasBytes,alternateBytes);
            reserve(atlas,atlasBytes,4*words.size(),wordLimit*4,true);
            unsigned next=0;
            auto gap=[&](unsigned end){
                if(end>next)wgpuQueueWriteBuffer(g_queue,atlas,4*next,words.data()+next,4*(end-next));
            };
            for(auto c:reuse.copies){gap(c.to);next=c.to+c.count;}
            gap(unsigned(words.size()));
            auto& prior=atlasMirror.prior;
            if(words.size()<1048576)prior=words;
            else{
                prior.resize(words.size());
                constexpr std::size_t chunk=32768;
                sharedRanges().run((words.size()+chunk-1)/chunk,[&](std::size_t i) noexcept {
                    auto at=i*chunk;
                    std::memcpy(prior.data()+at,words.data()+at,4*std::min(chunk,words.size()-at));
                },1);
            }
        }else{
            if(4*words.size()>atlasBytes)atlasMirror.prior.clear();
            reserve(atlas,atlasBytes,4*words.size(),wordLimit*4,true);
            reuseWords=atlasMirror.sync(words,[&](std::size_t first,std::size_t count){
                wgpuQueueWriteBuffer(g_queue,atlas,4*first,words.data()+first,4*count);
            },submitGeometry);
        }
        if(offsets && offsets->size()<=2048)reuse.previous=*offsets;
        else reuse.previous.clear();
        if(stats){
            static unsigned frames=0;
            static std::uint64_t requested=0,reused=0;
            requested+=4*words.size();reused+=4*reuseWords;
            if(++frames%100==0)std::fprintf(stderr,"[native-upload] frames=%u requested=%llu reused=%llu capacity=%zu\n",
                frames,(unsigned long long)requested,(unsigned long long)reused,geometryBytes+atlasBytes+alternateBytes);
        }
    }
    void reserve(WGPUBuffer& buffer,std::size_t& capacity,std::size_t bytes,std::size_t limit,bool source=false){
        if(bytes<=capacity)return;
        if(buffer)wgpuBufferRelease(buffer);
        capacity=std::min(limit,std::bit_ceil(bytes));
        buffer=make_buffer(capacity,WGPUBufferUsage_Storage|WGPUBufferUsage_CopyDst|(source?WGPUBufferUsage_CopySrc:0));
    }
    void resize(unsigned w,unsigned h){
        if(w==width && h==height)return;
        for(unsigned slot=0;slot<4;++slot)dropView(slot);
        if(surfaceMap){wgpuTextureRelease(surfaceMap);surfaceMap=nullptr;}
        if(color)wgpuTextureRelease(color);
        if(depth)wgpuTextureRelease(depth);
        if(filteredColor){wgpuTextureRelease(filteredColor);filteredColor=nullptr;}
        WGPUTextureDescriptor desc=WGPU_TEXTURE_DESCRIPTOR_INIT;
        desc.size={w,h,1};
        desc.dimension=WGPUTextureDimension_2D;
        desc.format=WGPUTextureFormat_RGBA8Unorm;
        desc.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_TextureBinding|WGPUTextureUsage_CopySrc;
        color=wgpuDeviceCreateTexture(g_device,&desc);
        desc.format=WGPUTextureFormat_Depth32Float;
        desc.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_TextureBinding;
        depth=wgpuDeviceCreateTexture(g_device,&desc);
        width=w;height=h;
    }
    void init(){
        if(pipeline)return;
        WGPUShaderSourceWGSL source=WGPU_SHADER_SOURCE_WGSL_INIT;
        const auto code=std::string(shader)+output+resolve;
        source.code=view(code.c_str());
        WGPUShaderModuleDescriptor md=WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
        md.nextInChain=&source.chain;
        auto module=wgpuDeviceCreateShaderModule(g_device,&md);
        WGPUColorTargetState target=WGPU_COLOR_TARGET_STATE_INIT;
        target.format=WGPUTextureFormat_RGBA8Unorm;
        WGPUFragmentState fs=WGPU_FRAGMENT_STATE_INIT;
        fs.module=module;fs.entryPoint=view("fs");
        fs.targetCount=1;fs.targets=&target;
        WGPUDepthStencilState ds=WGPU_DEPTH_STENCIL_STATE_INIT;
        ds.format=WGPUTextureFormat_Depth32Float;

        WGPURenderPipelineDescriptor desc=WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        desc.vertex.module=module;desc.vertex.entryPoint=view("vs");
        desc.fragment=&fs;desc.depthStencil=&ds;
        desc.primitive.topology=WGPUPrimitiveTopology_TriangleList;
        desc.primitive.cullMode=WGPUCullMode_None;

        WGPUBlendState alpha=WGPU_BLEND_STATE_INIT;
        alpha.color.srcFactor=WGPUBlendFactor_SrcAlpha;
        alpha.color.dstFactor=WGPUBlendFactor_OneMinusSrcAlpha;
        alpha.alpha.srcFactor=WGPUBlendFactor_One;
        alpha.alpha.dstFactor=WGPUBlendFactor_OneMinusSrcAlpha;
        auto create=[&](Layer layer,const char* vertex="vs",const char* entry=nullptr){
            auto policy=state(layer);
            const bool blend=policy.blend==Blend::alpha || policy.blend==Blend::additive;
            ds.depthCompare=policy.depth==Depth::alwaysRead?WGPUCompareFunction_Always:WGPUCompareFunction_GreaterEqual;
            ds.depthWriteEnabled=policy.depth==Depth::reverseWrite?WGPUOptionalBool_True:WGPUOptionalBool_False;
            desc.vertex.entryPoint=view(vertex);
            fs.entryPoint=view(entry?entry:blend?"sprite":"fs");
            target.blend=blend?&alpha:nullptr;
            alpha.color.dstFactor=policy.blend==Blend::additive?WGPUBlendFactor_One:WGPUBlendFactor_OneMinusSrcAlpha;
            return wgpuDeviceCreateRenderPipeline(g_device,&desc);
        };
        pipeline=create(Layer::surface);
        skinned=create(Layer::surface,"skin");
        panels=create(Layer::foreground);
        if(displayFormat!=WGPUTextureFormat_Undefined){
            target.format=displayFormat;
            desc.depthStencil=nullptr;
            displayPipeline=create(Layer::foreground);
            desc.depthStencil=&ds;
            target.format=WGPUTextureFormat_RGBA8Unorm;
        }
        transparent=create(Layer::translucent);
        wet=create(Layer::translucent,"vs","wetSprite");
        WGPUColorTargetState targets[]={target,target};
        targets[1].blend=nullptr;
        fs.targetCount=2;fs.targets=targets;
        rearCapture=create(Layer::foreground,"vs","backdrop");
        targets[0].blend=nullptr;
        capture=create(Layer::surface,"vs","capture");
        skinCapture=create(Layer::surface,"skin","capture");
        fs.targetCount=1;fs.targets=&target;
        additive=create(Layer::glow);
        soft=create(Layer::glow,"vs","softGlow");
        fs.targets=nullptr;fs.targetCount=0;
        fs.entryPoint=view("shadowMask");
        ds.depthCompare=WGPUCompareFunction_Greater;
        ds.depthWriteEnabled=WGPUOptionalBool_True;
        desc.vertex.entryPoint=view("castStatic");
        casters=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        desc.vertex.entryPoint=view("castSkin");
        skinCasters=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        desc.vertex.entryPoint=view("localStatic");
        localCasters=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        desc.vertex.entryPoint=view("localSkin");
        localSkinCasters=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        fs.targets=&target;fs.targetCount=1;
        desc.vertex.entryPoint=view("fullscreen");
        desc.depthStencil=nullptr;
        target.blend=nullptr;
        fs.entryPoint=view("atmosphere");
        post=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        fs.entryPoint=view("resolveSurface");
        reflectPass=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        WGPUComputePipelineDescriptor cs=WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        cs.compute.module=module;cs.compute.entryPoint=view("compose");
        compose=wgpuDeviceCreateComputePipeline(g_device,&cs);
        cs.compute.entryPoint=view("rejectInstances");
        visibility=wgpuDeviceCreateComputePipeline(g_device,&cs);
        wgpuShaderModuleRelease(module);
        params=make_buffer(sizeof lastParams,WGPUBufferUsage_Uniform|WGPUBufferUsage_CopyDst);
        // A valid draw always has nonzero width. Force the first upload.
        lastParams[0]=0;
    }
    template<class Residency>
    bool draw(const Batch& f,Residency& resident,unsigned w,unsigned h,WGPUBuffer g_scratch,
              unsigned at=0,bool overlay=false,bool extension=false,bool deferUI=false,std::uint64_t atlasSerial=0,bool inventoryUI=false){
        clearDisplay();
        if(!g_device || !g_queue || !g_scratch || !w || !h || !f.valid() ||
           uint64_t(w)*h+at>wgpuBufferGetSize(g_scratch)/4)return false;
        bool cast=(f.flags&gpuShadows) && f.texels.size()>=176 && (f.texels[0]&gpuShadows);
        unsigned levels=cast?f.texels[42]:1;
        unsigned side=cast?f.texels[43]:1;
        if(cast && (levels<1 || levels>3 || side!=(256u<<levels)))return false;
        init();resize(w,h);
        auto cv=attachment(0,color);
        auto dv=attachment(1,depth);
        auto flags=f.flags;
        // Reject stale or absent lighting headers on scene/setting transitions.
        if(f.texels.size()<176 || !(f.texels[0]&dynamicLight) || !(f.scale>0))
            flags&=~unsigned(dynamicLight);
        const bool soften=(flags&(dynamicLight|haze))==(dynamicLight|haze) && f.panelStart>f.glowStart;
        auto glow=soften?soft:additive;
        // Economy retains the existing presentation-only AA.
        if(flags&economy)flags&=~unsigned(spatialAA);
        bool filter=flags&(spatialAA|worldLighting|colourBoost|ao|bloom|haze);
        const bool wetFrame=(flags&water) && std::any_of(f.vertices.begin()+f.interfaceStart,
            f.vertices.begin()+f.glowStart,[](const auto& v){return (v.texture&Surface::ripple)!=0;});
        const bool screens=f.texels.size()>=176 && (wetFrame || (flags&reflection));
        const bool trace=screens && (flags&reflection);
        auto viewFor=[&](WGPUTexture& texture){
            if(!texture){
                WGPUTextureDescriptor d=WGPU_TEXTURE_DESCRIPTOR_INIT;
                d.size={w,h,1};d.dimension=WGPUTextureDimension_2D;
                d.format=WGPUTextureFormat_RGBA8Unorm;
                d.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_TextureBinding|WGPUTextureUsage_CopyDst;
                texture=wgpuDeviceCreateTexture(g_device,&d);
            }
            return attachment(texture==surfaceMap?2:3,texture);
        };
        auto surfaceView=trace?viewFor(surfaceMap):nullptr;
        auto sceneView=screens?viewFor(filteredColor):cv;
        auto solid=trace?capture:pipeline;
        auto animated=trace?skinCapture:skinned;
        auto rear=trace?rearCapture:panels;
        auto blend=screens && wetFrame?wet:transparent;
        // Ping-pong the existing post target. No third colour allocation
        // when both reflection and atmosphere run, even after live toggles.
        auto filteredView=filter?(screens?cv:viewFor(filteredColor)):nullptr;
        unsigned info[28]={w,h,at,inventoryUI?3u:overlay?1u:(extension?0u:2u),flags,
                         std::bit_cast<unsigned>(f.scale),std::bit_cast<unsigned>(f.bias),f.hazeTint};
        auto bytes=f.vertices.size()*sizeof(Vtx),images=f.texels.size()*4;
        if(bytes>geometryBytes)geometryMirror.prior.clear();
        reserve(geometry,geometryBytes,bytes,vertexLimit*sizeof(Vtx));
        reuse.copies.clear();
        using Clock=std::chrono::steady_clock;
        auto last=timestampNs?Clock::now():Clock::time_point{};
        auto cpu=[&](){
            if(!timestampNs)return 0.0;
            auto stamp=Clock::now();
            double ms=std::chrono::duration<double,std::milli>(stamp-last).count();
            last=stamp;
            return ms;
        };
        auto& geometryData=f.vertices;
        std::size_t sent=0;
        // Queue writes copy the source synchronously. Let the existing
        // workers compare atlas pages during that copy. Never call WebGPU
        // on a worker or nest two submissions to the same range pool.
        struct Range {std::size_t first,length;};
        Range pending[BufferMirror<Vtx>::maxWrites];
        unsigned count=0;
        std::size_t packedBlocks=0;
        auto submitGeometry=[&]{
            // Compact uploads can overlap the atlas comparison too. The
            // pack jobs have joined and only this thread touches the queue.
            for(unsigned b=0;b<packedBlocks;++b){
                auto offset=b*VertexUpdates::stride;
                if(patches.lengths[b])wgpuQueueWriteBuffer(g_queue,updates,offset*4,patches.words.data()+offset,4*patches.lengths[b]);
            }
            for(unsigned i=0;i<count;i++){
                auto [first,length]=pending[i];
                wgpuQueueWriteBuffer(g_queue,geometry,first*sizeof(Vtx),geometryData.data()+first,length*sizeof(Vtx));
            }
        };
        bool expandVertices=false;
        if(compactVertices && bytes>=1024*1024){
            auto blocks=patches.pack(geometryData,geometryMirror.prior);
            for(unsigned b=0;b<blocks;++b)sent+=4*patches.lengths[b];
            if(sent && sent<bytes*9/10){
                initUnpack();
                reserve(updates,updateCapacity,blocks*VertexUpdates::stride*4,VertexUpdates::limit*VertexUpdates::stride*4);
                packedBlocks=blocks;
                expandVertices=true;
            }else if(sent){
                pending[count++]={0,geometryData.size()};
                sent=bytes;
            }
        }else{
            geometryMirror.sync(geometryData,[&](std::size_t first,std::size_t length){
                pending[count++]={first,length};
                sent+=length*sizeof(Vtx);
            });
        }
        if(stats){
            static unsigned frames=0;
            static std::uint64_t total=0,saved=0;
            total+=bytes;saved+=bytes-sent;
            if(++frames%300==0)std::fprintf(stderr,"[geometry] bytes=%llu reused=%llu\n",
                (unsigned long long)total,(unsigned long long)saved);
        }
        // The second interval includes the overlapped vertex transfers.
        auto verticesMs=cpu();
        if(!atlasSerial || uploadedSerial!=atlasSerial || atlasMirror.prior.size()!=f.texels.size())
            uploadAtlas(f.texels,f.offsets,submitGeometry);
        else submitGeometry();
        uploadedSerial=atlasSerial;
        auto atlasMs=cpu();
        info[24]=std::bit_cast<unsigned>(f.presentationGain);
        info[25]=f.tone;
        std::copy(f.extension.begin(),f.extension.end(),info+8);
        // Interpolated draws often share all output settings. Compare the
        // complete payload, including HUD overrides and float bits.
        static_assert(sizeof info==sizeof lastParams && sizeof info==112);
        if(std::memcmp(lastParams,info,sizeof info)){
            wgpuQueueWriteBuffer(g_queue,params,0,info,sizeof info);
            std::memcpy(lastParams,info,sizeof info);
        }
        WGPUBindGroupEntry entries[4]={WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT};
        entries[0].buffer=geometry;entries[0].size=bytes;
        entries[1].binding=1;entries[1].buffer=atlas;entries[1].size=images;
        WGPUBindGroupDescriptor bg=WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        // Automatic layouts include the sampled depth view only on receivers.
        bool local=cast && f.texels[41]!=0;
        auto shadowView=[&](WGPUTexture& map,unsigned size,unsigned height){
            if(!map || wgpuTextureGetWidth(map)!=size){
                dropView(&map==&sunMap?4:5);
                if(map)wgpuTextureRelease(map);
                WGPUTextureDescriptor desc=WGPU_TEXTURE_DESCRIPTOR_INIT;
                desc.size={size,height,1};
                desc.dimension=WGPUTextureDimension_2D;
                desc.format=WGPUTextureFormat_Depth32Float;
                desc.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_TextureBinding;
                map=wgpuDeviceCreateTexture(g_device,&desc);
            }
            return attachment(&map==&sunMap?4:5,map);
        };
        auto sunView=shadowView(sunMap,levels>1?side+side/2:side,side);
        auto localSide=local || (localMap && wgpuTextureGetWidth(localMap)>1)?512u:1u;
        auto localView=shadowView(localMap,localSide,localSide);
        if(stats && cast){
            static unsigned samples=0;
            if(samples++%120==0)std::fprintf(stderr,"[lighting] sun=%u cascades=%u local=%u lights=%u flags=%u\n",
                side,levels,f.texels[41],f.texels[2],f.texels[0]);
        }
        bg.entryCount=2;bg.entries=entries;
        auto overlayGroup=[&](WGPURenderPipeline pipeline){
            bg.layout=wgpuRenderPipelineGetBindGroupLayout(pipeline,0);
            auto layout=bg;
            WGPUBindGroupEntry inputs[6];
            std::copy_n(entries,bg.entryCount,inputs);
            if(pipeline!=casters && pipeline!=skinCasters && pipeline!=localCasters && pipeline!=localSkinCasters){
                auto& e=inputs[layout.entryCount++];
                e=WGPU_BIND_GROUP_ENTRY_INIT;e.binding=4;e.textureView=sunView;
                auto& point=inputs[layout.entryCount++];
                point=WGPU_BIND_GROUP_ENTRY_INIT;point.binding=8;point.textureView=localView;
            }
            if(pipeline==soft){
                auto& e=inputs[layout.entryCount++];
                e=WGPU_BIND_GROUP_ENTRY_INIT;e.binding=6;e.textureView=dv;
            }
            if(pipeline==wet){
                unsigned binding=5;
                for(auto v:{cv,dv}){
                    auto& e=inputs[layout.entryCount++];
                    e=WGPU_BIND_GROUP_ENTRY_INIT;e.binding=binding++;e.textureView=v;
                }
            }
            layout.entries=inputs;
            auto group=wgpuDeviceCreateBindGroup(g_device,&layout);
            wgpuBindGroupLayoutRelease(bg.layout);
            return group;
        };
        auto sceneGroup=overlayGroup(solid);
        auto shadowGroup=cast?overlayGroup(casters):nullptr;
        auto localGroup=local?overlayGroup(localCasters):nullptr;
        WGPUBindGroup localSkinGroup{},skinShadowGroup{},skinGroup{},visibilityGroup{};
        if(!resident.data.empty()){
            auto size=resident.stream.size()*sizeof(typename Residency::Vertex);
            auto dynamic=resident.data.size()*sizeof(typename Residency::Word);
            if(size>pointCapacity || resident.uploaded>size)resident.uploaded=0;
            reserve(points,pointCapacity,size,64u<<20);
            reserve(poses,poseCapacity,dynamic,64u<<20);
            if(size>resident.uploaded)
                wgpuQueueWriteBuffer(g_queue,points,resident.uploaded,
                    reinterpret_cast<const unsigned char*>(resident.stream.data())+resident.uploaded,size-resident.uploaded);
            static unsigned seen=0;
            if(stats && (seen++%100==0 || seen==2)){
                unsigned groups=0;
                for(auto& d:resident.draws)groups+=d.start!=0;
                std::fprintf(stderr,"[resident] meshes=%zu groups=%u uploaded=%zu total=%zu poses=%zu\n",
                    size_t(resident.instanceCount),groups,size-resident.uploaded,size,dynamic);
            }
            resident.uploaded=unsigned(size);
            wgpuQueueWriteBuffer(g_queue,poses,0,resident.data.data(),dynamic);
            entries[2].binding=2;entries[2].buffer=points;entries[2].size=size;
            entries[3].binding=3;entries[3].buffer=poses;entries[3].size=dynamic;
            bg.entryCount=4;
            skinGroup=overlayGroup(animated);
            if(cast)skinShadowGroup=overlayGroup(skinCasters);
            if(local)localSkinGroup=overlayGroup(localSkinCasters);
            bg.entryCount=2;
            if(cull && resident.instanceCount && resident.instanceCount<=65535){
                bg.layout=wgpuComputePipelineGetBindGroupLayout(visibility,0);
                entries[1].buffer=poses;entries[1].size=dynamic;
                visibilityGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
                wgpuBindGroupLayoutRelease(bg.layout);
                entries[1].buffer=atlas;entries[1].size=images;
            }
        }
        auto sceneFX=f.glowStart>f.interfaceStart?overlayGroup(blend):nullptr;
        auto glowFX=f.panelStart>f.glowStart?overlayGroup(glow):nullptr;
        auto rearGroup=f.foreground>f.panelStart?overlayGroup(rear):nullptr;
        if(deferUI && f.presentationGain==1 && displayPipeline && f.vertices.size()>f.foreground){
            displayFirst=f.foreground;
            displayCount=unsigned(f.vertices.size())-displayFirst;
            displayGroup=overlayGroup(displayPipeline);
        }
        auto spriteGroup=!displayGroup && f.vertices.size()>f.foreground?overlayGroup(panels):nullptr;
        entries[0]=WGPU_BIND_GROUP_ENTRY_INIT;
        WGPUBindGroup reflectionGroup{};
        if(trace){
            entries[0]=entries[1];
            unsigned index=1;
            for(auto v:{cv,dv,surfaceView}){
                auto& e=entries[index];
                e=WGPU_BIND_GROUP_ENTRY_INIT;e.binding=index+4;e.textureView=v;
                ++index;
            }
            bg.entryCount=4;bg.layout=wgpuRenderPipelineGetBindGroupLayout(reflectPass,0);
            reflectionGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
            wgpuBindGroupLayoutRelease(bg.layout);
            entries[0]=WGPU_BIND_GROUP_ENTRY_INIT;
            entries[1]=WGPU_BIND_GROUP_ENTRY_INIT;entries[1].binding=1;
            entries[2]=WGPU_BIND_GROUP_ENTRY_INIT;
        }
        entries[0].textureView=filter?filteredView:sceneView;
        entries[1].buffer=g_scratch;entries[1].size=WGPU_WHOLE_SIZE;
        entries[2].binding=2;entries[2].buffer=params;entries[2].size=112;
        bg.layout=wgpuComputePipelineGetBindGroupLayout(compose,0);
        bg.entryCount=3;
        auto outputGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
        wgpuBindGroupLayoutRelease(bg.layout);
        WGPUBindGroup filterGroup{};
        if(filter){
            entries[0].textureView=sceneView;
            entries[1]=WGPU_BIND_GROUP_ENTRY_INIT;entries[1].binding=1;entries[1].textureView=dv;
            entries[3]=WGPU_BIND_GROUP_ENTRY_INIT;
            entries[3].binding=3;entries[3].buffer=atlas;entries[3].size=std::min<size_t>(images,176*4);
            bg.entryCount=4;
            bg.layout=wgpuRenderPipelineGetBindGroupLayout(post,0);
            filterGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
            wgpuBindGroupLayoutRelease(bg.layout);
        }
        auto setupMs=cpu();
        auto enc=wgpuDeviceCreateCommandEncoder(g_device,nullptr);
        for(auto c:reuse.copies)
            wgpuCommandEncoderCopyBufferToBuffer(enc,alternate,4*c.from,atlas,4*c.to,4*c.count);
        auto timing=beginSample();
        WGPUPassTimestampWrites ts=WGPU_PASS_TIMESTAMP_WRITES_INIT;
        auto mark=[&](const char* name)->const WGPUPassTimestampWrites*{
            if(!timing || timing->count>=12)return nullptr;
            ts.querySet=timing->queries;
            ts.beginningOfPassWriteIndex=timing->count*2;
            ts.endOfPassWriteIndex=timing->count*2+1;
            timing->names[timing->count++]=name;
            return &ts;
        };
        WGPUComputePassDescriptor cd=WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
        if(expandVertices){
            // A clean block retains its previous vertices. Clear its index
            // table so the previous frame's updates cannot replay.
            for(unsigned b=0;b*VertexUpdates::block<geometryData.size();++b)
                if(!patches.lengths[b])wgpuCommandEncoderClearBuffer(enc,updates,
                    b*VertexUpdates::stride*4,VertexUpdates::block*4);
            cd.timestampWrites=mark("unpack");
            expand(enc,unsigned(geometryData.size()),cd);
        }
        if(visibilityGroup){
            cd.timestampWrites=mark("visibility");
            auto c=wgpuCommandEncoderBeginComputePass(enc,&cd);
            wgpuComputePassEncoderSetPipeline(c,visibility);
            wgpuComputePassEncoderSetBindGroup(c,0,visibilityGroup,0,nullptr);
            wgpuComputePassEncoderDispatchWorkgroups(c,resident.instanceCount,1,1);
            wgpuComputePassEncoderEnd(c);wgpuComputePassEncoderRelease(c);
            wgpuBindGroupRelease(visibilityGroup);
        }
        auto castMap=[&](WGPUTextureView target,WGPURenderPipeline fixed,WGPURenderPipeline moving,
                         WGPUBindGroup rigid,WGPUBindGroup animatedGroup){
            WGPURenderPassDepthStencilAttachment z=WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
            z.view=target;z.depthClearValue=0;
            z.depthLoadOp=WGPULoadOp_Clear;z.depthStoreOp=WGPUStoreOp_Store;
            WGPURenderPassDescriptor desc=WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            desc.depthStencilAttachment=&z;
            desc.timestampWrites=mark(target==sunView?"sun":"local");
            auto pass=wgpuCommandEncoderBeginRenderPass(enc,&desc);
            int bound=-1;
            const bool sun=target==sunView;
            for(auto& r:resident.draws){
                int skin=r.start!=0;
                if(!skin && std::none_of(f.vertices.begin()+r.first,f.vertices.begin()+r.first+r.count,
                    [](const auto& v){return (v.texture&0x10000000u)!=0;}))continue;
                if(skin!=bound){
                    wgpuRenderPassEncoderSetPipeline(pass,skin?moving:fixed);
                    wgpuRenderPassEncoderSetBindGroup(pass,0,skin?animatedGroup:rigid,0,nullptr);
                    bound=skin;
                }
                for(unsigned level=0;level<(sun?levels:1u);++level){
                    if(sun && levels>1){
                        const float extent=float(side>>level);
                        wgpuRenderPassEncoderSetViewport(pass,level?float(side):0.f,level==2?float(side/2):0.f,extent,extent,0,1);
                    }
                    wgpuRenderPassEncoderDraw(pass,r.count,r.instances,r.first,r.start|(level<<24));
                }
            }
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            wgpuBindGroupRelease(rigid);
            if(animatedGroup)wgpuBindGroupRelease(animatedGroup);
        };
        if(cast)castMap(sunView,casters,skinCasters,shadowGroup,skinShadowGroup);
        if(local)castMap(localView,localCasters,localSkinCasters,localGroup,localSkinGroup);
        // Snapshot samples before composition, never read neighbouring writes.
        if(overlay){
            // The GPU overwrites four uniform words. Invalidate the host
            // mirror so even an identical following draw restores them.
            lastParams[0]=0;
            for(unsigned i=0;i<4;i++)
                wgpuCommandEncoderCopyBufferToBuffer(enc,g_scratch,4ull*(at+(h/2)*w+(1+2*i)*w/8),params,16+4*i,4);
        }
        WGPURenderPassColorAttachment ca=WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view=cv;ca.loadOp=WGPULoadOp_Clear;ca.storeOp=WGPUStoreOp_Store;
        auto rgb=f.backgroundRGB;
        ca.clearValue={double(rgb&255)/255,double((rgb>>8)&255)/255,double((rgb>>16)&255)/255,inventoryUI?0.0:1.0};
        WGPURenderPassDepthStencilAttachment da=WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        da.view=dv;da.depthClearValue=0;
        da.depthLoadOp=WGPULoadOp_Clear;da.depthStoreOp=(filter || screens)?WGPUStoreOp_Store:WGPUStoreOp_Discard;
        WGPURenderPassDescriptor rp=WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rp.colorAttachmentCount=1;rp.colorAttachments=&ca;rp.depthStencilAttachment=&da;
        WGPURenderPassColorAttachment targets[]={ca,ca};
        if(trace){
            targets[1].view=surfaceView;targets[1].clearValue={0,0,0,0};
            rp.colorAttachmentCount=2;rp.colorAttachments=targets;
        }
        rp.timestampWrites=mark("world");
        auto pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
        if(rearGroup){
            wgpuRenderPassEncoderSetPipeline(pass,rear);
            wgpuRenderPassEncoderSetBindGroup(pass,0,rearGroup,0,nullptr);
            wgpuRenderPassEncoderDraw(pass,f.foreground-f.panelStart,1,f.panelStart,0);
            wgpuBindGroupRelease(rearGroup);
        }
        wgpuRenderPassEncoderSetPipeline(pass,solid);
        wgpuRenderPassEncoderSetBindGroup(pass,0,sceneGroup,0,nullptr);
        bool skinning=false;
        for(auto& range:resident.draws){
            if(skinning!=bool(range.start)){
                skinning=!skinning;
                wgpuRenderPassEncoderSetPipeline(pass,skinning?animated:solid);
                wgpuRenderPassEncoderSetBindGroup(pass,0,skinning?skinGroup:sceneGroup,0,nullptr);
            }
            wgpuRenderPassEncoderDraw(pass,range.count,range.instances,range.first,range.start);
        }
        if(skinGroup)wgpuBindGroupRelease(skinGroup);
        auto paint=[&](WGPURenderPipeline pipeline,WGPUBindGroup group,unsigned begin,unsigned end){
            if(!group)return;
            wgpuRenderPassEncoderSetPipeline(pass,pipeline);
            wgpuRenderPassEncoderSetBindGroup(pass,0,group,0,nullptr);
            wgpuRenderPassEncoderDraw(pass,end-begin,1,begin,0);
            wgpuBindGroupRelease(group);
        };
        if(screens){
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            rp.colorAttachmentCount=1;rp.colorAttachments=&ca;ca.view=sceneView;
            if(trace){
                rp.depthStencilAttachment=nullptr;
                rp.timestampWrites=mark("reflection");
                pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
                wgpuRenderPassEncoderSetPipeline(pass,reflectPass);
                wgpuRenderPassEncoderSetBindGroup(pass,0,reflectionGroup,0,nullptr);
                wgpuRenderPassEncoderDraw(pass,3,1,0,0);
                wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
                wgpuBindGroupRelease(reflectionGroup);
            }else{
                WGPUTexelCopyTextureInfo src=WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
                src.texture=color;
                auto dst=src;dst.texture=filteredColor;
                WGPUExtent3D size{w,h,1};
                wgpuCommandEncoderCopyTextureToTexture(enc,&src,&dst,&size);
            }
            ca.loadOp=WGPULoadOp_Load;
            da.depthReadOnly=true;
            da.depthLoadOp=WGPULoadOp_Undefined;da.depthStoreOp=WGPUStoreOp_Undefined;
            rp.depthStencilAttachment=&da;
            rp.timestampWrites=mark("transparency");
            pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
        }
        paint(blend,sceneFX,f.interfaceStart,f.glowStart);
        if(soften && !screens){
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            ca.loadOp=WGPULoadOp_Load;
            da.depthReadOnly=true;
            da.depthLoadOp=WGPULoadOp_Undefined;da.depthStoreOp=WGPUStoreOp_Undefined;
            rp.timestampWrites=mark("glow");
            pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
        }
        paint(glow,glowFX,f.glowStart,f.panelStart);
        if(filter){
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            ca.view=filteredView;ca.loadOp=WGPULoadOp_Clear;
            rp.depthStencilAttachment=nullptr;
            rp.timestampWrites=mark("post");
            pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
            wgpuRenderPassEncoderSetPipeline(pass,post);
            wgpuRenderPassEncoderSetBindGroup(pass,0,filterGroup,0,nullptr);
            wgpuRenderPassEncoderDraw(pass,3,1,0,0);
            wgpuBindGroupRelease(filterGroup);
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            ca.loadOp=WGPULoadOp_Load;
            rp.depthStencilAttachment=&da;
            if(!screens && !soften)da.depthStoreOp=WGPUStoreOp_Discard;
            rp.timestampWrites=mark("hud");
            pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
        }
        paint(panels,spriteGroup,f.foreground,unsigned(f.vertices.size()));
        wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
        cd.timestampWrites=mark("compose");
        auto compute=wgpuCommandEncoderBeginComputePass(enc,&cd);
        wgpuComputePassEncoderSetPipeline(compute,compose);
        wgpuComputePassEncoderSetBindGroup(compute,0,outputGroup,0,nullptr);
        wgpuComputePassEncoderDispatchWorkgroups(compute,(w+7)/8,(h+7)/8,1);
        wgpuComputePassEncoderEnd(compute);wgpuComputePassEncoderRelease(compute);
        if(timing){
            wgpuCommandEncoderResolveQuerySet(enc,timing->queries,0,timing->count*2,timing->resolve,0);
            wgpuCommandEncoderCopyBufferToBuffer(enc,timing->resolve,0,timing->read,0,timing->count*16);
        }
        auto cmd=wgpuCommandEncoderFinish(enc,nullptr);
        auto encodeMs=cpu();
        wgpuQueueSubmit(g_queue,1,&cmd);
        if(timestampNs)std::fprintf(stderr,"[cpu-gpu] %.4f %.4f %.4f %.4f %.4f copies=%zu geometry=%zu/%zu\n",
                                   verticesMs,atlasMs,setupMs,encodeMs,cpu(),reuse.copies.size(),sent,bytes);
        if(timing)readSample();
        wgpuCommandBufferRelease(cmd);wgpuCommandEncoderRelease(enc);
        wgpuBindGroupRelease(sceneGroup);wgpuBindGroupRelease(outputGroup);
        return true;
    }
};
}
