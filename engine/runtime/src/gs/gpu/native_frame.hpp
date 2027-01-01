// Native world rasterizer. The frame owns all vertices and material pixels
// until presentation. Neither the GS setup cache nor VRAM backs a material.
namespace native_frame {
using namespace champions;
using namespace champions::display;
static Frame building,completed;
static std::uint64_t serial{};
static MotionHistory history;
static unsigned refresh(){
    static const int requested=std::atoi(os::env("RTA_RENDER_HZ").c_str());
    if(!g_options.frames_dir.empty() || g_options.sync_pictures)return 0;
    if(requested==-1)return engine::presentation::Clock::uncapped;
    return requested>60?unsigned(std::min(requested,240)):0u;
}
static std::uint64_t now(){
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
static constexpr auto statusShader=R"WGSL(
struct Status { hp:f32, mp:f32, level:u32, activeSlot:u32 }
struct Output {
    width:u32, height:u32, start:u32, overlay:u32, samples:vec4u,
    players: array<Status,4>, gain:f32, tone:u32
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
)WGSL";
static engine::render::gpu::Device device;
static Residency resident;
static void configureDevice(){
    device.g_device=g_device;
    device.g_queue=g_queue;
    device.output=statusShader;
    device.displayFormat=g_surface_format;
}
static void draw(const Frame& f,unsigned w,unsigned h,unsigned at,bool overlay,bool window,bool inventoryUI){
    configureDevice();
    static const bool profile=os::env("RTA_PASS_PROFILE")=="1";
    static const bool trace=os::env("RTA_PACING_TRACE")=="1";
    if(profile && g_timestamps && !device.timestampNs)device.timestampNs=wgpuQueueGetTimestampPeriod(g_queue);
    const auto before=profile?now():0;
    device.stats=os::env("RTA_ENGINE_STATS")=="1";
    device.cull=os::env("RTA_GPU_CULL")!="0";
    unsigned end=unsigned(f.vertices.size());
    bool layers=f.sprites || !f.edges.empty();
    engine::render::gpu::Batch batch{history.sample(f),f.texels,
        layers?f.interfaceStart:end,layers?f.glowStart:end,
        f.sprites?f.panelStart:end,f.sprites?f.foreground:end,
        f.direct && f.world?visual::flags():0u,f.scale,f.bias,f.hazeTint};
    batch.backgroundRGB=f.backgroundRGB;
    batch.presentationGain=f.presentationGain;
    batch.tone=visual::tone();
    static const bool compact=os::env("RTA_VK_GEOMETRY")!="0";
    device.compactVertices=compact && visual::activeApi.load()==visual::vulkan;
    static const bool reuse=os::env("RTA_VK_ATLAS_REUSE")!="0";
    if(reuse && visual::activeApi.load()==visual::vulkan)batch.offsets=&f.offsets;
    // Use the snapshot's lighting mode even if the menu changed mid-frame.
    if(!f.gpuLight)batch.flags&=~unsigned(engine::render::gpu::reflection|engine::render::gpu::water|engine::render::gpu::dynamicLight);
    batch.flags&=~unsigned(engine::render::gpu::gpuShadows);
    if(f.gpuLight && !f.texels.empty())batch.flags|=f.texels[0]&engine::render::gpu::gpuShadows;
    static_assert(sizeof f.status==sizeof batch.extension);
    std::memcpy(batch.extension.data(),f.status,sizeof f.status);
    resident.plan(f.queue,batch.interfaceStart,f.w,f.h,history.fraction<1,batch.vertices,visual::geometryLevel());
    if(device.stats && resident.addedVertices && f.tick%25==0)
        std::fprintf(stderr,"[geometry] tick=%llu extra=%u\n",(unsigned long long)f.tick,resident.addedVertices);
    const auto planned=profile?now():0;
    // Empty widget lists are intentional during direct-mode camera transitions.
    bool submitted=device.draw(batch,resident,w,h,g_scratch,at,overlay,!f.direct && !f.sprites,
                window && f.direct && !overlay && (visual::uiQuality(visual::flags()) || (visual::flags()&(visual::scalable|visual::uiPack))),serial,inventoryUI);
    if(profile)std::fprintf(stderr,"[cpu-scene] %llu %llu %zu %zu %u %u\n",
        (unsigned long long)(planned-before),(unsigned long long)(now()-planned),
        batch.vertices.size(),resident.draws.size(),w,h);
    if(trace && submitted && window)std::fprintf(stderr,"[scene-sample] %u %llu %.8f %u\n",
        unsigned(f.epoch),(unsigned long long)f.tick,history.fraction,unsigned(history.rate));
}
}
