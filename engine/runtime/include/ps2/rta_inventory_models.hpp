#pragma once
#include "ps2/rta_new_gear.hpp"
#include "ps2/rta_armor.hpp"
#include "ps2/rta_archive.hpp"
#include "ps2/rta_ui.hpp"
#include "ps2/rta_live.hpp"
#include <map>
#include <numbers>

namespace ps2::newGear {
namespace inventory {
using champions::Vec;
using Image=std::shared_ptr<const ui::Texture>;
using Buffer=std::vector<std::uint8_t>;

// Same paired TEX/VIF directories used by the editor. All offsets are
// relative to the mounted edition. Never touch the live outfit or the bag.
struct Pair {
    unsigned sector,tex,mesh;
    Buffer read(bool model)const{
        unsigned count=model?mesh:tex;
        Buffer data(count*2048);
        if(!disc::read(sector+(model?tex:0),count,data.data()))data.clear();
        return data;
    }
};
struct Directory {
    std::map<std::string,std::map<unsigned,Pair>> groups;
    void load(std::string path){
        auto header=disc::find(path+".HDR"),bank=disc::find(path+".DAT");
        if(!header || !bank || header->size<4 || header->size>1024*1024)return;
        Buffer b((header->size+2047)/2048*2048);
        if(!disc::read(header->sector,unsigned(b.size()/2048),b.data()))return;
        b.resize(header->size);
        unsigned groupsCount=lmp::word(b,0);
        if(groupsCount>(b.size()-4)/12)return;
        for(unsigned i=0;i<groupsCount;i++){
            unsigned p=4+i*12,start=lmp::word(b,p),key=lmp::word(b,p+4),n=lmp::word(b,p+8);
            if(key>=b.size() || start>b.size() || n>(b.size()-start)/8 || n%2)continue;
            std::string name;
            while(key<b.size() && b[key] && name.size()<64)name+=char(std::tolower(b[key++]));
            if(key==b.size() || b[key] || name.empty())continue;
            auto& variants=groups[name];
            for(unsigned j=start;j<start+n*8;j+=16){
                unsigned a=lmp::word(b,j),t=lmp::word(b,j+4),c=lmp::word(b,j+8),m=lmp::word(b,j+12);
                unsigned tex=a>>16,mesh=c>>16;
                if((a&65535)!=(c&65535) || !tex || !mesh || tex>512 || mesh>512 ||
                   std::uint64_t(t)+tex!=m || std::uint64_t(m)+mesh>bank->size/2048)continue;
                variants.emplace(a&65535,Pair{bank->sector+t,tex,mesh});
            }
        }
    }
    const Pair* find(std::string name,bool armor)const{
        auto end=name.find_last_not_of("0123456789")+1;
        auto group=groups.find(name.substr(0,end));
        if(group==groups.end())return nullptr;
        auto suffix=name.substr(end);
        for(auto& [number,pair]:group->second){
            if(number==65535 || suffix.empty())return &pair;
            auto digits=std::to_string(number);
            if(armor ? std::to_string(number/10)==suffix :
               (name.starts_with("shield")?digits==suffix:digits.starts_with(suffix)))return &pair;
        }
        return nullptr;
    }
};

struct Vertex {Vec point;float u,v,light;};
struct Model {
    ui::Texture skin;
    std::vector<Vertex> points;
    std::vector<unsigned> faces;
    champions::Bounds bounds;
    bool upright=false,diagonal=false;

