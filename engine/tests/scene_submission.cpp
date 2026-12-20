// Standalone C++20 consumer. Optional argument writes an RGB PPM.
#include "engine/reference.hpp"
#include <cassert>
#include <fstream>
using namespace engine::render;
struct Normal {float x,y,z;};
using Vertex=WeightedVertex<Normal>;
using Mesh=IndexedMesh<Vertex>;
using Item=Scene::Submission<Vertex>;

static Matrix local(float x,float y,float z,float w=1,float h=1,float d=1){
    return {w,0,0,0, 0,h,0,0, 0,0,d,0, x,y,z,1};
}
static std::shared_ptr<const Mesh> cube(bool bend=false){
    Mesh m;
    // Four distinct vertices per face keep the normals and UVs discontinuous.
    for(unsigned axis=0;axis<3;++axis)for(int sign:{-1,1}){
        auto first=unsigned(m.points.size());
        for(unsigned i:{0u,1u,3u,2u}){
            std::array<float,4> p{0,0,0,1},n{};
            n[axis]=float(sign);
            p[axis]=.5f*sign;
            p[(axis+1)%3]=float(i&1)-.5f;
            p[(axis+2)%3]=float(i>>1)-.5f;
            m.points.push_back({p,0,255,{n[0],n[1],n[2]}});
            if(bend && p[1]>0){
                m.points.back().joints=1;
                m.points.back().weights=191|(64<<8);
            }
            m.texels.push_back({float(i&1),float(i>>1)});
        }
        for(unsigned i:{0u,1u,2u,2u,3u,0u})m.indices.push_back(first+i);
    }
    bool ok=m.seal([](ContentKey& k,auto& v){for(float f:v.point)k.scalar(f);k.add(v.joints);k.add(v.weights);});
    assert(ok);
    return std::make_shared<const Mesh>(std::move(m));
}
static std::shared_ptr<const EvaluatedPose> sample(float x,float offset,bool grip){
    auto pose=std::make_shared<EvaluatedPose>();
    pose->count=grip?1:2;
    for(unsigned j=0;j<pose->count;++j){
        auto m=grip?local(x+offset,.5f,.2f,.15f,.30f,.15f):local(x+(j?offset:0),0,0,.42f,.80f,.30f);
        m[11]=.01f;
        std::copy(m.begin(),m.end(),pose->bones[j]);
    }
    return pose;
}
static void transients(ReferenceTarget& target,MaterialBindings bindings,Pixel bg){
    Scene scene;
    Scene::Registry ids;
    auto a=scene.acquire(ids,1),old=scene.acquire(ids,2),b=scene.acquire(ids,3);
    assert(scene.transform(a,local(-.65f,0,0,.2f,.2f,.2f)));
    assert(scene.transform(b,local(.65f,0,0,.2f,.2f,.2f)));
    assert(scene.transform(old,local(0,0,0,.12f,.31f,.1f)));
    auto prop=cube();
    auto shot=cube();
    std::weak_ptr<const Mesh> lease=shot;
    Item original[]={{a,prop,0},{old,shot,2},{b,prop,1}};
    Matrix view=identity;
    view[11]=.01f;
    auto first=scene.freeze<Vertex>(original,view);
    assert(first && target.render(*first,bindings,bg));
    auto pixels=target.pixels;
    original[1].mesh.reset();
    shot.reset();
    std::uint64_t live[]={1,3},visible[]={1};
    scene.reconcile(ids,live,visible);
    assert(scene.valid(a) && scene.valid(b) && !scene.valid(old));
    auto fresh=scene.acquire(ids,4);
    assert(old.slot==fresh.slot && fresh.generation!=old.generation);
    assert(scene.transform(fresh,local(0,.3f,0,.3f,.25f,.2f)));
    Item current[]={{a,prop,0},{fresh,prop,3},{b,prop,1}};
    auto partial=scene.freeze<Vertex>(current,view);
    assert(partial && partial->draws.size()==2);
    std::uint64_t all[]={1,3,4};
    scene.reconcile(ids,all,all);
    assert(ids.at(1)==a && ids.at(3)==b);
    auto next=scene.freeze<Vertex>(current,view);
    assert(next && next->draws.size()==3 && target.render(*next,bindings,bg));
    assert(next->draws[0].clip==first->draws[0].clip && next->draws[2].clip==first->draws[2].clip);
    assert(target.pixels!=pixels && !lease.expired());
    assert(target.render(*first,bindings,bg) && target.pixels==pixels);
    first.reset();
    assert(lease.expired());
    scene.reconcile(ids,{},{});
    assert(ids.empty() && !scene.valid(a) && !scene.valid(fresh) && !scene.valid(b));
}
static void lifecycle(){
    static std::vector<Scene::Event> events;
    Scene scene;
    scene.observer=[](Scene::Event e){events.push_back(e);};
    auto owner=scene.spawn();
    Scene::Binding gear[]={{0,11}};
    assert(scene.sync(owner,gear));
    auto child=scene.child(owner,0);
    assert(events.size()==2 && events[1].parent==owner);
    Item draw{child,cube(),0};
    auto frame=[&]{return scene.freeze<Vertex>({&draw,1},identity);};
    auto before=frame();
    assert(before->draws.size()==1);
    assert(scene.visibility(owner,false) && scene.visibility(owner,false));
    assert(events.size()==3 && events.back().change==Scene::Change::hidden);
    assert(frame()->draws.empty() && scene.valid(child));
    assert(scene.visibility(owner,true) && events.back().change==Scene::Change::shown);
    assert(frame()->draws[0].entity==child && events.back().entity==owner);
    assert(scene.despawn(owner));
    assert(events.size()==6 && events[4].entity==owner && events[5].entity==child);
    assert(events.back().change==Scene::Change::despawn && events.back().parent==owner);
    assert(!scene.visibility(owner,true) && !frame());
    auto next=scene.spawn();
    assert(next.slot==child.slot && next.generation!=child.generation);
    assert(!scene.despawn(child) && events.size()==7);
    scene.clear();
    assert(events.size()==8 && events.back().entity==next && events.back().change==Scene::Change::despawn);
    assert(before->draws[0].parent==owner);
}
static void animated(ReferenceTarget& target,MaterialBindings bindings,Pixel bg){
    Scene scene;
    auto a=scene.spawn(),b=scene.spawn();
    Scene::Binding gear[]={{3,42}};
    assert(scene.sync(a,gear) && scene.sync(b,gear));
    auto left=scene.child(a,3),right=scene.child(b,3);
    assert(left!=right && scene.parent(left)==a && scene.parent(right)==b);
    assert(!scene.reparent(left,b));
    Scene::Binding ambiguous[]={{3,1},{3,2}};
    assert(!scene.sync(a,ambiguous) && scene.child(a,3)==left);
    auto body=cube(true),prop=cube();
    auto initial=sample(-.45f,0,false);
    std::weak_ptr<const EvaluatedPose> retained=initial;
    assert(scene.evaluate(a,initial) && scene.evaluate(left,sample(-.45f,0,true)));
    initial.reset();
    assert(scene.evaluate(b,sample(.45f,0,false)) && scene.evaluate(right,sample(.45f,0,true)));
    auto bad=std::make_shared<EvaluatedPose>();
    bad->count=65;
    assert(!scene.evaluate(a,bad));
    bad->count=1;bad->bones[0][0]=std::numeric_limits<float>::infinity();
    assert(!scene.evaluate(a,bad));
    Item items[]={{a,body,0},{left,prop,2},{b,body,1},{right,prop,0}};
    auto frame=scene.freeze<Vertex>(items,identity);
    assert(frame && frame->draws[1].parent==a && frame->draws[3].parent==b);
    assert(target.render(*frame,bindings,bg));
    auto original=target.pixels;
    assert(scene.evaluate(a,sample(-.45f,.2f,false)));
    assert(scene.evaluate(left,sample(-.45f,.2f,true)));
    {
        auto next=scene.freeze<Vertex>(items,identity);
        assert(next && target.render(*next,bindings,bg));
        // A two-joint blend moves the upper vertices by 191/255 of the
        // offset, with the lower vertices fixed. Test independently of grip motion.
        std::array<float,24> x{};
        assert(frame->draws[0].project([&](unsigned i,auto p,auto){x[i]=p[0]/p[3];}));
        assert(next->draws[0].project([&](unsigned i,auto p,auto){
            float expected=body->points[i].point[1]>0?.2f*191/255:0;
            assert(std::abs(p[0]/255-x[i]*p[3]/255-expected)<.00001f);
        }));
        unsigned changed=0;
        for(unsigned i=0;i<original.size();++i)if(original[i]!=target.pixels[i]){
            assert(i%480<240);
            ++changed;
        }
        assert(changed>100);
    }
    auto visible=std::span<const Item>(items,2);
    assert(scene.freeze<Vertex>(visible,identity)->draws.size()==2);
    gear[0].asset=77;
    assert(scene.sync(a,gear));
    auto fresh=scene.child(a,3);
    assert(fresh.slot==left.slot && fresh.generation!=left.generation);
    assert(!scene.valid(left) && !scene.evaluate(left,sample(0,0,true)));
    assert(!scene.freeze<Vertex>(items,identity));
    assert(scene.child(b,3)==right && scene.parent(right)==b);
    auto returned=scene.freeze<Vertex>(std::span<const Item>(items+2,2),identity);
    assert(returned && returned->draws[1].entity==right &&
           returned->draws[0].pose==frame->draws[2].pose);
    assert(scene.sync(a,{}) && !scene.valid(fresh));
    assert(scene.despawn(a) && scene.valid(right));
    auto other=scene.spawn();
    assert(other.slot==a.slot && !scene.valid(a) && !scene.sync(a,gear));
    assert(scene.despawn(b) && !scene.valid(right));
    scene.clear();
    auto replacement=scene.spawn();
    assert(!scene.valid(other) && !scene.valid(a) && scene.sync(replacement,gear));
    assert(!retained.expired() && target.render(*frame,bindings,bg) && target.pixels==original);
    frame.reset();
    assert(retained.expired());
}
int main(int argc,char** argv){
    Scene scene;
    auto box=cube();
    std::weak_ptr<const Mesh> lifetime=box;
    std::vector<Item> list;
    auto add=[&](Handle parent,Matrix m,unsigned material){
        auto h=scene.spawn(parent);
        bool ok=scene.transform(h,m);
        assert(ok);
        list.push_back({h,box,material});
        return h;
    };
    auto root=scene.spawn();
    add({},local(0,-.68f,0,1.55f,.10f,1.1f),3);
    add(root,local(0,-.05f,0,.55f,.58f,.32f),0);
    auto head=scene.spawn(root);
    scene.transform(head,local(0,.47f,0));
    add(head,local(0,0,0,.70f,.4f,.42f),0);
    add(head,local(0,0,.22f,.60f,.24f,.04f),3);
    for(float s:{-1.f,1.f}){
        add(head,local(.15f*s,.01f,.25f,.08f,.11f,.04f),2);
        add(root,local(.40f*s,-.04f,0,.15f,.42f,.22f),1);
        add(root,local(.40f*s,-.28f,0,.18f,.14f,.24f),0);
        add(root,local(.16f*s,-.47f,0,.16f,.28f,.16f),1);
        add(root,local(.16f*s,-.56f,.06f,.23f,.14f,.32f),0);
    }
    add(root,local(0,0,.17f,.16f,.14f,.04f),2);
    assert(!scene.reparent(root,head));
    assert(!scene.reparent(root,root));
    Matrix view{.72f,.12f,-.45f,0, 0,.95f,.31f,0, .36f,-.24f,.85f,0, 0,0,0,1};
    PreviewLight sun{{.40f,.40f,.45f},{.68f,.66f,.59f},{-.36f,.62f,.70f},true};
    auto invalid=view;
    invalid[0]=std::numeric_limits<float>::quiet_NaN();
    assert(!scene.transform(root,invalid) && !scene.freeze<Vertex>(list,invalid));
    auto hidden=scene.freeze<Vertex>({},view);
    assert(hidden && hidden->draws.empty() && scene.valid(head));
    auto frame=scene.freeze<Vertex>(list,view,sun);
    assert(frame && frame->draws.size()==list.size());
    assert(std::abs(frame->draws[2].clip[13]-.47f*.95f)<.0001f);
    Pixel colors[]={{241,149,47,255},{39,112,133,255},{95,255,236,255},{33,46,69,255}};
    Material materials[4]{};
    Image images[4]{};
    for(unsigned i=0;i<4;++i){
        materials[i]={i,1,1,false};
        images[i]={1,1,{colors+i,1}};
    }
    MaterialBindings bindings{1,materials,images};
    ReferenceTarget target(480,400);
    Pixel bg{16,24,39,255};
    if(!target.render(*frame,bindings,bg))return 1;
    auto first=target.pixels;
    assert(!target.render(*frame,{},bg));
    assert(std::any_of(first.begin(),first.end(),[](Pixel p){return p[1]>160 && p[2]>160;}));
    assert(std::count(first.begin(),first.end(),bg)<160000);
    scene.transform(root,local(.30f,0,0));
    auto moved=scene.freeze<Vertex>(list,view,sun);
    if(!moved || !target.render(*moved,bindings,bg) || target.pixels==first)return 2;
    assert(moved->draws[0].clip==frame->draws[0].clip);
    assert(moved->draws[2].clip!=frame->draws[2].clip);
    moved.reset();
    auto spare=scene.spawn();
    assert(scene.despawn(spare));
    auto recycled=scene.spawn();
    assert(spare.slot==recycled.slot && spare.generation!=recycled.generation);
    assert(!scene.transform(spare,identity) && !scene.despawn(spare));
    assert(!scene.reparent(recycled,spare) && scene.spawn(spare)==Handle{});
    assert(scene.reparent(recycled,root));
    assert(!scene.reparent(root,recycled));
    assert(!scene.valid(spare));
    assert(scene.despawn(root) && !scene.valid(head) && !scene.valid(recycled));
    assert(scene.valid(list[0].entity) && !scene.freeze<Vertex>(list,view,sun));
    scene.clear();
    auto fresh=scene.spawn();
    assert(fresh.slot==root.slot && !scene.valid(root));
    list.clear();box.reset();
    assert(!lifetime.expired());
    if(!target.render(*frame,bindings,bg) || target.pixels!=first)return 3;
    frame.reset();
    assert(lifetime.expired());
    transients(target,bindings,bg);
    lifecycle();
    animated(target,bindings,bg);
    if(argc>1){
        std::ofstream out(argv[1],std::ios::binary);
        out<<"P6\n480 400\n255\n";
        for(auto& p:first)out.write(reinterpret_cast<const char*>(p.data()),3);
        if(!out)return 4;
    }
}
