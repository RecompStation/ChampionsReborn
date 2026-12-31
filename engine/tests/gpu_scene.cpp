// Headless integration test. Only engine headers and wgpu-native are required.
#include "engine/gpu.hpp"
#include "engine/presentation.hpp"
#include "engine/submission.hpp"
#include <webgpu/wgpu.h>
#include <atomic>
#include <fstream>
#include <stdexcept>
using namespace engine::render;
namespace gpu=engine::render::gpu;
struct Normal {float x,y,z;};
using Types=gpu::Streams<Normal>;
using Vertex=Types::Influence;
using Mesh=Types::Geometry;
using Packet=gpu::Prepared<Normal>;
constexpr unsigned W=256,H=144,bytes=W*H*4;
using ImageData=std::vector<Pixel>;
static void check(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
struct Host {
    WGPUInstance instance=wgpuCreateInstance(nullptr);
    WGPUAdapter adapter{};
    WGPUDevice device{};
    WGPUQueue queue{};
    WGPUBuffer target{},readback{};
    Host(){
        std::atomic<bool> done{};
        auto wait=[&]{while(!done.load())wgpuInstanceProcessEvents(instance);done=false;};
        WGPURequestAdapterCallbackInfo a=WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
        a.mode=WGPUCallbackMode_AllowSpontaneous;
        a.userdata1=&adapter;a.userdata2=&done;
        a.callback=[](WGPURequestAdapterStatus,WGPUAdapter value,WGPUStringView,void* p,void* flag){
            *static_cast<WGPUAdapter*>(p)=value;*static_cast<std::atomic<bool>*>(flag)=true;
        };
        WGPURequestAdapterOptions options=WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
#ifdef _WIN32
        options.backendType=WGPUBackendType_D3D12;
#endif
        wgpuInstanceRequestAdapter(instance,&options,a);
        wait();check(adapter,"no adapter");
        WGPURequestDeviceCallbackInfo d=WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
        d.mode=WGPUCallbackMode_AllowSpontaneous;d.userdata1=&device;d.userdata2=&done;
        d.callback=[](WGPURequestDeviceStatus,WGPUDevice value,WGPUStringView,void* p,void* flag){
            *static_cast<WGPUDevice*>(p)=value;*static_cast<std::atomic<bool>*>(flag)=true;
        };
        WGPUDeviceDescriptor desc=WGPU_DEVICE_DESCRIPTOR_INIT;
        wgpuAdapterRequestDevice(adapter,&desc,d);wait();check(device,"no device");
        queue=wgpuDeviceGetQueue(device);
        WGPUBufferDescriptor b=WGPU_BUFFER_DESCRIPTOR_INIT;
        b.size=bytes;b.usage=WGPUBufferUsage_Storage|WGPUBufferUsage_CopySrc|WGPUBufferUsage_CopyDst;
        target=wgpuDeviceCreateBuffer(device,&b);
        b.usage=WGPUBufferUsage_MapRead|WGPUBufferUsage_CopyDst;
        readback=wgpuDeviceCreateBuffer(device,&b);
    }
    ImageData read(){
        auto enc=wgpuDeviceCreateCommandEncoder(device,nullptr);
        wgpuCommandEncoderCopyBufferToBuffer(enc,target,0,readback,0,bytes);
        auto cmd=wgpuCommandEncoderFinish(enc,nullptr);
        wgpuQueueSubmit(queue,1,&cmd);
        wgpuCommandBufferRelease(cmd);wgpuCommandEncoderRelease(enc);
        WGPUBufferMapCallbackInfo cb=WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        cb.mode=WGPUCallbackMode_AllowProcessEvents;
        bool ok=false;cb.userdata1=&ok;
        cb.callback=[](WGPUMapAsyncStatus s,WGPUStringView,void* p,void*){
            *static_cast<bool*>(p)=s==WGPUMapAsyncStatus_Success;
        };
        wgpuBufferMapAsync(readback,WGPUMapMode_Read,0,bytes,cb);
        wgpuDevicePoll(device,true,nullptr);
        check(ok,"map");
        ImageData image(W*H);
        std::memcpy(image.data(),wgpuBufferGetConstMappedRange(readback,0,bytes),bytes);
        wgpuBufferUnmap(readback);
        return image;
    }
    ~Host(){
        wgpuBufferRelease(readback);wgpuBufferRelease(target);wgpuQueueRelease(queue);
        wgpuDeviceRelease(device);wgpuAdapterRelease(adapter);wgpuInstanceRelease(instance);
    }
};
static Matrix place(float x,float y,float z,float width,float height){
    return {width,0,0,0,0,height,0,0,0,0,1,.01f,x,y,z,1};
}
static std::shared_ptr<const Mesh> quad(float width=1){
    Mesh m;
    for(unsigned i:{0u,1u,3u,2u}){
        float u=i&1,v=i>>1;
        m.points.push_back({{u-.5f,v-.5f,0,1},0,1,{0,0,1}});
        m.texels.push_back({u*width,v});
    }
    m.indices={0,1,2,0,2,3};
    check(m.seal([](ContentKey& k,const Vertex& v){for(float c:v.point)k.scalar(c);}),"mesh");
    return std::make_shared<const Mesh>(std::move(m));
}
static unsigned delta(const ImageData& a,const ImageData& b){
    unsigned n=0;for(unsigned i=0;i<a.size();i++)n+=a[i]!=b[i];return n;
}
int main(int argc,char** argv){
    std::setvbuf(stdout,nullptr,_IONBF,0);
    // A non-square chain stops before either dimension becomes zero.
    std::vector<unsigned> atlas{0,4|(2<<16),0,0x40404040,0,0,0,0x40404040,0,0};
    gpu::terrainMips(atlas,1);
    check(atlas.size()==12 && atlas[10]==0x20202020 && !atlas[11] &&
          (atlas[1]&0x80000000u),"mip packing");
    Host host;
    gpu::Device renderer;
    renderer.displayFormat=WGPUTextureFormat_RGBA8Unorm;
    renderer.g_device=host.device;renderer.g_queue=host.queue;
    Types::Residency cache;
    auto render=[&](const Packet& packet){
        auto batch=packet.plan(cache);
        check(renderer.draw(batch,cache,W,H,host.target),"draw");
        return host.read();
    };
    Scene scene;
    auto mesh=quad();
    std::weak_ptr<const Mesh> lease=mesh;
    using Layer=gpu::Layer;
    std::vector<Scene::Submission<Vertex>> items;
    std::vector<Material> materials;
    std::vector<gpu::Surface> surfaces;
    std::vector<Pixel> pixels;
    auto add=[&](Matrix m,Pixel pixel,gpu::Surface s={},Handle parent={}){
        auto h=scene.spawn(parent);
        check(scene.transform(h,m),"transform");
        unsigned id=unsigned(items.size());
        items.push_back({h,mesh,id});surfaces.push_back(s);
        materials.push_back({id,1,1,s.mask});pixels.push_back(pixel);
        return h;
    };
    // Submit deliberately out of pass order. Green is behind the red mask.
    add(place(0,.8f,.01f,.5f,.16f),{255,240,40,255},{Layer::foreground});
    add(place(.5f,0,.45f,1,.8f),{0,0,100,128},{Layer::glow});
    add(place(0,0,.5f,1.8f,.8f),{200,0,0,128},{Layer::translucent});
    add(place(-.6f,0,.8f,.6f,.8f),{240,40,0,255},{Layer::surface,true});
    items.back().mesh=quad(2);
    add(place(0,0,.2f,2,1.1f),{0,160,0,255});
    add(place(0,0,.1f,2,1.1f),{255,255,255,255});
    add(place(0,-.8f,.7f,1.9f,.32f),{135,135,135,255},{Layer::surface,false,true,true});
    // A second blend behind the first still contributes, in submission order.
    add(place(.25f,.22f,.35f,.18f,.12f),{0,160,0,128},{Layer::translucent});
    // Bright additive geometry behind the opaque base must be rejected.
    add(place(.4f,0,.1f,.3f,.2f),{255,255,255,255},{Layer::glow});
    // Inverse cutouts keep alpha 126, reject 127, and write depth ahead of blends.
    add(place(-.1f,0,.85f,.1f,.12f),{10,30,180,126},{Layer::surface,true,false,false,true});
    add(place(.1f,0,.85f,.1f,.12f),{10,30,180,127},{Layer::surface,true,false,false,true});
    auto actor=add(identity,{40,80,255,255});
    auto gear=add(identity,{240,200,20,255},{},actor);
    auto animate=[&](float x){
        for(auto h:{actor,gear}){
            auto p=std::make_shared<EvaluatedPose>();p->count=1;
            auto m=h==actor?place(x,.78f,.6f,.16f,.34f):place(x+.12f,.8f,.8f,.08f,.22f);
            std::copy(m.begin(),m.end(),p->bones[0]);
            check(scene.evaluate(h,p),"pose");
        }
    };
    animate(-.7f);
    gpu::Lighting l;
    l.scale=65535*7;l.right={1,0,0};l.down={0,1,0};l.forward={0,0,1};
    l.sun={0,0,-1};l.side=32;l.x={1,0,0};l.y={0,1,0};l.z={0,0,1};
    l.samples.resize(32*32);
    for(unsigned i=0;i<l.samples.size();i++)l.samples[i].depth=i%32<16?18.f:0.f;
    l.points.push_back({{5,8,4},{100,0,0},10});
    Matrix camera=identity;
    auto prepare=[&](unsigned flags=0){
        auto snap=scene.freeze<Vertex>(items,camera);
        check(bool(snap),"freeze");
        std::vector<Image> images;
        for(auto& p:pixels)images.push_back({1,1,{&p,1}});
        std::array<Pixel,64> relief;
        for(unsigned i=0;i<64;i++){
            auto l=static_cast<unsigned char>(70+18*(i%8));
            relief[i]={l,l,l,255};
        }
        if(materials[0].width==8){
            for(unsigned i=0;i<64;i++)
                relief[i]=(i%8==i/8 || i%8==3)?Pixel{255,255,255,255}:Pixel{0,0,0,0};
            images[0]={8,8,relief};
        }
        if(materials[6].width==8)images[6]={8,8,relief};
        Pixel mask[]={{240,40,0,255},{0,0,0,0}};
        images[3]={2,1,mask};materials[3].width=2;
        auto packet=Packet::compile(*snap,{1,materials,images},surfaces,l,flags);
        check(bool(packet),"prepare");
        return packet;
    };
    // Same silhouette, two triangles. Split normals must stay split, and
    // changing the palette must rotate the highlights without moving the quad.
    {
        unsigned id=unsigned(items.size()-2);
        surfaces[id].lit=true;
        auto sample=[&](Normal a,Normal b,float forward=0.01f){
            auto shape=std::make_shared<Mesh>(*mesh);
            shape->points.clear();shape->texels.clear();
            for(unsigned j=0;j<6;j++){
                auto i=mesh->indices[j];
                auto v=mesh->points[i];
                v.normal=j<3?a:b;
                shape->points.push_back(v);
                shape->texels.push_back(mesh->texels[i]);
                shape->indices[j]=j;
            }
            items[id].mesh=shape;
            auto pose=std::make_shared<EvaluatedPose>();pose->count=1;
            auto m=place(-.7f,.78f,.6f,.16f,.34f);
            m[11]=forward;
            std::copy(m.begin(),m.end(),pose->bones[0]);
            check(scene.evaluate(actor,pose),"normal pose");
            auto frame=prepare(gpu::dynamicLight);
            auto expected=render(*frame);
            auto sampled=frame->plan(cache,true);
            check(renderer.draw(sampled,cache,W,H,host.target),"sampled lighting");
            check(expected==host.read(),"sampled positions retain skinned normals");
            return expected;
        };
        Normal front{0,0,-1},side{1,0,0};
        auto smooth=sample(front,front);
        auto split=sample(front,side);
        auto turned=sample(front,front,-.01f);
        check(delta(smooth,split)>30 && delta(split,turned)>30,"authored normal splits and pose");
        // World lighting estimates terrain slopes from depth. A smooth
        // skinned surface must not acquire a second, flat lighting term.
        for(unsigned extra:{0u,unsigned(gpu::reflection)}){
            auto a=render(*prepare(gpu::dynamicLight|extra));
            auto b=render(*prepare(gpu::dynamicLight|gpu::worldLighting|extra));
            check(a[16*W+38]==b[16*W+38] && b[16*W+38][3]==255,"smooth skin avoids depth relief");
            check(delta(a,b)>100,"terrain retains depth relief");
        }
        check(sample({},{})==smooth,"geometric normal fallback");
        // Two triangles with duplicate UV corners share just the diagonal.
        // The edge mask must reject the four open edges and hard splits.
        auto curved=std::make_shared<Mesh>(*items[id].mesh);
        for(unsigned i=0;i<6;i++){
            auto& v=curved->points[i];
            // A grazing view permits curvature. Front-facing trim is protected.
            v.normal={v.point[0]*.8f,1.f,-.18f};
            if(i>=3)curved->texels[i].u+=1;
        }
        items[id].mesh=curved;
        auto pose=std::make_shared<EvaluatedPose>();pose->count=1;
        auto m=place(-.5f,0,.95f,.75f,.8f);
        m[11]=.6f;
        std::copy(m.begin(),m.end(),pose->bones[0]);
        check(scene.evaluate(actor,pose),"PN pose");
        auto patch=prepare(gpu::dynamicLight);
        auto linear=render(*patch);
        for(unsigned level=1;level<=3;level++){
            auto batch=patch->plan(cache,false,level);
            check(cache.addedVertices==6*((level+1)*(level+1)-1),"PN rate");
            auto desc=cache.data[cache.records.front()[0]];
            check(cache.data[desc[1]][0]==12,"PN split UV and boundary mask");
            check(renderer.draw(batch,cache,W,H,host.target),"PN draw");
            auto image=host.read();
            check(delta(image,linear)>10,"PN bends geometry");
            auto interpolated=patch->plan(cache,true,level);
            check(renderer.draw(interpolated,cache,W,H,host.target) && image==host.read(),"PN sampled pose");
        }
        auto crease=std::make_shared<Mesh>(*curved);
        crease->points[3].normal=side;
        items[id].mesh=crease;
        prepare()->plan(cache,false,3);
        check(!cache.addedVertices,"PN hard split");
        items[id].mesh=curved;
        animate(-.7f);
        prepare()->plan(cache,false,3);
        check(cache.addedVertices==18,"PN adaptive rate");
        items[id].mesh=mesh;surfaces[id].lit=false;
        animate(-.7f);
    }
    // A shallow depth step should darken only the receiving surface.
    add(place(.65f,.15f,.21f,.18f,.2f),{0,160,0,255});
    auto flat=render(*prepare());
    {
        auto sceneFrame=prepare();
        auto batch=sceneFrame->plan(cache);
        batch.presentationGain=0.5f;
        check(renderer.draw(batch,cache,W,H,host.target),"fade draw");
        auto faded=host.read();
        for(unsigned i=0;i<flat.size();++i){
            for(unsigned c=0;c<3;++c)
                check(std::abs(2*int(faded[i][c])-int(flat[i][c]))<=1,"fade RGB");
            check(faded[i][3]==flat[i][3],"fade preserves alpha");
        }
        check(render(*sceneFrame)==flat,"fade reset");
        batch.presentationGain=1;
        for(int i=0;i<2;++i){
            check(renderer.draw(batch,cache,W,H,host.target,0,true),"overlay draw");
            check(!renderer.lastParams[0],"overlay copy invalidates uniform mirror");
        }
        check(render(*sceneFrame)==flat && renderer.lastParams[0]==W,"uniform restore");
    }
    {
        // Read back the exact vertex stream, including signed zero, partial
        // blocks and unchanged regions across packed and direct uploads.
        gpu::Device packed;
        packed.g_device=host.device;packed.g_queue=host.queue;
        packed.compactVertices=true;
        Types::Residency local;
        auto packet=prepare();
        auto b=packet->plan(local);
        // Make the mirror comparison large enough to run concurrently with
        // compact vertex transfers. Keep the sampled material unchanged.
        auto atlas=b.texels;
        atlas.resize(3u<<20);
        std::vector<gpu::Vtx> points(32769,b.vertices.front());
        for(unsigned i=0;i<points.size();++i){
            points[i].x=10.f+float(i%17);
            points[i].u=i%2?0.f:-0.f;
        }
        packed.reserve(packed.geometry,packed.geometryBytes,4<<20,gpu::vertexLimit*sizeof(gpu::Vtx),true);
        auto verify=[&](){
            auto n=unsigned(points.size());
            gpu::Batch batch{points,atlas,n,n,n,n};
            check(packed.draw(batch,local,W,H,host.target),"geometry draw");
            check(packed.atlasMirror.prior==atlas,"atlas during geometry transfer");
            auto size=n*sizeof(gpu::Vtx);
            for(std::size_t offset=0;offset<size;offset+=bytes){
                auto count=std::min<std::size_t>(bytes,size-offset);
                auto enc=wgpuDeviceCreateCommandEncoder(host.device,nullptr);
                wgpuCommandEncoderCopyBufferToBuffer(enc,packed.geometry,offset,host.target,0,count);
                auto cmd=wgpuCommandEncoderFinish(enc,nullptr);
                wgpuQueueSubmit(host.queue,1,&cmd);
                wgpuCommandBufferRelease(cmd);wgpuCommandEncoderRelease(enc);
                auto data=host.read();
                check(!std::memcmp(data.data(),points.data()+offset/sizeof(gpu::Vtx),count),"geometry bytes");
            }
        };
        verify();check(packed.unpack!=nullptr,"packed pipeline");verify();
        points[0].x=12;points[8193].u=-0.f;points.back().color^=255;
        atlas[1u<<20]^=1;atlas.back()^=255;
        verify();
        points.resize(33);verify();
        points.resize(49155,points.front());verify();
        for(unsigned i=0;i<points.size();++i){
            points[i].x=float(i+10);points[i].u=float(i+1);
        }
        verify();
        points.back().u=0;verify();
        packed.compactVertices=false;points[100].y=12;verify();
        packed.compactVertices=true;points[800].x=20;verify();
        // The first block's previous compact patch must not be replayed
        // after a direct write there and a compact update in a different block.
        packed.compactVertices=false;points[800].x=42;verify();
        packed.compactVertices=true;points[8193].y=17;verify();
    }
    auto colorView=renderer.views[0],depthView=renderer.views[1];
    check(colorView && depthView && flat==render(*prepare()),"repeat frame");
    check(renderer.views[0]==colorView && renderer.views[1]==depthView,"stable views");
    {
        // Two sections swap positions. Upload the gap and verify the
        // copied words on the device, even when the previous source
        // overlaps a destination. Repeat with a stale key and new bytes.
        auto packet=prepare();
        auto b=packet->plan(cache);
        std::vector<unsigned> words=b.texels;
        unsigned base=unsigned(words.size()),n=140000;
        words.resize(base+2*n);
        gpu::AtlasOffsets offsets;
        gpu::Batch moved{b.vertices,words,b.interfaceStart,b.glowStart,b.panelStart,b.foreground,
                         b.flags,b.scale,b.bias,b.hazeTint,b.extension,&offsets};
        auto verify=[&](unsigned index){
            auto enc=wgpuDeviceCreateCommandEncoder(host.device,nullptr);
            wgpuCommandEncoderCopyBufferToBuffer(enc,renderer.atlas,index*4,host.target,0,bytes);
            auto cmd=wgpuCommandEncoderFinish(enc,nullptr);
            wgpuQueueSubmit(host.queue,1,&cmd);
            wgpuCommandBufferRelease(cmd);wgpuCommandEncoderRelease(enc);
            auto pixels=host.read();
            check(!std::memcmp(pixels.data(),words.data()+index,bytes),"relocated atlas bytes");
        };
        for(unsigned frame=0;frame<4;++frame){
            offsets[1]=base+(frame%2)*n;
            offsets[2]=base+((frame+1)%2)*n;
            std::fill_n(words.begin()+offsets[1],n,42);
            std::fill_n(words.begin()+offsets[2],n,frame<2?87:91);
            check(renderer.draw(moved,cache,W,H,host.target,0,false,false,false,frame+1),"atlas draw");
            check(renderer.reuse.copies.size()==(frame==0?0:frame==2?1:2),"verified copies");
            check(host.read()==flat,"atlas display");
            verify(base);verify(base+n);
            check(renderer.draw(moved,cache,W,H,host.target,0,false,false,false,frame+1),"atlas repeat");
            check(renderer.reuse.copies.empty() && host.read()==flat,"no stale replay");
        }
    }
    renderer.resize(W/2,H/2);
    for(unsigned slot=0;slot<4;++slot)check(!renderer.views[slot],"invalidate resized view");
    check(flat==render(*prepare()),"restore after resize");
    {
        auto aa=render(*prepare(gpu::spatialAA));
        check(delta(flat,aa)>0,"spatial coverage");
        check(aa[14*W+128]==flat[14*W+128] && aa[72*W+180]==flat[72*W+180],"HUD and glow interior");
        check(aa==render(*prepare(gpu::spatialAA)),"spatial repeat");
        check(flat==render(*prepare(gpu::spatialAA|gpu::economy)),"economy presentation AA");
        check(flat==render(*prepare()),"AA disabled");
    }
    {
        auto saved=l.points;
        const unsigned fx=gpu::dynamicLight|gpu::haze;
        l.points.clear();
        auto clear=render(*prepare(fx));
        check(clear==render(*prepare(gpu::dynamicLight)),"empty volume");
        l.points.push_back({{0,0,50},{100,65,0},8});
        check(clear==render(*prepare(fx)),"volume behind floor");
        l.points.front().position={0,0,20};
        auto lit=render(*prepare(fx));
        check(delta(clear,lit)>100 && lit[14*W+128]==clear[14*W+128],"visible volume and HUD");
        check(lit==render(*prepare(fx)),"stable scatter");
        l.points.insert(l.points.begin(),2,{{0,0,50},{100,65,0},8});
        check(clear==render(*prepare(fx|gpu::economy)),"low volume cap");
        l.points.clear();
        auto contact=[&](unsigned flags){
            auto packet=prepare(flags);
            auto b=packet->plan(cache);
            std::vector<gpu::Vtx> v(b.vertices.begin(),b.vertices.end());
            for(auto i=b.glowStart;i<b.panelStart;i++)v[i].z=.2001f;
            gpu::Batch frame{v,b.texels,b.interfaceStart,b.glowStart,b.panelStart,b.foreground,flags,b.scale,b.bias};
            check(renderer.draw(frame,cache,W,H,host.target),"soft glow");
            return host.read();
        };
        check(delta(contact(fx),contact(gpu::dynamicLight))>100,"soft particle contact");
        l.points=saved;
        check(flat==render(*prepare()),"volume reset");
    }
    for(unsigned quality:{0u,unsigned(gpu::economy)}){
        auto shaded=render(*prepare(gpu::ao|quality));
        check(delta(flat,shaded)>20,"contact occlusion");
        check(flat[72*W+83]==shaded[72*W+83] && flat[14*W+128]==shaded[14*W+128],"flat or UI occlusion");
    }
    items.pop_back();surfaces.pop_back();materials.pop_back();pixels.pop_back();
    materials[0].width=2;
    auto bad=scene.freeze<Vertex>(items,camera);
    check(!Packet::compile(*bad,{1,materials,{}},surfaces,l),"missing textures");
    bad.reset();materials[0].width=1;
    {
        materials[6].width=materials[6].height=8;
        auto sun=l.sun;l.sun={.8f,0,-.6f};
        auto plain=render(*prepare());
        auto bump=render(*prepare(gpu::detail));
        auto matte=render(*prepare(gpu::surfaces));
        surfaces[6].finish={32,220,240,90};
        auto metal=render(*prepare(gpu::surfaces));
        surfaces[6].finish.emission=200;
        auto emissive=render(*prepare(gpu::surfaces));
        check(delta(metal,emissive)>20 && plain==render(*prepare()),"emission and material reset");
        check(emissive[14*W+128]==plain[14*W+128],"emission under HUD");
        check(delta(plain,bump)>20 && delta(plain,matte)>20 && delta(matte,metal)>20,"material controls");
        check(bump[14*W+128]==plain[14*W+128],"normal map on HUD");
        materials[6].width=materials[6].height=1;
        surfaces[6].finish={};l.sun=sun;
    }
    {
        // A generated atlas tests ink coverage and icon filtering separately.
        materials[0].width=materials[0].height=8;
        auto sample=prepare();
        auto batch=sample->plan(cache);
        auto vertices=batch.vertices;
        auto probe=[&](unsigned style){
            for(unsigned i=batch.foreground;i<vertices.size();++i)
                vertices[i].texture=(vertices[i].texture&0xffffffu)|style;
            gpu::Batch b{vertices,batch.texels,batch.interfaceStart,batch.glowStart,
                         batch.panelStart,batch.foreground,batch.flags,batch.scale,batch.bias};
            check(renderer.draw(b,cache,W,H,host.target),"UI draw");
            return host.read();
        };
        auto bitmap=probe(0x20000000u);
        auto ink=probe(0x2e000000u);
        auto icon=probe(0x0c000000u);
        check(delta(bitmap,ink)>50 && delta(bitmap,icon)>20,"UI filters");
        check(ink[72*W+128]==bitmap[72*W+128] && bitmap==probe(0x20000000u),"UI isolation");
        materials[0].width=materials[0].height=1;
    }
    {
        // Use the production translucent pass over a floor, cutout and HUD.
        // Vary the water depth and the source ripple independently.
        auto pool=[&](unsigned flags,float z,float tilt,unsigned mode=gpu::Surface::ripple){
            auto packet=prepare(flags);
            auto b=packet->plan(cache);
            auto v=b.vertices;
            for(unsigned i=b.interfaceStart;i<b.interfaceStart+6;++i){
                v[i].texture|=mode;
                v[i].z=z;
                v[i].u=.5f+tilt;v[i].v=.5f;
            }
            gpu::Batch frame{v,b.texels,b.interfaceStart,b.glowStart,b.panelStart,b.foreground,flags,b.scale,b.bias};
            check(renderer.draw(frame,cache,W,H,host.target),"water pass");
            return host.read();
        };
        const auto unlit=gpu::Surface::unlitRipple;
        const auto key=72*W+83;
        auto authored=pool(gpu::water,.5f,0,unlit);
        auto basic=pool(0,.5f,0,gpu::Surface::ripple|gpu::Surface::vertexOpacity);
        check(basic[key]==authored[key] && basic[key]!=pool(0,.5f,0)[key],
              "basic RGB ripple uses vertex opacity without changing masked surfaces");
        check(authored[key]==pool(gpu::water|gpu::surfaces|gpu::reflection,.215f,.45f,unlit)[key],
              "non-transmitting ripple keeps authored colour");
        check(authored[key]!=pool(gpu::water,.5f,0)[key],"water still transmits");
        auto dry=pool(0,.5f,0);
        auto deep=pool(gpu::water,.5f,0);
        auto shallow=pool(gpu::water,.215f,0);
        auto edge=pool(gpu::water,.215f,.55f);
        auto low=pool(gpu::water|gpu::economy,.215f,.55f);
        auto ripple=pool(gpu::water,.5f,.45f);
        check(delta(dry,deep)>100 && delta(deep,shallow)>100,"water absorption");
        check(delta(edge,low)>100 && delta(deep,ripple)>100,"foam and ripple");
        check(deep[14*W+128]==dry[14*W+128] && deep[72*W+40]==dry[72*W+40],"water isolation");
        check(pool(gpu::water|gpu::reflection|gpu::ao,.5f,0)[14*W+128]==dry[14*W+128],"wet post HUD");
        check(dry==pool(0,.5f,0),"water reset");
        // Keep the same lighting atlas and environment in both passes.
        // Only toggle the screen trace. A raised red surface intercepts
        // rays from a reflective floor, even without an environment map.
        auto saved=l;
        l.samples.clear();l.side=0;
        surfaces[4].lit=surfaces[4].glossy=true;
        auto packet=prepare(gpu::reflection);
        auto b=packet->plan(cache);
        auto v=b.vertices;
        for(auto& p:v)if(p.z==.8f)p.z=.24f;
        auto screen=[&](unsigned flags){
            gpu::Batch frame{v,b.texels,b.interfaceStart,b.glowStart,b.panelStart,b.foreground,flags,b.scale,b.bias};
            check(renderer.draw(frame,cache,W,H,host.target),"reflection pass");
            return host.read();
        };
        auto flat=screen(0),reflected=screen(gpu::reflection);
        std::printf("screen reflections changed %u pixels\n",delta(flat,reflected));
        check(delta(flat,reflected)>10 && reflected==screen(gpu::reflection),"screen hits");
        surfaces[4].lit=surfaces[4].glossy=false;l=saved;
    }
    auto original=prepare();
    auto base=render(*original);
    check(cache.instanceCount==2,"animated instances");
    {
        // Strip foreground from a small world target, then draw it into a
        // double-size viewport and read back the upper middle rectangle.
        auto batch=original->plan(cache);
        check(renderer.draw(batch,cache,W,H,host.target,0,false,false,true),"display split");
        check(host.read()[14*W+128]!=base[14*W+128],"UI still baked into world");
        WGPUTextureDescriptor td=WGPU_TEXTURE_DESCRIPTOR_INIT;
        td.format=renderer.displayFormat;td.size={2*W,2*H,1};
        td.usage=WGPUTextureUsage_RenderAttachment|WGPUTextureUsage_CopySrc;
        auto tex=wgpuDeviceCreateTexture(host.device,&td);
        auto view=wgpuTextureCreateView(tex,nullptr);
        auto encoder=wgpuDeviceCreateCommandEncoder(host.device,nullptr);
        WGPURenderPassColorAttachment ca=WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view=view;ca.loadOp=WGPULoadOp_Clear;ca.storeOp=WGPUStoreOp_Store;
        WGPURenderPassDescriptor rd=WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.colorAttachmentCount=1;rd.colorAttachments=&ca;
        auto pass=wgpuCommandEncoderBeginRenderPass(encoder,&rd);
        renderer.display(pass);
        wgpuRenderPassEncoderEnd(pass);wgpuRenderPassEncoderRelease(pass);
        WGPUTexelCopyTextureInfo src=WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        src.texture=tex;src.origin.x=W/2;
        WGPUTexelCopyBufferInfo dst=WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
        dst.buffer=host.target;dst.layout.bytesPerRow=W*4;dst.layout.rowsPerImage=H;
        WGPUExtent3D extent{W,H,1};
        wgpuCommandEncoderCopyTextureToBuffer(encoder,&src,&dst,&extent);
        auto command=wgpuCommandEncoderFinish(encoder,nullptr);
        wgpuQueueSubmit(host.queue,1,&command);
        auto hud=host.read();
        check(hud[28*W+128]==base[14*W+128] && hud[14*W+128][3]==0,"display UI resolution");
        wgpuCommandBufferRelease(command);wgpuCommandEncoderRelease(encoder);
        wgpuTextureViewRelease(view);wgpuTextureRelease(tex);
        check(render(*original)==base && !renderer.displayGroup,"display reset");
    }
    auto probe=[&](unsigned x,unsigned y,Pixel expected){
        auto p=base[y*W+x];
        std::printf("%u,%u: %u %u %u %u\n",x,y,p[0],p[1],p[2],p[3]);
        for(unsigned c=0;c<4;c++)check(std::abs(int(p[c])-expected[c])<=1,"depth/blend probe");
    };
    probe(20,72,{240,40,0,255});probe(83,72,{100,80,0,255});
    probe(180,72,{100,80,50,255});probe(128,14,{255,240,40,255});
    probe(115,72,{10,30,180,255});probe(141,72,{100,80,50,255});
    probe(160,56,{50,120,50,255});
    probe(38,16,{40,80,255,255});probe(54,14,{240,200,20,255});
    for(unsigned shift:{0u,3u}){
        int previous=0;
        for(unsigned step=1;step<=5;step++){
            auto packet=prepare(gpu::colourBoost);
            auto batch=packet->plan(cache);
            batch.tone=step<<shift;
            check(renderer.draw(batch,cache,W,H,host.target),"tone draw");
            auto image=host.read();
            auto pixel=image[72*W+20];
            int strength=shift?255-pixel[1]:pixel[0]-pixel[1];
            check(strength>previous && image[14*W+128]==base[14*W+128],"tone levels and foreground");
            previous=strength;
        }
    }
    for(unsigned bit:{gpu::colourBoost,gpu::bloom,gpu::dynamicLight,gpu::shadows,gpu::reflection}){
        auto image=render(*prepare(bit));
        auto n=delta(base,image);
        std::printf("effect %u changed %u pixels\n",bit,n);
        check(n>20 && image[14*W+128]==base[14*W+128],"effect or foreground");
    }
    {
        // Project the green plane onto the lit strip. No supplied
        // environment depths should be required by the GPU caster pass.
        auto saved=l;
        l.samples.clear();l.side=0;
        surfaces[4].lit=true;
        auto projected=render(*prepare(gpu::gpuShadows));
        auto plain=render(*prepare());
        check(delta(plain,projected)>20 && projected[14*W+128]==plain[14*W+128],"GPU shadow pass");
        // Move the projection across the same receiver without moving the
        // camera, light direction, caster or geometry. The shadow must
        // soften before the edge and disappear outside the projection.
        auto darkness=[&](const auto& picture){
            std::uint64_t total=0;
            for(unsigned i=0;i<plain.size();++i)
                for(unsigned j=0;j<3;++j)
                    total+=std::abs(int(plain[i][j])-int(picture[i][j]));
            return total;
        };
        l.focus[0]=168;
        auto edge=render(*prepare(gpu::gpuShadows));
        check(darkness(edge)>0 && darkness(edge)<darkness(projected),"soft shadow extent");
        l.focus[0]=220;
        check(render(*prepare(gpu::gpuShadows))==plain,"outside shadow extent");
        for(unsigned levels:{2u,3u}){
            l.cascades=levels;
            auto sample=[&](float x){
                l.focus[0]=x;
                auto picture=render(*prepare(gpu::gpuShadows));
                check(picture[14*W+128]==plain[14*W+128],"cascades leave interface alone");
                return darkness(picture);
            };
            auto core=sample(0);
            check(core>0 && sample(.01f)==core,"stable subtexel focus");
            for(unsigned boundary=1;boundary<levels;++boundary){
                float edge=192.f*float(1u<<(boundary-1));
                auto a=sample(edge-1),b=sample(edge+1),c=sample(edge+28);
                std::printf("cascade %u/%u crossing %llu %llu %llu\n",boundary,levels,
                            (unsigned long long)a,(unsigned long long)b,(unsigned long long)c);
                check(a && b && c && std::max(a,b)<2*std::min(a,b),"continuous shadow crossing");
            }
            check(!sample(float(192u<<(levels-1))+40),"last cascade ends");
        }
        surfaces[4].lit=false;l=saved;
    }
    {
        // Same directional map, with and without an eligible local emitter.
        auto saved=l;
        l.forward={0,0,-1};l.sun={0,0,1};
        l.points={{{-4,0,-1},{180,150,100},75,false}};
        surfaces[4].lit=surfaces[3].lit=true;
        unsigned flags=gpu::gpuShadows|gpu::dynamicLight|gpu::surfaces;
        auto plain=render(*prepare(flags));
        auto cheap=render(*prepare(flags|gpu::economy));
        l.points[0].shadow=true;
        auto shadowed=render(*prepare(flags));
        std::printf("local shadow changed %u pixels\n",delta(plain,shadowed));
        check(delta(plain,shadowed)>20 && plain[14*W+128]==shadowed[14*W+128],"local occlusion");
        check(cheap==render(*prepare(flags|gpu::economy)),"low skips local pass");
        l.points[0].shadow=false;
        check(plain==render(*prepare(flags)),"local shadow teardown");
        surfaces[4].lit=surfaces[3].lit=false;l=saved;
    }
    {
        // Each synthetic surface consists of one indexed quad. Only the
        // solid layer participates, including the actor and its attachment.
        using namespace engine::presentation;
        auto first=original->plan(cache);
        animate(-.5f);
        camera[12]=.16f;
        auto next=prepare();
        auto last=next->plan(cache);
        auto endpoint=render(*next);
        std::vector<Range> ranges;
        for(unsigned i=0;i<last.interfaceStart;i+=6)ranges.push_back({1+i,i,6});
        History<gpu::Vtx> history;
        auto pair=[&](Stamp stamp){
            return history.pair({7,19,2},stamp,first.vertices,ranges,last.vertices,ranges);
        };
        {
            std::vector<gpu::Vtx> a(32768),b(32768);
            std::vector<Range> many;
            for(unsigned i=0;i<a.size();++i){
                a[i].w=b[i].w=1;
                b[i].x=float(i)/131072;
                if(!(i%256))many.push_back({1+i,i,256});
            }
            for(int pass=0;pass<2;++pass){
                check(history.pair({7,19,2},{7,20,2},a,many,b,many),"large snapshot pair");
                for(float t:{.25f,.75f}){
                    auto& result=history.sample(b,t,true);
                    for(unsigned i=0;i<b.size();++i)
                        check(result[i].x==std::lerp(0.f,b[i].x,t),"ordered and reverse interpolation");
                }
                std::reverse(many.begin(),many.end());
            }
        }
        check(pair({7,20,2}),"snapshot pair");
        auto center=[](const ImageData& image,Pixel color){
            unsigned count=0,total=0;
            for(unsigned i=0;i<image.size();i++)if(image[i]==color){total+=i%W;++count;}
            check(count!=0,"missing projected object");
            return float(total)/count;
        };
        for(unsigned hz:{90,120,144,165,240}){
            Clock clock;
            check(clock.begin(1,hz,{60000,1001}) && clock.advance(1),"first presentation");
            check(clock.advance(clock.due),"intermediate presentation");
            float t=clock.fraction;
            check(t>0 && t<1,"interpolation fraction");
            auto& v=history.sample(last.vertices,t,true);
            gpu::Batch sampled{v,last.texels,last.interfaceStart,last.glowStart,last.panelStart,last.foreground};
            // Keep lighting inputs resident without replacing the sampled positions.
            next->plan(cache,true);
            check(renderer.draw(sampled,cache,W,H,host.target),"sample draw");
            auto image=host.read();
            for(Pixel color:{Pixel{240,40,0,255},Pixel{40,80,255,255},Pixel{240,200,20,255}}){
                float expected=std::lerp(center(base,color),center(endpoint,color),t);
                check(std::abs(center(image,color)-expected)<1.1f,"camera, pose or gear position");
            }
            check(center(image,{255,240,40,255})==center(endpoint,{255,240,40,255}),"foreground lag");
            std::printf("%u Hz fraction %.3f verified on GPU\n",hz,t);
        }
        auto duplicates=ranges;
        duplicates.insert(duplicates.end(),ranges.begin(),ranges.end());
        check(!history.pair({7,19,2},{7,20,2},first.vertices,duplicates,last.vertices,ranges),"duplicate old ranges");
        check(!history.pair({7,19,2},{7,20,2},first.vertices,ranges,last.vertices,duplicates),"duplicate new ranges");
        check(!pair({8,20,2}) && &history.sample(last.vertices,.5f)==&last.vertices,"scene reset");
        check(pair({7,20,2}) && !pair({7,20,3}) &&
              &history.sample(last.vertices,.5f)==&last.vertices,"checkpoint reset");
        check(render(*next)==endpoint && render(*original)==base,"immutable frames");
        camera=identity;
    }
    auto lit=render(*prepare(gpu::dynamicLight));
    l.points[0].position[0]=-5;
    check(delta(lit,render(*prepare(gpu::dynamicLight)))>100,"moving point light");
    animate(.55f);
    auto moved=render(*prepare());
    check(moved[14*W+214]==base[14*W+54] && moved[16*W+198]==base[16*W+38],"motion");
    camera[12]=.1f;
    check(delta(moved,render(*prepare()))>100,"camera");
    check(scene.despawn(gear),"detach");items.pop_back();
    pixels[4]={100,10,100,255};
    auto replacement=render(*prepare());
    check(cache.instanceCount==1 && replacement[14*W+214]!=moved[14*W+214],"gear removal");
    check(replacement[72*W+128]!=base[72*W+128],"updated texture");
    items.clear();mesh.reset();scene.clear();cache.reset();
    check(!lease.expired() && render(*original)==base,"retained frame");
    original.reset();cache.reset();check(lease.expired(),"resource release");
    if(argc>1){
        std::ofstream out(argv[1],std::ios::binary);
        out<<"P6\n"<<W<<" "<<H<<"\n255\n";
        for(auto p:base)out.write(reinterpret_cast<const char*>(p.data()),3);
        check(bool(out),"write");
    }
    std::puts("GPU scene passed");
}