    bool append(const live::Strip& s,unsigned n){
        unsigned stride=(s.program==0x220 || s.program==0x240)?4:3;
        unsigned index[84]{};
        bool skip[84]{};
        auto put=[&](unsigned dest,unsigned id){
            unsigned slot=(dest&32767)/stride;
            if(slot>=s.slots || !id)return false;
            index[slot]=id;skip[slot]=(dest&32768)!=0;
            return true;
        };
        auto copy=[&](unsigned a,unsigned b){
            unsigned from=(a&32767)/stride;
            return a==b || (from<s.slots && put(b,index[from]));
        };
        for(unsigned i=0;i<n;i++)if(!put(s.data[2*n+2+i][0],i+1))return false;
        for(unsigned i=0;i<n;i++){
            auto q=s.data[2*n+2+i];
            if(!copy(q[1],q[2]))return false;
        }
        if(!s.seams || s.seams>=128 || s.data[s.seams][0]>=128-s.seams)return false;
        for(unsigned i=1;i<=s.data[s.seams][0];++i){
            auto q=s.data[s.seams+i];
            if(!copy(q[0],q[1]) || !copy(q[2],q[3]))return false;
        }
        unsigned base=unsigned(points.size());
        for(unsigned i=0;i<s.slots;i++){
            if(!index[i])return false;
            auto read=[&](unsigned j){
                auto q=s.data[j];
                return Vec{float(int(q[0])),float(int(q[1])),float(int(q[2]))};
            };
            auto pos=read(index[i]-1);
            auto normal=read(index[i]-1+n).unit();
            bounds.add(pos);
            points.push_back({pos,(s.uv[i][0]&16383)/(16.f*skin.width),(s.uv[i][1]&16383)/(16.f*skin.height),
                .78f+.55f*std::max(0.f,normal.dot(upright?Vec{-.4f,-.7f,.59f}:Vec{-.4f,.59f,.7f}))});
            if(i>=2 && !skip[i])faces.insert(faces.end(),{base+i-2,base+i-1,base+i});
        }
        return true;
    }
    bool load(lmp::Bytes mesh,lmp::Bytes tex,bool armor){
        if(mesh.empty() || tex.empty())return false;
        try{skin.load(tex);}catch(const std::runtime_error&){return false;}
        upright=armor;
        for(unsigned off=0;off+8<mesh.size();off+=16){
            unsigned n=mesh[off];
            if(n<3 || n>41 || lmp::word(mesh,off)!=(0x04000000u|n) ||
               lmp::word(mesh,off+4)!=(0x69008000u|(n<<16)))continue;
            live::Strip s;
            if(!s.unpack(mesh.data()+off+8,unsigned(mesh.size())-off-8,n) ||
               points.size()>40000 || !append(s,n))return false;
        }
        if(faces.empty())return false;
        auto size=bounds.hi-bounds.lo;
        upright|=size.z>size.y;
        diagonal=!upright && size.y>2.3f*size.x;
        return true;
    }
    // Small orthographic depth buffer. Only the selected cell animates.
    Image draw(float angle,float aspect,unsigned minPixels=80)const{
        constexpr int side=128;
        auto out=std::make_shared<ui::Texture>();
        out->width=out->height=side;
        out->rgba.resize(side*side);
        std::vector<float> depth(side*side,-INFINITY);
        auto center=(bounds.lo+bounds.hi)*.5f;
        float sn=std::sin(angle),cs=std::cos(angle);
        std::vector<Vertex> verts=points;
        float radius=0;
        for(auto& v:verts){
            auto p=v.point-center;
            if(upright)p={p.x,p.z,-p.y};
            Vec q{p.x*cs+p.z*sn,p.y,p.z*cs-p.x*sn};
            q={q.x,.98f*q.y-.2f*q.z,.2f*q.y+.98f*q.z};
            if(diagonal && aspect>.75f)q={.7071f*(q.x+q.y),.7071f*(q.y-q.x),q.z};
            q.x/=aspect;
            // Fit the whole turn, so the item never zooms as it rotates.
            float reach=std::hypot(p.x,p.z),vertical=.98f*std::abs(p.y)+.2f*reach;
            if(diagonal && aspect>.75f)
                radius=std::max(radius,.7072f*(reach+vertical)/std::min(1.f,aspect));
            else radius=std::max({radius,reach/aspect,vertical});
            v.point=q;
        }
        if(!(radius>0))return {};
        for(auto& v:verts){
            v.point.x=side*.5f+v.point.x*(side*.46f/radius);
            v.point.y=side*.5f-v.point.y*(side*.46f/radius);
        }
        unsigned pixels=0;
        auto texture=skin.image();
        for(size_t i=0;i<faces.size();i+=3){
            auto &a=verts[faces[i]],&b=verts[faces[i+1]],&c=verts[faces[i+2]];
            auto p=a.point,q=b.point,r=c.point,e=q-p,f=r-p;
            float det=e.x*f.y-e.y*f.x;
            if(std::abs(det)<.001f)continue;
            int left=int(std::min({p.x,q.x,r.x})),right=int(std::max({p.x,q.x,r.x}));
            int top=int(std::min({p.y,q.y,r.y})),bottom=int(std::max({p.y,q.y,r.y}));
            for(int y=top;y<=bottom;y++)for(int x=left;x<=right;x++){
                float dx=x+.5f-p.x,dy=y+.5f-p.y;
                float u=(dx*f.y-dy*f.x)/det,v=(dy*e.x-dx*e.y)/det,w=1-u-v;
                if(u<0 || v<0 || w<0)continue;
                unsigned at=y*side+x;
                float z=p.z+e.z*u+f.z*v;
                if(z<=depth[at])continue;
                auto color=texture.sample(w*a.u+u*b.u+v*c.u,w*a.v+u*b.v+v*c.v);
                // Equipment uses material alpha for gloss, even zero on
                // opaque bows. Coverage here comes from the triangles.
                color[3]=255;
                float light=w*a.light+u*b.light+v*c.light;
                for(int k=0;k<3;k++)color[k]=std::uint8_t(std::min(255.f,color[k]*light));
                if(depth[at]==-INFINITY)++pixels;
                depth[at]=z;
                out->rgba[at]=color;
            }
        }
        return pixels>=minPixels?out:Image{};
    }
};

struct Gallery {
    Directory objects,armor;
    using Item=std::pair<unsigned,unsigned>;
    std::map<std::pair<Item,float>,Image> still;
    lmp::Archive loose{"EQUIPMNT"};
    Item active{};
    float activeAspect{};
    Model rotating;
    Image view;
    std::chrono::steady_clock::time_point start{},last{};
    Gallery(){
        objects.load("BG/DATA/WCACHE");
        armor.load("BG/DATA/EQCACHE");
    }
    static std::string name(unsigned address){
        std::string result;
        if(address<0x100000 || address>0x1ffffc0)return {};
        for(unsigned i=0;i<64;i++){
            unsigned char c=ld8(address+i);
            if(!c)return result;
            if(c=='.' && result.size()<=59 && std::tolower(ld8(address+i+1))=='v' &&
               std::tolower(ld8(address+i+2))=='i' && std::tolower(ld8(address+i+3))=='f')return result;
            if(!std::isalnum(c) && c!='_')return {};
            result+=char(std::tolower(c));
        }
        return {};
    }
    Image get(unsigned def,unsigned race,bool selected,float aspect){
        // Shields use the weapon cache. Only fitted armour varies by wearer.
        bool fitted=ld8(def+29)==1 && ld8(def+28)!=3;
        Item item{def,fitted?race:0u};
        // Menu transitions can draw the same definition at a different aspect.
        auto keySize=std::pair{item,aspect};
        if(!selected)if(auto it=still.find(keySize);it!=still.end())return it->second;
        auto key=name(ld32(def+48));
        if(key.empty()){
            auto base=name(ld32(def));
            if(base=="recallpotion")key="recallscroll";
            else if(base.find("rejuv")!=base.npos)key="potionmana";
            else if(base.ends_with("healpotion") || base=="leshealingpotion")key="potion";
            else if(base=="arrows" || base.ends_with("potion")){
                unsigned index=ld16(def+52);
                key=name(ld32(room::regional(0x3e9ce0,0x3eb5e0)+16*index));
            }else key=base;
        }
        auto pair=fitted?armor.find(ps2::armor::inventoryKey(race,key),true):objects.find(key,false);
        auto load=[&](Model& model){
            if(pair)return model.load(pair->read(true),pair->read(false),fitted);
            if(fitted)return false; // Keep the original icon if this fit is unavailable.
            return !key.empty() && model.load(loose.get(key+".vif"),loose.get(key+".tex"),false);
        };
        if(!selected){
            Model model;
            auto image=load(model)?model.draw(.28f,aspect):Image{};
            if(still.size()>=192)still.clear();
            still.emplace(keySize,image);
            return image;
        }
        auto now=std::chrono::steady_clock::now();
        if(item!=active){
            rotating={};view.reset();active=item;start=now;
            if(!load(rotating))rotating={};
        }
        if(rotating.faces.empty())return {};
        if(activeAspect!=aspect){activeAspect=aspect;view.reset();}
        if(!view || now-last>=std::chrono::milliseconds(16)){
            constexpr auto turn=std::chrono::seconds(5);
            float phase=std::chrono::duration<float>((now-start)%turn).count()/turn.count();
            float angle=.28f+2.f*std::numbers::pi_v<float>*phase;
            // Thin blades can project to just a few pixels edge-on. Avoid
            // flashing the original sprite in the middle of a turn.
            if(auto next=rotating.draw(angle,aspect,view?1u:80u))view=std::move(next);
            last=now;
        }
        return view;
    }
};
inline thread_local size_t first=~size_t{};
} // namespace inventory

void beginIcon(){inventory::first=ui::source.pending.sprites.size();}
void finishIcon(unsigned bag,unsigned cell,bool selected){
    auto first=inventory::first;
    inventory::first=~size_t{};
    auto& sprites=ui::source.pending.sprites;
    // Include the third (miscellaneous) inventory bag, but never shops.
    unsigned party=room::regional(0x4d8af0,0x4da3f0);
    unsigned offset=bag-party-0x130,group=offset%0x4c30;
    if(first>=sprites.size() || sprites.size()-first>(selected?202u:2u) || !comfort::models3D ||
       cell<0x100000 || cell>0x1ffffdc || offset/0x4c30>=4 ||
       group%0x1208 || group/0x1208>=3 || !ld32(bag-group-0x130+0x43d8))return;
    unsigned index=ld16(cell+34),def=ld32(cell);
    if(index>=64 || index>=ld32(bag+4608) || def<0x100000 || def>0x1ffffc0 ||
       ld32(bag+index*72)!=def)return;
    static thread_local inventory::Gallery gallery;
    // The guest grid uses two horizontal units per display pixel.
    const auto& cellIcon=sprites[first];
    float width=std::abs(cellIcon.X-cellIcon.x)*.5f,height=std::abs(cellIcon.Y-cellIcon.y);
    if(!(width>0 && height>0))return;
    unsigned owner=bag-group-0x130;
    auto image=gallery.get(def,ld32(owner+84),selected,width/height);
    if(!image)return;
    // The remaining draws are the original item's offset hover stencil.
    // Keep a single model and leave unrelated labels and panels intact.
    auto& icon=sprites[first];
    if(icon.label)return;
    sprites.erase(std::remove_if(sprites.begin()+first+1,sprites.end(),[&](const auto& q){
        return !q.label && q.image==icon.image;
    }),sprites.end());
    // The packed disc icon alternates between even and odd fields.
    // Recover its progressive position before losing the source UVs.
    icon.progressive();
    icon.image=image;
    icon.u=icon.v=0;
    icon.U=float(image->width);icon.V=float(image->height);
    icon.linearPanel=true;
    ui::source.pending.inventoryGrid=true;
}
} // namespace ps2::newGear
