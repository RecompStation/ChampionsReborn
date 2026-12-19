// Native world rasterizer. The frame owns all vertices and material pixels
// until presentation. Neither the GS setup cache nor VRAM backs a material.
namespace native_frame {
using namespace champions;
using namespace champions::display;
static Frame building,completed;
static MotionHistory history;
static unsigned refresh(){
    static const int requested=std::atoi(os::env("RTA_RENDER_HZ").c_str());
    return requested>60 && g_options.frames_dir.empty() && !g_options.sync_pictures?
           unsigned(std::min(requested,240)):0u;
}
static std::uint64_t now(){
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
static const char* shader=R"WGSL(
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
fn lit(p:Raster)->vec4f {
    let n=cross(dpdx(p.world),dpdy(p.world));
    if((p.image&0x10000000u)==0u || dot(n,n)<1e-14){return p.color;}
    let flags=pixels[0];
    let eye=normalize(triple(5u)-p.world);
    let normal=normalize(n)*select(-1.0,1.0,dot(n,eye)>=0);
    let glossy=(p.image&0x08000000u)!=0u;
    var vis=1.0;
    if((flags&4096u)!=0u && pixels[1]>0u){vis=visibility(lightSpace(p.world));}
    var rgb=p.color.rgb*mix(0.68,1.0,vis);
    if((flags&2048u)!=0u){
        let sun=triple(17u);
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
            let falloff=1-dot(d,d)*scalar(k+3u);
            if(falloff<=0 || dot(d,d)<0.00001){continue;}
            let l=normalize(d);
            let diffuse=max(0.0,dot(normal,l));
            if(diffuse<=0){continue;}
            var spec=0.0;
            if(glossy){spec=0.7*pow(max(0.0,dot(normal,normalize(l+eye))),24);}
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
    return vec4f(clamp(rgb,vec3f(0),vec3f(255.0/128.0)),p.color.a);
}
fn filtered(p:Raster) -> vec4f {
    let base=p.image&0x00ffffffu;
    let header=pixels[base];
    let dims=vec2u(header&65535u,header>>16u);
    let xy=clamp(p.uv,vec2f(0),vec2f(1))*vec2f(dims)-vec2f(0.5);
    let a=vec2i(floor(xy));
    var f=fract(xy);
    // Sharpen only magnified type. Preserve normal bilinear filtering at
    // one-to-one resolution and when shrinking the interface.
    let footprint=max(fwidth(xy),vec2f(0.5));
    if((p.image&0x20000000u)!=0u){
        f=clamp((f-0.5)/min(footprint,vec2f(1))+0.5,vec2f(0),vec2f(1));
    }
    let ab=mix(fetch(p.image,dims,a),fetch(p.image,dims,a+vec2i(1,0)),f.x);
    let cd=mix(fetch(p.image,dims,a+vec2i(0,1)),fetch(p.image,dims,a+vec2i(1,1)),f.x);
    let result=mix(ab,cd,f.y)*lit(p);
    if ((p.image&0x22000000u)==0x22000000u) {
        return vec4f(result.rgb,min(1.0,result.a*1.45));
    }
    return result;
}
@fragment fn fs(p:Raster) -> @location(0) vec4f {
    let color=filtered(p);
    if ((p.image&0x80000000u)!=0u && color.a<select(0.49,0.25,(p.image&0x40000000u)!=0u)) { discard; }
    return vec4f(color.rgb,1);
}
@fragment fn sprite(p:Raster) -> @location(0) vec4f {
    let color=clamp(filtered(p),vec4f(0),vec4f(1));
    if ((p.image&0x80000000u)!=0u) {
        if (color.a>=0.49 || color.a<=0.001) { discard; }
        return vec4f(color.rgb,color.a*(255.0/128.0));
    }
    return color;
}
struct Status { hp:f32, mp:f32, level:u32, activeSlot:u32 }
struct Output {
    width:u32, height:u32, start:u32, overlay:u32, samples:vec4u,
    players: array<Status,4>
}
// A small native status panel in each occupied corner. Layout is in
// logical pixels independent of the device scale and PAL field height.
fn hud(pos:vec2u, base:vec4f) -> vec4f {
    let uv=(vec2f(pos)+0.5)/vec2f(f32(outputInfo.width),f32(outputInfo.height));
    let right=uv.x>=0.5;
    let bottom=uv.y>=0.5;
    let player=outputInfo.players[select(0u,1u,right)+select(0u,2u,bottom)];
    if(player.activeSlot==0u){return base;}
    let corner=select(uv,vec2f(1)-uv,vec2<bool>(right,bottom))*vec2f(640,448);
    let p=vec2f(corner.x-14,select(corner.y-14,38-corner.y,bottom));
    if(any(p<vec2f(0)) || p.x>=140 || p.y>=24){return base;}
    let gold=vec4f(0.73,0.6,0.36,1);
    if(p.x<1 || p.y<1 || p.x>=139 || p.y>=23){return gold;}
    let back=mix(base,vec4f(0.06,0.04,0.03,1),0.9);
    if(p.x>=117){
        let digits=array<u32,10>(0x7b6fu,0x2492u,0x73e7u,0x73cfu,0x5bc9u,0x79cfu,0x79efu,0x7249u,0x7befu,0x7bcfu);
        let x=u32(select(p.x-119,137-p.x,right)/2);
        let y=u32((p.y-7)/2);
        let value=select(player.level/10u,player.level%10u,x>=4u);
        if(p.x>=119 && p.x<137 && p.y>=7 && y<5u && x<7u && x!=3u && value<10u && (x>=4u || value>0u)){
            if((digits[value] & (1u<<(14u-y*3u-(x%4u))))!=0u){return gold;}
        }
        return back;
    }
    if(p.x<4 || p.x>=116 || p.y<4 || p.y>=20 || abs(p.y-12)<1){return back;}
    let life=p.y<12;
    let filled=(p.x-4)/112 < select(player.mp,player.hp,life);
    let col=select(vec3f(0.22,0.56,0.87),vec3f(0.86,0.27,0.09),life);
    return vec4f(col*select(0.22,1.0,filled)*(1.2-fract((p.y-4)/9)*0.45),1);
}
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
fn bright(rgb:vec3f) -> vec3f {
    return rgb*smoothstep(0.63,0.97,max(rgb.x,max(rgb.y,rgb.z)));
}
@fragment fn atmosphere(@builtin(position) pos:vec4f) -> @location(0) vec4f {
    let p=vec2i(pos.xy);
    let bits=outputInfo.samples.x;
    let z=textureLoad(worldDepth,p,0);
    let size=max(1,i32(outputInfo.width/640u));
    let directions=array<vec2i,4>(vec2i(1,0),vec2i(0,1),vec2i(1,1),vec2i(1,-1));
    let taps=select(4u,2u,(bits&32768u)!=0u);
    var rgb=textureLoad(colorTarget,p,0).rgb;
    var glow=vec3f(0);
    var darkness=0.0;
    for(var i=0u;i<taps;i++){
        let d=directions[i]*size;
        if((bits&64u)!=0u && z>0){
            let a=textureLoad(worldDepth,bounded(p+d*3),0)-z;
            let b=textureLoad(worldDepth,bounded(p-d*3),0)-z;
            let r=max(0.0001,z*0.07);
            darkness+=clamp((a+b)/r,0.0,1.0)*(1.0-smoothstep(r*2,r*5,max(abs(a),abs(b))));
        }
        if((bits&128u)!=0u){
            glow+=bright(textureLoad(colorTarget,bounded(p+d*2),0).rgb);
            glow+=bright(textureLoad(colorTarget,bounded(p-d*2),0).rgb);
            glow+=0.5*bright(textureLoad(colorTarget,bounded(p+d*5),0).rgb);
            glow+=0.5*bright(textureLoad(colorTarget,bounded(p-d*5),0).rgb);
        }
    }
    rgb=rgb*(1.0-darkness*(0.35/f32(taps)))+glow*(0.065/f32(taps));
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
    Residency resident;
    WGPUBuffer points{},poses{};
    std::size_t pointCapacity{},poseCapacity{};
    WGPURenderPipeline skinned{},pipeline{},panels{},transparent{},additive{},post{};
    WGPUComputePipeline compose{},visibility{};
    WGPUBuffer geometry{},atlas{},params{};
    WGPUTexture color{},depth{},filteredColor{};
    unsigned width{},height{};
    std::size_t geometryBytes{},atlasBytes{};
    PageMirror atlasMirror;
    champions::display::BufferMirror<Vtx> geometryMirror;
    void uploadAtlas(const std::vector<unsigned>& words){
        auto same=atlasMirror.sync(words,[&](std::size_t first,std::size_t count){
            wgpuQueueWriteBuffer(g_queue,atlas,4*first,words.data()+first,4*count);
        });
        static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
        if(stats){
            static unsigned frames=0;
            static std::uint64_t requested=0,reused=0;
            requested+=4*words.size();reused+=4*same;
            if(++frames%100==0)std::fprintf(stderr,"[native-upload] frames=%u requested=%llu reused=%llu capacity=%zu\n",
                frames,(unsigned long long)requested,(unsigned long long)reused,geometryBytes+atlasBytes);
        }
    }
    static void reserve(WGPUBuffer& buffer,std::size_t& capacity,std::size_t bytes,std::size_t limit){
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
        source.code=view(shader);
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
        ds.depthCompare=WGPUCompareFunction_GreaterEqual;
        ds.depthWriteEnabled=WGPUOptionalBool_True;
        WGPURenderPipelineDescriptor desc=WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        desc.vertex.module=module;desc.vertex.entryPoint=view("vs");
        desc.fragment=&fs;desc.depthStencil=&ds;
        desc.primitive.topology=WGPUPrimitiveTopology_TriangleList;
        desc.primitive.cullMode=WGPUCullMode_None;
        pipeline=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        desc.vertex.entryPoint=view("skin");
        skinned=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        desc.vertex.entryPoint=view("vs");
        WGPUBlendState alpha=WGPU_BLEND_STATE_INIT;
        alpha.color.srcFactor=WGPUBlendFactor_SrcAlpha;
        alpha.color.dstFactor=WGPUBlendFactor_OneMinusSrcAlpha;
        alpha.alpha.srcFactor=WGPUBlendFactor_One;
        alpha.alpha.dstFactor=WGPUBlendFactor_OneMinusSrcAlpha;
        target.blend=&alpha;
        fs.entryPoint=view("sprite");
        ds.depthCompare=WGPUCompareFunction_Always;
        ds.depthWriteEnabled=WGPUOptionalBool_False;
        panels=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        ds.depthCompare=WGPUCompareFunction_GreaterEqual;
        transparent=wgpuDeviceCreateRenderPipeline(g_device,&desc);
        alpha.color.dstFactor=WGPUBlendFactor_One;
        additive=wgpuDeviceCreateRenderPipeline(g_device,&desc);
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
    void draw(const Frame& f,unsigned w,unsigned h,unsigned at,bool overlay){
        init();resize(w,h);
        auto cv=wgpuTextureCreateView(color,nullptr);
        auto dv=wgpuTextureCreateView(depth,nullptr);
        auto flags=visual::flags();
        bool filter=f.direct && f.world && (flags&visual::post);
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
        unsigned info[]={w,h,at,overlay?1u:(f.sprites?2u:0u),flags,
                         std::bit_cast<unsigned>(f.scale),std::bit_cast<unsigned>(f.bias),f.hazeTint};
        auto bytes=f.vertices.size()*sizeof(Vtx),images=f.texels.size()*4;
        if(bytes>geometryBytes)geometryMirror.prior.clear();
        reserve(geometry,geometryBytes,bytes,vertexLimit*sizeof(Vtx));
        if(images>atlasBytes)atlasMirror.prior.clear();
        reserve(atlas,atlasBytes,images,wordLimit*4);
        auto& geometryData=history.sample(f);
        auto reused=geometryMirror.sync(geometryData,[&](std::size_t first,std::size_t length){
            wgpuQueueWriteBuffer(g_queue,geometry,first*sizeof(Vtx),geometryData.data()+first,length*sizeof(Vtx));
        });
        static const bool traceGeometry=os::env("RTA_ENGINE_STATS")=="1";
        if(traceGeometry){
            static unsigned frames=0;
            static std::uint64_t total=0,saved=0;
            total+=bytes;saved+=reused*sizeof(Vtx);
            if(++frames%300==0)std::fprintf(stderr,"[geometry] bytes=%llu reused=%llu\n",
                (unsigned long long)total,(unsigned long long)saved);
        }
        uploadAtlas(f.texels);
        wgpuQueueWriteBuffer(g_queue,params,0,info,sizeof info);
        wgpuQueueWriteBuffer(g_queue,params,32,f.status,sizeof f.status);
        WGPUBindGroupEntry entries[4]={WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT};
        entries[0].buffer=geometry;entries[0].size=bytes;
        entries[1].binding=1;entries[1].buffer=atlas;entries[1].size=images;
        WGPUBindGroupDescriptor bg=WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bg.layout=wgpuRenderPipelineGetBindGroupLayout(pipeline,0);
        bg.entryCount=2;bg.entries=entries;
        auto sceneGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
        wgpuBindGroupLayoutRelease(bg.layout);
        auto overlayGroup=[&](WGPURenderPipeline pipeline){
            bg.layout=wgpuRenderPipelineGetBindGroupLayout(pipeline,0);
            auto group=wgpuDeviceCreateBindGroup(g_device,&bg);
            wgpuBindGroupLayoutRelease(bg.layout);
            return group;
        };
        unsigned stop=(f.sprites || !f.edges.empty())?f.interfaceStart:unsigned(f.vertices.size());
        static const SceneQueue empty;
        resident.plan(history.fraction<1?empty:f.queue,stop,f.w,f.h);
        WGPUBindGroup skinGroup{},visibilityGroup{};
        if(!resident.data.empty()){
            auto size=resident.stream.size()*sizeof(Residency::Vertex);
            auto dynamic=resident.data.size()*sizeof(Residency::Word);
            if(size>pointCapacity)resident.uploaded=0;
            reserve(points,pointCapacity,size,64u<<20);
            reserve(poses,poseCapacity,dynamic,64u<<20);
            if(size>resident.uploaded)
                wgpuQueueWriteBuffer(g_queue,points,resident.uploaded,
                    reinterpret_cast<const unsigned char*>(resident.stream.data())+resident.uploaded,size-resident.uploaded);
            static const bool log=os::env("RTA_ENGINE_STATS")=="1";
            static unsigned seen=0;
            if(log && (seen++%100==0 || seen==2)){
                unsigned groups=0;
                for(auto& d:resident.draws)groups+=d.start!=0;
                std::fprintf(stderr,"[resident] meshes=%zu groups=%u uploaded=%zu total=%zu poses=%zu\n",
                    f.queue.elements.size(),groups,size-resident.uploaded,size,dynamic);
            }
            resident.uploaded=unsigned(size);
            wgpuQueueWriteBuffer(g_queue,poses,0,resident.data.data(),dynamic);
            entries[2].binding=2;entries[2].buffer=points;entries[2].size=size;
            entries[3].binding=3;entries[3].buffer=poses;entries[3].size=dynamic;
            bg.entryCount=4;
            skinGroup=overlayGroup(skinned);
            bg.entryCount=2;
            static const bool cull=os::env("RTA_GPU_CULL")!="0";
            if(cull && resident.instanceCount && resident.instanceCount<=65535){
                bg.layout=wgpuComputePipelineGetBindGroupLayout(visibility,0);
                entries[1].buffer=poses;entries[1].size=dynamic;
                visibilityGroup=wgpuDeviceCreateBindGroup(g_device,&bg);
                wgpuBindGroupLayoutRelease(bg.layout);
                entries[1].buffer=atlas;entries[1].size=images;
            }
        }
        auto sceneFX=(f.sprites || !f.edges.empty()) && f.glowStart>f.interfaceStart?overlayGroup(transparent):nullptr;
        auto glowFX=f.sprites && f.panelStart>f.glowStart?overlayGroup(additive):nullptr;
        auto rearGroup=f.sprites && f.foreground>f.panelStart?overlayGroup(panels):nullptr;
        auto spriteGroup=f.sprites && f.vertices.size()>f.foreground?overlayGroup(panels):nullptr;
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
    }
};
static Device device;
}
