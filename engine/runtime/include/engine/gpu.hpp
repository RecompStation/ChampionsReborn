#pragma once
#include "streams.hpp"
#include <webgpu/webgpu.h>
#include <string>
#include <cstdio>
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
    @location(3) world:vec3f
}
@group(0) @binding(0) var<storage,read> vertices: array<Vertex>;
@group(0) @binding(1) var<storage,read> pixels: array<u32>;
@vertex fn vs(@builtin(vertex_index) i: u32) -> Raster {
    return staticVertex(i);
}
fn staticVertex(i:u32)->Raster {
    let p=vertices[i];
    return Raster(p.pos,p.uv,unpack4x8unorm(p.color)*(255.0/128.0),p.image,worldPoint(p.pos,p.image));
}
struct SourcePoint {
    position:vec4f,
    joints:u32,
    weights:u32,
    padding:vec2u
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
    if(lane==0u && atomicLoad(&outside)!=0u){candidates[index].w=0u;}
}
@vertex fn skin(@builtin(vertex_index) i:u32,@builtin(instance_index) instance:u32) -> Raster {
    return skinnedVertex(i,instance);
}
fn skinnedVertex(i:u32,instance:u32)->Raster {
    let entry=instances[instance];
    if(entry.w==0u){return Raster(vec4f(2,2,2,1),vec2f(0),vec4f(0),0u,vec3f(0));}
    let src=points[i];
    var clip=vec4f(0);
    for(var shift=0u;shift<32u;shift+=8u){
        let weight=(src.weights>>shift)&255u;
        if(weight==0u){continue;}
        let row=entry.x+4u*((src.joints>>shift)&63u);
        for(var j=0u;j<4u;j++){
            clip+=bitcast<vec4f>(instances[row+j])*(src.position[j]*f32(weight));
        }
    }
    let p=vertices[entry.y+(i-entry.z)];
    return Raster(clip,p.uv,unpack4x8unorm(p.color)*(255.0/128.0),p.image,worldPoint(clip,p.image));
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
    let flat=normal;
    var finish=select(vec4f(0.8,0.2,0,0),vec4f(0.36,0.68,0,0),glossy);
    if(mapped){finish=unpack4x8unorm(pixels[extra]);}
    let determinant=du.x*dv.y-du.y*dv.x;
    if(finish.w>0 && abs(determinant)>1e-12 && footprint<4.0){
        let uv=clamp(p.uv,vec2f(0),vec2f(1))*vec2f(dims)-0.5;
        let at=vec2i(floor(uv));
        let f=fract(uv);
        let start=extra+1u;
        var grad=slopePair(start,dims,at);
        if((flags&32768u)==0u){
            grad=mix(mix(grad,slopePair(start,dims,at+vec2i(1,0)),f.x),
                     mix(slopePair(start,dims,at+vec2i(0,1)),slopePair(start,dims,at+vec2i(1)),f.x),f.y);
        }
        let t=dx*dv.y-dy*du.y;
        let b=dy*du.x-dx*dv.x;
        let strength=finish.w*sign(determinant)*(1.0-smoothstep(1.0,4.0,footprint));
        normal=normalize(flat+(t*grad.x*inverseSqrt(max(dot(t,t),1e-20))+
                               b*grad.y*inverseSqrt(max(dot(b,b),1e-20)))*strength);
    }
    let power=mix(80.0,5.0,finish.x);
    let specTint=mix(vec3f(1),albedo,finish.z)*finish.y;
    var highlights=vec3f(0);
    var vis=1.0;
    if((flags&262144u)!=0u){vis=gpuVisibility(p.world);}
    else if((flags&4096u)!=0u && pixels[1]>0u){vis=visibility(lightSpace(p.world));}
    var rgb=p.color.rgb*mix(0.68,1.0,vis);
    let sun=triple(17u);
    if(finishOn){
        let facing=clamp(dot(normal,eye),0.0,1.0);
        let spec=pow(max(dot(normal,normalize(sun+eye)),0.0),power);
        highlights+=specTint*(0.025+0.09*(1.0-facing)+spec*vis*0.38*max(0.0,dot(normal,sun)));
        rgb*=1.0-0.14*finish.z;
    }
    if((flags&2048u)==0u){
        rgb*=1.0+0.55*dot(normal-flat,sun)*vis;
    }else{
        let lambert=max(0.0,dot(normal,sun));
        let tint=triple(35u)+triple(38u)*lambert*vis;
        rgb*=vec3f(1)+(tint-vec3f(dot(tint,vec3f(1.0/3.0))))/1024;
        rgb*=0.86+0.26*lambert;
        if(!finishOn && glossy && lambert>0){
            rgb+=vec3f(1,0.96,0.9)*pow(max(0.0,dot(normal,normalize(sun+eye))),24)*vis*0.195;
        }
        for(var i=0u;i<pixels[2];i++){
            let k=48u+8u*i;
            let d=triple(k)-p.world;
            let falloff=1-dot(d,d)*scalar(k+3u);
            if(falloff<=0 || dot(d,d)<0.00001){continue;}
            let l=normalize(d);
            let diffuse=max(0.0,dot(normal,l));
            if(diffuse<=0){continue;}
            var spec=0.0;
            if(finishOn){
                highlights+=specTint*pow(max(0.0,dot(normal,normalize(l+eye))),power)*triple(k+4u)*(falloff*falloff/255);
            }else if(glossy){spec=0.7*pow(max(0.0,dot(normal,normalize(l+eye))),24);}
            rgb+=(p.color.rgb*diffuse+vec3f(spec))*triple(k+4u)*(falloff*falloff/128);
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
    return vec4f(albedo*clamp(rgb,vec3f(0),vec3f(255.0/128.0))+highlights,p.color.a);
}
fn bilinear(base:u32,dims:vec2u,uv:vec2f)->vec4f {
    let pos=clamp(uv,vec2f(0),vec2f(1))*vec2f(dims)-0.5;
    let a=vec2i(floor(pos));
    let f=fract(pos);
    return mix(mix(fetch(base,dims,a),fetch(base,dims,a+vec2i(1,0)),f.x),
               mix(fetch(base,dims,a+vec2i(0,1)),fetch(base,dims,a+vec2i(1)),f.x),f.y);
}
fn anisotropic(base:u32,dims:vec2u,uv:vec2f,dx:vec2f,dy:vec2f)->vec4f {
    let major=select(dy,dx,length(dx)>length(dy));
    let span=length(major);
    let minor=max(1.0,max(min(length(dx),length(dy)),span*0.25));
    let lod=log2(minor);
    var offset=base;
    var skip=0u;
    if((pixels[base]&0x40000000u)!=0u){
        let count=dims.x*dims.y;
        skip=1u+select(0u,(count+1u)/2u,(pixels[base+1u+count]>>24u)!=0u);
    }
    var size=dims;
    for(var i=0u;i<u32(min(lod,12.0)) && all(size>=vec2u(2));i++){
        offset+=size.x*size.y+skip;skip=0u;
        size/=2u;
    }
    let taps=u32(clamp(ceil(span/minor),1.0,4.0));
    var sum=vec4f(0);
    for(var i=0u;i<taps;i++){
        let sampleUV=uv+major/vec2f(dims)*((f32(i)+0.5)/f32(taps)-0.5);
        var c=bilinear(offset,size,sampleUV);
        if(all(size>=vec2u(2))){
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
fn shadowCoord(world:vec3f)->vec3f {
    // Snap the light-space center to a texel to avoid shimmering in motion.
    let scale=select(1024.0,512.0,(pixels[0]&32768u)!=0u)/384;
    let center=lightSpace(triple(20u));
    return lightSpace(world)-vec3f(round(center.xy*scale)/scale,center.z);
}
fn projectCaster(p:Raster)->Raster {
    var out=p;
    let q=shadowCoord(p.world);
    out.pos=vec4f(q.x/192,-q.y/192,0.5+q.z/4096,1);
    if((p.image&0x10000000u)==0u || p.pos.w<=0){out.pos=vec4f(2,2,2,1);}
    return out;
}
@vertex fn castStatic(@builtin(vertex_index) i:u32)->Raster {
    return projectCaster(staticVertex(i));
}
@vertex fn castSkin(@builtin(vertex_index) i:u32,@builtin(instance_index) id:u32)->Raster {
    return projectCaster(skinnedVertex(i,id));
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
fn gpuVisibility(world:vec3f)->f32 {
    let q=shadowCoord(world);
    let size=f32(textureDimensions(sunDepth).x);
    let uv=(q.xy/384+0.5)*size;
    let border=min(uv,vec2f(size)-uv);
    if(min(border.x,border.y)<2){return 1;}
    let z=0.5+(q.z+1.6)/4096;
    var result=0.0;
    for(var y=-1;y<=1;y++){
        for(var x=-1;x<=1;x++){
            let sampleZ=textureLoad(sunDepth,vec2i(uv)+vec2i(x,y),0);
            result+=select(0.0,1.0,z>=sampleZ);
        }
    }
    return result/9;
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
        let distance=(texel-0.5)/span;
        let coverage=smoothstep(vec4f(-0.65),vec4f(0.65),distance);
        // Colour button artwork shares the type atlas. Do not quantize
        // its RGB channels independently or alter the icon's hue.
        let chroma=max(texel.r,max(texel.g,texel.b))-min(texel.r,min(texel.g,texel.b));
        let neutral=1.0-smoothstep(0.02,0.12,chroma);
        let weight=smoothstep(0.0,0.65,magnification);
        texel=mix(texel,coverage,weight*vec4f(vec3f(neutral*0.82),0.68));
    }
    let lighting=lit(p,texel.rgb,dims);
    var result=vec4f(lighting.rgb,texel.a*lighting.a);
    if(!minified && usesReference(p.image)){result.a=texel.a;}
    if (!outline && (p.image&0x22000000u)==0x22000000u) {
        return vec4f(result.rgb,min(1.0,result.a*1.45));
    }
    return result;
}
@fragment fn fs(p:Raster) -> @location(0) vec4f {
    let color=filtered(p);
    if(rejected(p,color.a)){discard;}
    return vec4f(color.rgb,1);
}
@fragment fn sprite(p:Raster) -> @location(0) vec4f {
    let color=clamp(filtered(p),vec4f(0),vec4f(1));
    if ((p.image&0x80000000u)!=0u) {
        if (color.a>=cutoutThreshold || color.a<=0.001) { discard; }
        return vec4f(color.rgb,color.a*(255.0/128.0));
    }
    return color;
}
 )WGSL";
inline constexpr auto standardOutput=R"WGSL(
struct Output {
    width:u32, height:u32, start:u32, overlay:u32, samples:vec4u,
    extension: array<vec4u,4>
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
    let y=dot(rgb,vec3f(0.2126,0.7152,0.0722));
    let mid=4.0*y*(1.0-y);
    let chroma=rgb-vec3f(y);
    // Lift low midtones slightly, taper saturation at the gamut boundary.
    let spread=max(rgb.x,max(rgb.y,rgb.z))-min(rgb.x,min(rgb.y,rgb.z));
    let tone=y+mid*(0.016+0.075*(y-0.45));
    let tint=mix(vec3f(-0.009,0.0,0.014),vec3f(0.017,0.004,-0.012),smoothstep(0.2,0.8,y));
    return clamp(vec3f(tone)+chroma*(1.0+0.14*mid*(1.0-spread))+mid*tint,vec3f(0),vec3f(1));
}
// Estimate the view-space face slope from reverse depth. Use the
// shallower one-sided difference at silhouettes to avoid lighting across
// object boundaries. Scale to viewport fractions at every internal size.
fn slope(p:vec2i,d:vec2i,z:f32)->f32 {
    let a=z-textureLoad(worldDepth,bounded(p-d),0);
    let b=textureLoad(worldDepth,bounded(p+d),0)-z;
    return select(a,b,abs(b)<abs(a));
}
@fragment fn atmosphere(@builtin(position) pos:vec4f) -> @location(0) vec4f {
    let p=vec2i(pos.xy);
    let bits=outputInfo.samples.x;
    let z=textureLoad(worldDepth,p,0);
    var rgb=textureLoad(colorTarget,p,0).rgb;
    if(z>0 && (bits&2u)!=0u){
        let dims=vec2f(textureDimensions(colorTarget));
        let gradient=vec2f(slope(p,vec2i(1,0),z),slope(p,vec2i(0,1),z))*dims;
        let face=vec3f(gradient.x*0.75,gradient.y,z-dot(pos.xy/dims-0.5,gradient));
        let diffuse=dot(normalize(face),vec3f(0.46,0.64,0.61));
        rgb*=clamp(128.0+20.0*(diffuse-0.52),106.0,140.0)/128.0;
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
    if(outputInfo.overlay==0u){color=hud(p.xy,color);}
    screen[index]=pack4x8unorm(color);
}
)WGSL";
struct Device {
    WGPUDevice g_device{};
    WGPUQueue g_queue{};
    bool stats{},cull=true;
    const char* output=standardOutput;
    Device()=default;
    Device(const Device&)=delete;
    Device& operator=(const Device&)=delete;
    // Borrow device and queue. Release before shutting down the host device.
    ~Device(){
        clearDisplay();
        if(displayPipeline)wgpuRenderPipelineRelease(displayPipeline);
        for(auto p:{skinned,pipeline,panels,transparent,additive,post,casters,skinCasters})if(p)wgpuRenderPipelineRelease(p);
        for(auto p:{compose,visibility})if(p)wgpuComputePipelineRelease(p);
        for(auto b:{geometry,atlas,params,points,poses})if(b)wgpuBufferRelease(b);
        for(auto t:{color,depth,filteredColor,sunMap})if(t)wgpuTextureRelease(t);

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
    WGPURenderPipeline skinned{},pipeline{},panels{},transparent{},additive{},post{},casters{},skinCasters{};
    WGPUComputePipeline compose{},visibility{};
    WGPUBuffer geometry{},atlas{},params{};
    WGPUTexture sunMap{};
    WGPUTexture color{},depth{},filteredColor{};
    unsigned width{},height{};
    std::size_t geometryBytes{},atlasBytes{};
    PageMirror atlasMirror;
    BufferMirror<Vtx> geometryMirror;
    void uploadAtlas(const std::vector<unsigned>& words){
        auto same=atlasMirror.sync(words,[&](std::size_t first,std::size_t count){
            wgpuQueueWriteBuffer(g_queue,atlas,4*first,words.data()+first,4*count);
        });
        if(stats){
            static unsigned frames=0;
            static std::uint64_t requested=0,reused=0;
            requested+=4*words.size();reused+=4*same;
            if(++frames%100==0)std::fprintf(stderr,"[native-upload] frames=%u requested=%llu reused=%llu capacity=%zu\n",
                frames,(unsigned long long)requested,(unsigned long long)reused,geometryBytes+atlasBytes);
        }
    }
    void reserve(WGPUBuffer& buffer,std::size_t& capacity,std::size_t bytes,std::size_t limit){
        if(bytes<=capacity)return;
        if(buffer)wgpuBufferRelease(buffer);
        capacity=std::min(limit,std::bit_ceil(bytes));
        buffer=make_buffer(capacity,WGPUBufferUsage_Storage|WGPUBufferUsage_CopyDst);
    }
    void resize(unsigned w,unsigned h){
        if(w==width && h==height)return;
        if(color)wgpuTextureRelease(color);
        if(depth)wgpuTextureRelease(depth);
        if(filteredColor){wgpuTextureRelease(filteredColor);filteredColor=nullptr;}
        WGPUTextureDescriptor desc=WGPU_TEXTURE_DESCRIPTOR_INIT;
        desc.size={w,h,1};
        desc.dimension=WGPUTextureDimension_2D;
        desc.format=WGPUTextureFormat_RGBA8Unorm;
        desc.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_TextureBinding;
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
        auto create=[&](Layer layer,const char* vertex="vs"){
            auto policy=state(layer);
            const bool blend=policy.blend==Blend::alpha || policy.blend==Blend::additive;
            ds.depthCompare=policy.depth==Depth::alwaysRead?WGPUCompareFunction_Always:WGPUCompareFunction_GreaterEqual;
            ds.depthWriteEnabled=policy.depth==Depth::reverseWrite?WGPUOptionalBool_True:WGPUOptionalBool_False;
            desc.vertex.entryPoint=view(vertex);
            fs.entryPoint=view(blend?"sprite":"fs");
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
        additive=create(Layer::glow);
        fs.targets=nullptr;fs.targetCount=0;
        fs.entryPoint=view("shadowMask");
        ds.depthCompare=WGPUCompareFunction_Greater;
        ds.depthWriteEnabled=WGPUOptionalBool_True;
        desc.vertex.entryPoint=view("castStatic");
        casters=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        desc.vertex.entryPoint=view("castSkin");
        skinCasters=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        fs.targets=&target;fs.targetCount=1;
        desc.vertex.entryPoint=view("fullscreen");
        desc.depthStencil=nullptr;
        target.blend=nullptr;
        fs.entryPoint=view("atmosphere");
        post=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        WGPUComputePipelineDescriptor cs=WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        cs.compute.module=module;cs.compute.entryPoint=view("compose");
        compose=wgpuDeviceCreateComputePipeline(g_device,&cs);
        cs.compute.entryPoint=view("rejectInstances");
        visibility=wgpuDeviceCreateComputePipeline(g_device,&cs);
        wgpuShaderModuleRelease(module);
        params=make_buffer(96,WGPUBufferUsage_Uniform|WGPUBufferUsage_CopyDst);
    }
    template<class Residency>
    bool draw(const Batch& f,Residency& resident,unsigned w,unsigned h,WGPUBuffer g_scratch,
              unsigned at=0,bool overlay=false,bool extension=false,bool deferUI=false){
        clearDisplay();
        if(!g_device || !g_queue || !g_scratch || !w || !h || !f.valid() ||
           uint64_t(w)*h+at>wgpuBufferGetSize(g_scratch)/4)return false;
        init();resize(w,h);
        auto cv=wgpuTextureCreateView(color,nullptr);
        auto dv=wgpuTextureCreateView(depth,nullptr);
        auto flags=f.flags;
        bool filter=flags&(worldLighting|colourBoost|ao|bloom|haze);
        WGPUTextureView filteredView{};
        if(filter){
            if(!filteredColor){
                WGPUTextureDescriptor desc=WGPU_TEXTURE_DESCRIPTOR_INIT;
                desc.size={w,h,1};
                desc.dimension=WGPUTextureDimension_2D;
                desc.format=WGPUTextureFormat_RGBA8Unorm;
                desc.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_TextureBinding;
                filteredColor=wgpuDeviceCreateTexture(g_device,&desc);
            }
            filteredView=wgpuTextureCreateView(filteredColor,nullptr);
        }
        unsigned info[]={w,h,at,overlay?1u:(extension?0u:2u),flags,
                         std::bit_cast<unsigned>(f.scale),std::bit_cast<unsigned>(f.bias),f.hazeTint};
        auto bytes=f.vertices.size()*sizeof(Vtx),images=f.texels.size()*4;
        if(bytes>geometryBytes)geometryMirror.prior.clear();
        reserve(geometry,geometryBytes,bytes,vertexLimit*sizeof(Vtx));
        if(images>atlasBytes)atlasMirror.prior.clear();
        reserve(atlas,atlasBytes,images,wordLimit*4);
        auto& geometryData=f.vertices;
        auto reused=geometryMirror.sync(geometryData,[&](std::size_t first,std::size_t length){
            wgpuQueueWriteBuffer(g_queue,geometry,first*sizeof(Vtx),geometryData.data()+first,length*sizeof(Vtx));
        });
        if(stats){
            static unsigned frames=0;
            static std::uint64_t total=0,saved=0;
            total+=bytes;saved+=reused*sizeof(Vtx);
            if(++frames%300==0)std::fprintf(stderr,"[geometry] bytes=%llu reused=%llu\n",
                (unsigned long long)total,(unsigned long long)saved);
        }
        uploadAtlas(f.texels);
        wgpuQueueWriteBuffer(g_queue,params,0,info,sizeof info);
        wgpuQueueWriteBuffer(g_queue,params,32,f.extension.data(),sizeof f.extension);
        WGPUBindGroupEntry entries[4]={WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT};
        entries[0].buffer=geometry;entries[0].size=bytes;
        entries[1].binding=1;entries[1].buffer=atlas;entries[1].size=images;
        WGPUBindGroupDescriptor bg=WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        // Automatic layouts include the sampled depth view only on receivers.
        bool cast=(flags&gpuShadows) && f.texels.size()>=176 && (f.texels[0]&gpuShadows);
        unsigned side=cast?((f.texels[0]&economy)?512:1024):1;
        if(!sunMap || wgpuTextureGetWidth(sunMap)!=side){
            if(sunMap)wgpuTextureRelease(sunMap);
            WGPUTextureDescriptor desc=WGPU_TEXTURE_DESCRIPTOR_INIT;
            desc.size={side,side,1};
            desc.dimension=WGPUTextureDimension_2D;
            desc.format=WGPUTextureFormat_Depth32Float;
            desc.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_TextureBinding;
            sunMap=wgpuDeviceCreateTexture(g_device,&desc);
        }
        auto sunView=wgpuTextureCreateView(sunMap,nullptr);
        bg.entryCount=2;bg.entries=entries;
        auto overlayGroup=[&](WGPURenderPipeline pipeline){
            bg.layout=wgpuRenderPipelineGetBindGroupLayout(pipeline,0);
            auto layout=bg;
            WGPUBindGroupEntry inputs[5];
            std::copy_n(entries,bg.entryCount,inputs);
            if(pipeline!=casters && pipeline!=skinCasters){
                auto& e=inputs[layout.entryCount++];
                e=WGPU_BIND_GROUP_ENTRY_INIT;e.binding=4;e.textureView=sunView;
            }
            layout.entries=inputs;
            auto group=wgpuDeviceCreateBindGroup(g_device,&layout);
            wgpuBindGroupLayoutRelease(bg.layout);
            return group;
        };
        auto sceneGroup=overlayGroup(pipeline);
        auto shadowGroup=cast?overlayGroup(casters):nullptr;
        WGPUBindGroup skinShadowGroup{},skinGroup{},visibilityGroup{};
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
            skinGroup=overlayGroup(skinned);
            if(cast)skinShadowGroup=overlayGroup(skinCasters);
            bg.entryCount=2;
            if(cull && resident.instanceCount && resident.instanceCount<=65535){
                bg.layout=wgpuComputePipelineGetBindGroupLayout(visibility,0);
                entries[1].buffer=poses;entries[1].size=dynamic;
                visibilityGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
                wgpuBindGroupLayoutRelease(bg.layout);
                entries[1].buffer=atlas;entries[1].size=images;
            }
        }
        auto sceneFX=f.glowStart>f.interfaceStart?overlayGroup(transparent):nullptr;
        auto glowFX=f.panelStart>f.glowStart?overlayGroup(additive):nullptr;
        auto rearGroup=f.foreground>f.panelStart?overlayGroup(panels):nullptr;
        if(deferUI && displayPipeline && f.vertices.size()>f.foreground){
            displayFirst=f.foreground;
            displayCount=unsigned(f.vertices.size())-displayFirst;
            displayGroup=overlayGroup(displayPipeline);
        }
        auto spriteGroup=!displayGroup && f.vertices.size()>f.foreground?overlayGroup(panels):nullptr;
        entries[0]=WGPU_BIND_GROUP_ENTRY_INIT;
        entries[0].textureView=filter?filteredView:cv;
        entries[1].buffer=g_scratch;entries[1].size=WGPU_WHOLE_SIZE;
        entries[2].binding=2;entries[2].buffer=params;entries[2].size=96;
        bg.layout=wgpuComputePipelineGetBindGroupLayout(compose,0);
        bg.entryCount=3;
        auto outputGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
        wgpuBindGroupLayoutRelease(bg.layout);
        WGPUBindGroup filterGroup{};
        if(filter){
            entries[0].textureView=cv;
            entries[1]=WGPU_BIND_GROUP_ENTRY_INIT;entries[1].binding=1;entries[1].textureView=dv;
            bg.layout=wgpuRenderPipelineGetBindGroupLayout(post,0);
            filterGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
            wgpuBindGroupLayoutRelease(bg.layout);
        }
        auto enc=wgpuDeviceCreateCommandEncoder(g_device,nullptr);
        if(visibilityGroup){
            auto c=wgpuCommandEncoderBeginComputePass(enc,nullptr);
            wgpuComputePassEncoderSetPipeline(c,visibility);
            wgpuComputePassEncoderSetBindGroup(c,0,visibilityGroup,0,nullptr);
            wgpuComputePassEncoderDispatchWorkgroups(c,resident.instanceCount,1,1);
            wgpuComputePassEncoderEnd(c);wgpuComputePassEncoderRelease(c);
            wgpuBindGroupRelease(visibilityGroup);
        }
        if(cast){
            WGPURenderPassDepthStencilAttachment z=WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
            z.view=sunView;z.depthClearValue=0;
            z.depthLoadOp=WGPULoadOp_Clear;z.depthStoreOp=WGPUStoreOp_Store;
            WGPURenderPassDescriptor desc=WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            desc.depthStencilAttachment=&z;
            auto pass=wgpuCommandEncoderBeginRenderPass(enc,&desc);
            int bound=-1;
            for(auto& r:resident.draws){
                int skin=r.start!=0;
                if(skin!=bound){
                    wgpuRenderPassEncoderSetPipeline(pass,skin?skinCasters:casters);
                    wgpuRenderPassEncoderSetBindGroup(pass,0,skin?skinShadowGroup:shadowGroup,0,nullptr);
                    bound=skin;
                }
                wgpuRenderPassEncoderDraw(pass,r.count,r.instances,r.first,r.start);
            }
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            wgpuBindGroupRelease(shadowGroup);
            if(skinShadowGroup)wgpuBindGroupRelease(skinShadowGroup);
        }
        wgpuTextureViewRelease(sunView);
        // Snapshot samples before composition, never read neighbouring writes.
        if(overlay)for(unsigned i=0;i<4;i++)
            wgpuCommandEncoderCopyBufferToBuffer(enc,g_scratch,4ull*(at+(h/2)*w+(1+2*i)*w/8),params,16+4*i,4);
        WGPURenderPassColorAttachment ca=WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view=cv;ca.loadOp=WGPULoadOp_Clear;ca.storeOp=WGPUStoreOp_Store;
        ca.clearValue={0,0,0,1};
        WGPURenderPassDepthStencilAttachment da=WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        da.view=dv;da.depthClearValue=0;
        da.depthLoadOp=WGPULoadOp_Clear;da.depthStoreOp=filter?WGPUStoreOp_Store:WGPUStoreOp_Discard;
        WGPURenderPassDescriptor rp=WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rp.colorAttachmentCount=1;rp.colorAttachments=&ca;rp.depthStencilAttachment=&da;
        auto pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
        if(rearGroup){
            wgpuRenderPassEncoderSetPipeline(pass,panels);
            wgpuRenderPassEncoderSetBindGroup(pass,0,rearGroup,0,nullptr);
            wgpuRenderPassEncoderDraw(pass,f.foreground-f.panelStart,1,f.panelStart,0);
            wgpuBindGroupRelease(rearGroup);
        }
        wgpuRenderPassEncoderSetPipeline(pass,pipeline);
        wgpuRenderPassEncoderSetBindGroup(pass,0,sceneGroup,0,nullptr);
        bool skinning=false;
        for(auto& range:resident.draws){
            if(skinning!=bool(range.start)){
                skinning=!skinning;
                wgpuRenderPassEncoderSetPipeline(pass,skinning?skinned:pipeline);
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
        paint(transparent,sceneFX,f.interfaceStart,f.glowStart);
        paint(additive,glowFX,f.glowStart,f.panelStart);
        if(filter){
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            ca.view=filteredView;
            rp.depthStencilAttachment=nullptr;
            pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
            wgpuRenderPassEncoderSetPipeline(pass,post);
            wgpuRenderPassEncoderSetBindGroup(pass,0,filterGroup,0,nullptr);
            wgpuRenderPassEncoderDraw(pass,3,1,0,0);
            wgpuBindGroupRelease(filterGroup);
            wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
            ca.loadOp=WGPULoadOp_Load;
            rp.depthStencilAttachment=&da;
            da.depthStoreOp=WGPUStoreOp_Discard;
            pass=wgpuCommandEncoderBeginRenderPass(enc,&rp);
            wgpuTextureViewRelease(filteredView);
        }
        paint(panels,spriteGroup,f.foreground,unsigned(f.vertices.size()));
        wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
        auto compute=wgpuCommandEncoderBeginComputePass(enc,nullptr);
        wgpuComputePassEncoderSetPipeline(compute,compose);
        wgpuComputePassEncoderSetBindGroup(compute,0,outputGroup,0,nullptr);
        wgpuComputePassEncoderDispatchWorkgroups(compute,(w+7)/8,(h+7)/8,1);
        wgpuComputePassEncoderEnd(compute);wgpuComputePassEncoderRelease(compute);
        auto cmd=wgpuCommandEncoderFinish(enc,nullptr);
        wgpuQueueSubmit(g_queue,1,&cmd);
        wgpuCommandBufferRelease(cmd);wgpuCommandEncoderRelease(enc);
        wgpuBindGroupRelease(sceneGroup);wgpuBindGroupRelease(outputGroup);
        wgpuTextureViewRelease(cv);wgpuTextureViewRelease(dv);
        return true;
    }
};
}
