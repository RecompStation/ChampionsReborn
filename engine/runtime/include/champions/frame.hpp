#pragma once
#include "assets.hpp"
#include "entities.hpp"
#include <mutex>
#include "instances.hpp"
#include "engine/presentation.hpp"
#include "engine/nine_slice.hpp"
#include "engine/ranges.hpp"
#include "engine/submission.hpp"
#include "lighting.hpp"
#include <bit>
#include <memory_resource>
#include <unordered_map>
#include <unordered_set>
#include <cstring>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace champions::display {
using Texture=assets::Texture;
// The UI and world own separate instances on their producer threads.
// Returned UI references may outlive eviction while a frame is in flight.
template<class Key,class Value> struct Resources {
    std::unordered_map<Key,Value> cache;
    std::unordered_map<Key,std::uint64_t> lastUse;
    std::uint64_t clock{};
    unsigned residentPixels{};
    Value* find(Key key){
        auto it=cache.find(key);
        if(it==cache.end())return nullptr;
        lastUse[key]=++clock;
        return &it->second;
    }
    template<class Discard> void reserve(unsigned area,Discard discard,unsigned pixelLimit=4u<<20){
        while(!cache.empty() && (cache.size()>=256 || residentPixels+area>pixelLimit)){
            auto victim=std::min_element(lastUse.begin(),lastUse.end(),
                [](auto& a,auto& b){return a.second<b.second;});
            residentPixels-=unsigned(discard(victim->first,cache.at(victim->first)));
            cache.erase(victim->first);lastUse.erase(victim);
        }
    }
    void clear(){cache.clear();lastUse.clear();clock=residentPixels=0;}
};
struct Surface {render::Image image; bool masked;};
struct MaterialLibrary : Resources<Id,Texture> {
    std::unordered_map<Id,std::uint64_t> textureKeys;
    std::uint64_t textureKey(Id source,render::Image image){
        auto [it,inserted]=textureKeys.try_emplace(source);
        if(inserted)it->second=engine::render::ContentKey::texture(image);
        return it->second;
    }
    // The selection carousel keeps several outfits resident at once.
    // Keep their source textures through both shadow and colour submission.
    bool previewMaterials{};
    // Slope textures share the corresponding source cache lifetime.
    std::unordered_map<Id,std::vector<unsigned>> actorSlopes;
    void reserveActor(unsigned area){
        reserve(area,[&](Id id,const Texture& tex){cutouts.erase(id);textureKeys.erase(id);actorSlopes.erase(id);return tex.rgba.size();},previewMaterials?8u<<20:4u<<20);
    }
    std::unordered_set<Id> cutouts;
    // Uniform zero alpha is common on opaque assets. Only classify
    // textures with both transparent and solid texels as masked.
    static bool masked(champions::render::Image image){
        // Some character sheets encode a continuous gloss channel.
        // A few saturated highlights on those sheets are not coverage.
        unsigned clear=0,solid=0,intermediate=0;
        for(auto& p:image.rgba){
            clear+=p[3]==0;
            solid+=p[3]>=128;
            intermediate+=p[3]>0 && p[3]<128;
        }
        return clear && solid && solid*8ull>=intermediate;
    }
    void clearMaterials(){previewMaterials=false;clear();cutouts.clear();textureKeys.clear();actorSlopes.clear();}
};
struct Widget {
    std::shared_ptr<const Texture> image;
    unsigned color;
    float x,y,u,v,X,Y,U,V;
    unsigned left,top,right,bottom,layer{};
    bool label{},compactDrop{},linearPanel{},glyphArt{},leftAligned{};
    bool isHud(float height)const{return image && !label && x<0 && y<-.5f*height;}
    // Packed sprites and font atlases contain the even rows followed by
    // the odd rows. Normalise the two field offsets before clipping.
    bool progressive(){
        if(linearPanel || !image || image->height<2 || V<=v || v<0)return false;
        // Ground icons address the whole packed texture. Their two
        // fields must be interleaved even at arbitrary output sizes.
        if(compactDrop && !label){
            v=0;V=float(image->height);
            return true;
        }
        float rows=image->height*.5f;
        float bias=v-std::floor(v);
        if((bias!=0 && bias!=.25f) || Y-y!=(compactDrop?1:2)*(V-v))return false;
        // Odd-height PAL panels put the extra row in the second strip.
        bool lower=v>=std::floor(rows);
        float start=(lower?std::floor(rows):0)+bias;
        if(v<start || V>start+rows || (!label && (v!=start || V!=start+rows)))return false;
        float shift=(lower?1.f:0.f)+4*bias;
        if(compactDrop)shift*=.5f;
        y-=shift;Y-=shift;
        v=2*(v-start);V=2*(V-start);
        return true;
    }
};
struct LayerQuad {
    struct Corner {float x,y,u,v;unsigned color;float z{};};
    Corner p[4]{};
    std::shared_ptr<const Texture> image;
    float depth{};
    bool additive{};
};
// Player markers use 45 small, individually depth-tested halo sprites.
// Mirror RTA's 1BC124 and 190B5C using the field camera, whose z is in
// sixteenths of a depth unit. The model camera has a different z scale.
inline constexpr unsigned fourthMarker=0xd13d47, fifthMarker=0xd9da18;
inline void playerMarker(std::vector<LayerQuad>& out,const std::shared_ptr<const Texture>& image,
                         const float (&m)[16],float x,float y,float z,unsigned tick,
                         unsigned seat,unsigned tint){
    if(out.size()+45>8192 || !image || image->width<2 || image->height<2)return;
    constexpr float turn=6.28318530718f;
    float pulse=std::sin(((tick+500*seat)*562u&65535u)*(turn/65536.f));
    float radius=20+pulse;
    unsigned color=(unsigned(57+14*pulse)<<24)|(tint&0xffffffu);
    // The native routine moves the depth sample six units toward the
    // camera while leaving the screen centre at the actual ground point.
    float slope=m[3]*m[2]+m[7]*m[6]+m[11]*m[10];
    for(unsigned deg=0;deg<360;deg+=8){
        float angle=deg*(turn/360.f);
        float a=x+radius*std::sin(angle),b=y+radius*std::cos(angle);
        auto axis=[&](unsigned k){return a*m[k]+b*m[4+k]+z*m[8+k]+m[12+k];};
        float d=axis(3);
        if(!(d>=20 && d<10000))continue;
        float u=axis(0)/d,v=axis(1)/d;
        if(!(std::abs(u)<700 && std::abs(v)<300))continue;
        float depth=(axis(2)-6*slope)/(d-6);
        if(!(depth>0 && depth<4096))continue;
        float size=std::trunc(1822.f*16/d)/16;
        LayerQuad q{};
        q.image=image;
        q.depth=std::trunc(depth*16)/65535.f;
        for(unsigned i=0;i<4;i++)
            q.p[i]={std::trunc(u*16)/16+(i&1?2:-2)*size,std::trunc(v*16)/16+(i&2?size:-size),
                    i&1?float(image->width-1):1.f,i&2?float(image->height-1):1.f,color};
        out.push_back(q);
    }
}
// 128-entry native trail ring. The write cursor always points to the
// next unused entry. Only blade ribbons supply two edges per sample.
inline unsigned trailCount(unsigned start,unsigned write){return (write-start)&127;}
template<class Project>
inline void projectileTrail(std::vector<LayerQuad>& out,LayerQuad q,unsigned start,unsigned count,
                            float offset,float span,float step,Project project){
    LayerQuad::Corner previous{};
    bool connected=false;
    for(unsigned i=0;i<count && out.size()<8192;++i){
        LayerQuad::Corner point{};
        if(!project((start+i)&127,point)){connected=false;continue;}
        point.u=(count-1-i)*step;
        point.color=0x808080u|(unsigned(32*(i+1)/count)<<24);
        if(connected){
            // Vertical coordinates are in half-height interlaced fields.
            float dx=point.x-previous.x,dy=2*(point.y-previous.y);
            float length=std::sqrt(dx*dx+dy*dy);
            if(length>.001f){
                float nx=-dy/length,ny=.5f*dx/length;
                for(unsigned k=0;k<4;++k){
                    auto& v=q.p[k];
                    v=k<2?previous:point;
                    v.x+=(k&1)?nx:-nx;
                    v.y+=(k&1)?ny:-ny;
                    v.v=offset+(k&1)*span;
                }
                out.push_back(q);
            }
        }
        previous=point;
        connected=true;
    }
}
struct Interface {
    struct Emitter {float x,y,distance,size;unsigned color;};
    std::vector<Emitter> emitters;
    std::vector<LayerQuad> water,effects;
    std::vector<LayerQuad> map;
    unsigned mapPreset=1;
    void mapMode(unsigned mode){
        mapPreset=mode;
        // The game continues emitting shrinking tiles and icons after Off.
        if(mode==2)map.clear();
    }
    std::vector<Widget> sprites;
    // Regular RGBA panels use linear rows, including atlas subregions.
    // Disc adapters that issue guest commands can use NineSlice::draw directly.
    using Panel=engine::ui::NineSlice<std::shared_ptr<const Texture>>;
    bool panel(const Panel& style,engine::ui::Rect bounds,unsigned layer,
               unsigned color=0x80808080,engine::ui::Transform transform={}){
        auto first=sprites.size();
        if(first>=8192 || layer>=8)return false;
        bool valid=true;
        auto emit=[&](const auto& image,engine::ui::Rect dst,engine::ui::Rect src){
            if(!image || src.left<0 || src.top<0 || src.right>image->width || src.bottom>image->height){
                valid=false;
                return;
            }
            sprites.push_back({image,color,dst.left,dst.top,src.left,src.top,
                dst.right,dst.bottom,src.right,src.bottom,0,0,2048,2048,layer,false,false,true});
        };
        if(style.draw(bounds,emit,transform,{},8192-first) && valid)return true;
        sprites.resize(first);
        return false;
    }
    // Text arrives in logical coordinates. A run is atomic so a full
    // frame never leaves half a prompt visible. Atlas ownership travels
    // with the frame, independently of the next font selection.
    bool text(std::span<const Widget> glyphs,const std::shared_ptr<const Texture>& atlas){
        if(glyphs.empty())return true;
        if(!atlas || sprites.size()>8192 || glyphs.size()>8192-sprites.size())return false;
        for(auto glyph:glyphs){
            glyph.label=true;
            glyph.image=atlas;
            sprites.push_back(std::move(glyph));
        }
        return true;
    }
    // Panels are replayed in reverse. Arena results can submit the shadow
    // before its ink, either per glyph or as a separate line. Correct only
    // displaced copies from the same text layer and clipping rectangle.
    void orderArenaText(){
        for(size_t i=0;i<sprites.size();++i){
            auto& ink=sprites[i];
            if(!ink.label || !ink.image || !(ink.color&0xffffffu))continue;
            for(size_t j=i;j && i-j<128;){
                auto& shadow=sprites[--j];
                if(!shadow.label || shadow.layer!=ink.layer || shadow.image!=ink.image)break;
                if((shadow.color&0xffffffu) || !(shadow.color>>24) ||
                   shadow.u!=ink.u || shadow.v!=ink.v || shadow.U!=ink.U || shadow.V!=ink.V ||
                   shadow.left!=ink.left || shadow.right!=ink.right ||
                   shadow.top!=ink.top || shadow.bottom!=ink.bottom)continue;
                float dx=shadow.x-ink.x,dy=shadow.y-ink.y;
                // Arena offsets the shadow by four screen pixels. The US
                // interface stores two horizontal units per screen pixel.
                if(dx<=0 || dy<=0 || dx>8 || dy>6 ||
                   std::abs(shadow.X-ink.X-dx)>1 || std::abs(shadow.Y-ink.Y-dy)>1)continue;
                std::swap(ink,shadow);
                break;
            }
        }
    }
    // Inclusive field scissors can overlap the lower border by one or
    // two progressive rows. Selection panels also use tinted modulation.
    // Require contiguous coverage at both seams, including the end caps.
    static void clipPanelFill(Widget& fill, std::span<const Widget> preceding,
                              float w, float h) {
        if(fill.label || !(fill.color>>24) || (fill.color>>24)>=128 ||
           fill.y+h>=fill.bottom-1.f || fill.Y+h<=fill.bottom)return;
        const float left=std::max(fill.x+w,float(fill.left));
        const float right=std::min(fill.X+w,float(fill.right));
        if(left>=right)return;
        float upper=right;
        float lower[2]={right,right};
        // The panel builder emits each horizontal strip left to right.
        // Bound the lookback even for large or malformed sprite lists.
        for(unsigned n=0;n<128 && !preceding.empty();++n){
            auto tile=preceding.back();
            preceding=preceding.first(preceding.size()-1);
            if(tile.label || tile.color!=fill.color || tile.layer!=fill.layer)break;
            if(!tile.progressive())continue;
            float l=std::max(tile.x+w,float(tile.left)),r=std::min(tile.X+w,float(tile.right));
            float t=std::max(tile.y+h,float(tile.top)),b=std::min(tile.Y+h,float(tile.bottom));
            if(l>=r || t>=b)continue;
            if(b==fill.y+h && r>=upper)upper=std::min(upper,l);
            for(unsigned rows=1;rows<=2;++rows){
                const float seam=float(fill.bottom)-rows;
                if(seam<=fill.y+h)break;
                auto& covered=lower[rows-1];
                if(t==seam && b>fill.bottom && r>=covered)covered=std::min(covered,l);
                if(upper<=left && covered<=left){fill.bottom-=rows;return;}
            }
        }
    }
    // Hover draws a coloured icon followed by a dense grid of
    // displaced silhouettes. Replace only that grid with one shadow.
    void compactHighlights(bool inventory){
        // Shop lists have no turntable. Require the complete 10x10
        // stencil there so ordinary repeated UI sprites stay intact.
        constexpr unsigned side=10, copies=side*side;
        if(sprites.size()<(inventory?26u:copies+1))return;
        std::size_t write=0;
        for(std::size_t i=0;i<sprites.size();){
            if(write!=i)sprites[write]=sprites[i];
            const auto& icon=sprites[write++];
            ++i;
            if(sprites.size()-i<(inventory?25u:copies))continue;
            if(icon.label || !icon.image || icon.image->width<=1 || icon.image->height<=1)continue;
            // Both screens can clip the stencil one field pixel short of the
            // item's right edge. All stencil copies must share that clip.
            const auto right=sprites[i].right;
            if(right!=icon.right && right+2!=icon.right)continue;
            auto end=i;
            while(end<sprites.size()){
                auto& s=sprites[end];
                if(s.label || s.layer!=icon.layer || s.image!=icon.image ||
                   s.X-s.x!=icon.X-icon.x || s.Y-s.y!=icon.Y-icon.y ||
                   std::abs(s.x-icon.x)>16 || std::abs(s.y-icon.y)>16 ||
                   s.left!=icon.left || s.top!=icon.top || s.right!=right || s.bottom!=icon.bottom)break;
                if(!inventory){
                    const auto index=end-i;
                    // PAL rounds some adjacent columns to the same X.
                    // Compare each row with the first, allowing repeated
                    // coordinates on either axis after field rounding.
                    const auto column=index%side;
                    if(s.x!=sprites[i+column].x || s.y!=sprites[end-column].y ||
                       (column && s.x<sprites[end-1].x) || (index && s.y<sprites[end-1].y))break;
                }
                ++end;
                if(!inventory && end-i==copies)break;
            }
            if(end-i<(inventory?25u:copies))continue;
            if(!inventory && (sprites[end-1].y==sprites[i].y || sprites[end-1].x==sprites[i].x))continue;
            auto shadow=icon;
            shadow.right=right;
            shadow.x+=2;shadow.X+=2;shadow.y+=2;shadow.Y+=2;shadow.color=0x40000000u;
            sprites[write++]=std::move(shadow);
            i=end;
        }
        sprites.resize(write);
    }
    // The shop splits its two backing tiles across separate layers, even on Sell.
    bool merchantBackdrop(float width,float height)const{
        bool counter=false,arch=false;
        for(const auto& q:sprites){
            if(q.label || !q.image || 2*q.image->width!=width || q.X-q.x!=width)continue;
            counter|=!q.layer && q.x==-width && q.Y-q.y>1.4f*height && q.y<0 && q.y>-.8f*height && q.Y>=height-2;
            arch|=q.layer==1 && q.x==0 && q.Y-q.y>=1.9f*height;
        }
        return counter && arch;
    }
    // The two halves of the equipment screen share a layer. Detect the
    // full-height turntable and the adjacent item panel in logical space.
    bool turntable(float width,float height) const {
        bool left=false,right=false;
        for(auto& q:sprites){
            if(q.layer || q.label || !q.image || q.X-q.x<.94f*width)continue;
            left|=q.x<-.9f*width && q.Y-q.y>1.45f*height;
            right|=std::abs(q.x)<.08f*width && q.Y-q.y>1.85f*height;
        }
        return left && right;
    }
};
// Immutable transfer of presentation data, including the matching poses.
// No platform resource or game memory is borrowed by the consumer.
struct SceneLayer : Interface {
    ModelFrame models{};
    std::uint64_t serial{};
    unsigned dropped{},detached{};
    unsigned decodedPixels{},outputHeight{};
    // Authored screen effects are submitted with the UI. Simulation
    // particles are sampled separately and cannot signal UI completion.
    unsigned authoredEffects{};
    struct Counts { unsigned map{},effects{},widgets{}; } last,prefix;
    bool restarted{};
    // A refresh can contain the tail of one list and a new one. Require
    // two HUDs and two authored passes before dropping the older tail.
    bool repeatedLayout(float height)const{
        if(!prefix.effects || prefix.effects>=effects.size() || !prefix.widgets ||
           prefix.widgets>=sprites.size() || dropped || height<=0)return false;
        if(!map.empty() && (!prefix.map || prefix.map>=map.size()))return false;
        auto hud=[height](const Widget& q){return q.isHud(height);};
        auto split=sprites.begin()+prefix.widgets;
        return std::any_of(sprites.begin(),split,hud) && std::any_of(split,sprites.end(),hud);
    }
};
template<class List> struct FrameMailbox {
    std::mutex lock;
    List slots[8];
    std::uint64_t serial{};
    std::uint64_t publish(List& list){
        // Reverse depth. Keep equal-depth cells in simulation order.
        if(list.water.size()>1)std::stable_sort(list.water.begin(),list.water.end(),
            [](const auto& a,const auto& b){return a.depth<b.depth;});
        std::lock_guard guard(lock);
        list.serial=++serial;
        slots[serial%8]=std::move(list);
        list={};
        return serial;
    }
    List take(std::uint64_t key){
        std::lock_guard guard(lock);
        auto& src=slots[key%8];
        if(!key || src.serial!=key)return {};
        List result=std::move(src);src={};
        return result;
    }
};
// Only sort the simulated billboard range. The producer owns the order
// of authored overlays and ribbons. Additive quads have a separate pass.
inline void orderParticles(std::span<LayerQuad> batch){
    if(std::all_of(batch.begin(),batch.end(),[](const auto& q){return q.additive;}))return;
    auto end=std::stable_partition(batch.begin(),batch.end(),[](const auto& q){return !q.additive;});
    std::stable_sort(batch.begin(),end,[](const auto& a,const auto& b){return a.depth<b.depth;});
}
struct Particle {
    float origin[3],velocity[3],acceleration[3],tint[4],fade[4];
    float radius,growth,u[2],v[2];
    bool additive=true;
    void sample(float age,const float (&basis)[16],const std::shared_ptr<const Texture>& image,
                Interface& target)const{
        if(!image || !(age>=0) || !std::isfinite(age))return;
        if(target.effects.size()>=8192)return;
        auto& effects=target.effects;
        unsigned color=0;
        for(unsigned k=0;k<4;++k){
            float c=tint[k]+age*fade[k];
            if(!std::isfinite(c))return;
            color|=unsigned(std::clamp(c,0.f,255.f))<<(8*k);
        }
        if(!(color>>24))return;
        float xyzw[4];
        for(unsigned k=0;k<4;k++){
            float coord=basis[12+k];
            for(unsigned a=0;a<3;a++){
                float initial=origin[a];
                float speed=velocity[a];
                float acc=acceleration[a];
                coord+=(initial+age*(speed+age*acc))*basis[a*4+k];
            }
            xyzw[k]=coord;
        }
        float d=xyzw[3];
        if(!std::isfinite(xyzw[2]) || !(d>1 && d<10000))return;
        float x=xyzw[0]/d,y=xyzw[1]/d;
        float size=(radius+age*growth)/d;
        if(!(std::abs(x)<1500 && std::abs(y)<800 && size>0 && size<512))return;
        // Keep simulation distance and radiance before sprite expansion.
        auto& emitters=target.emitters;
        if(additive && emitters.size()<1024 && size>1 && (color>>24)>=8)
            emitters.push_back({x,y,d,size,color});
        // Offscreen lights can still illuminate the scene. Skip only the
        // sprite outside both editions' logical half extents.
        if(std::abs(x)>640+size || std::abs(y)>256+size*.5f)return;
        auto texture=image;
        auto& q=effects.emplace_back();
        q.image=std::move(texture);q.additive=additive;
        q.depth=std::clamp(xyzw[2]/d*16.f/65535.f,0.f,1.f);
        for(unsigned k=0;k<4;k++){
            float u=this->u[k&1],v=this->v[k>>1];
            q.p[k]={x+(k&1?size:-size),y+(k&2?size:-size)*.5f,u,v,color};
        }
    }
};
struct Effects {
    bool lights,shadows,reflections,mist;
    // The same material lookup and projection are used for the colour and
    // caster passes. Neither pass needs an emulated draw list.
    template<class Batch,class Resolve>
    unsigned illuminate(lighting::Frame& f,float w,float h,float focal,Interface& list,
                        std::span<const lighting::Light> fixtures,std::span<lighting::Flame> flames,
                        std::span<const Batch> batches,Resolve material)const{
        if(!f.ready || !(w>0 && h>0 && focal>0))return 0;
        std::array<lighting::Light,1024> sparks;
        unsigned sparkCount=0;
        if(lights)for(auto& e:list.emitters){
            auto p=f.camera.unproject({e.x/w,e.y/h,e.distance});
            Vec c{float(e.color&255),float((e.color>>8)&255),float((e.color>>16)&255)},power;
            float radius=std::clamp(e.size*e.distance/focal*6,18.f,96.f);
            if(p.finite() && lighting::radiance(c,(e.color>>24)/128.f,radius,power))
                sparks[sparkCount++]={p,power,radius};
            if(sparkCount==sparks.size())break;
        }
        if(lights && !fixtures.empty()){
            // Reserve at least half of the budget for moving spell and particle lights.
            std::array<std::pair<float,unsigned>,512> nearby;
            unsigned used=0;
            for(unsigned i=0;i<fixtures.size() && i<flames.size();i++){
                auto d=fixtures[i].position-f.focus;
                if(d.dot(d)<240*240 && used<nearby.size())nearby[used++]={d.dot(d),i};
            }
            std::sort(nearby.begin(),nearby.begin()+used);
            for(unsigned n=0;n<used;n++){
                auto id=nearby[n].second;
                auto light=fixtures[id];
                auto local=f.camera.pose.inverseRigid(light.position);
                bool seen=local.z>1 && std::abs(local.x*f.camera.fx)<local.z*.9f &&
                          std::abs(local.y*f.camera.fy)<local.z*.9f && list.emitters.size()<1024;
                bool burning=false;
                if(seen)for(unsigned j=0;j<sparkCount;j++){
                    auto& s=sparks[j];
                    auto delta=s.position-light.position;
                    if(delta.dot(delta)<18*18 && s.color.x>s.color.z*1.4f && s.color.y>s.color.z){
                        burning=true;break;
                    }
                }
                float intensity=flames[id].observe(burning,seen);
                if(!intensity)continue;
                light.color=light.color*intensity;
                light.shadow=flames[id].tracked && seen;
                f.add(light);
                if(f.count>=(f.map.economy?2u:8u))break;
            }
        }
        const unsigned fixed=f.count;
        for(unsigned i=0;i<sparkCount;i++)f.transient(sparks[i],fixed);
        if(!(shadows || reflections) || batches.empty() || !f.map.budget)return 0;
        // Only geometry is independent. Material resolution can evict earlier
        // textures, and overlapping writes and the map budget are ordered.
        struct Corner { Vec position; lighting::Map::Coverage bounds; bool valid; };
        static thread_local std::vector<Corner> scratch;
        static thread_local std::vector<unsigned> offsets;
        constexpr auto capacity=std::extent_v<decltype(batches[0].corners)>;
        unsigned casts=0;
        for(std::size_t first=0;first<batches.size() && f.map.budget;){
            auto strips=batches.subspan(first,std::min<std::size_t>(1024,batches.size()-first));
            first+=strips.size();
            offsets.resize(strips.size());
            unsigned size=0;
            for(unsigned k=0;k<strips.size();++k){
                offsets[k]=size;
                if(!strips[k].sky && strips[k].count<=capacity)size+=strips[k].count;
            }
            scratch.resize(size);
            // Capture the submitting thread's storage, never worker TLS.
            auto* points=scratch.data();
            auto* starts=offsets.data();
            auto prepare=[&](std::size_t k) noexcept {
                auto& b=strips[k];
                if(b.sky || b.count>capacity || !b.count)return;
                auto* p=points+starts[k];
                for(unsigned i=0;i<b.count;i++){
                    Vec world;
                    p[i].valid=f.fromClip(b.corners[i].clip,w,h,world);
                    if(!p[i].valid)continue;
                    p[i].position=f.map.project(world);
                    if(i>=2 && !b.corners[i].restart && p[i-1].valid && p[i-2].valid)
                        p[i].bounds=f.map.coverage(p[i-2].position,p[i-1].position,p[i].position);
                }
            };
            if(size>=2048)engine::sharedRanges().run(strips.size(),prepare,8);
            else for(unsigned k=0;k<strips.size();++k)prepare(k);
            for(unsigned k=0;k<strips.size() && f.map.budget;++k){
                auto& b=strips[k];
                if(b.sky)continue;
                auto surface=material(b.material);
                if(b.count>capacity || b.count<3)continue;
                auto image=surface.image;
                bool masked=surface.masked && !b.opaqueSkin;
                auto* p=points+starts[k];
                champions::Vertex tex[capacity]{};
                for(unsigned i=0;i<b.count;i++){
                    if(!p[i].valid)continue;
                    if(image.w && image.h){
                        tex[i].u=std::min(.999999f,b.corners[i].texU(image.w));
                        tex[i].v=std::min(.999999f,b.corners[i].texV(image.h));
                    }
                    if(i<2 || b.corners[i].restart || !p[i-1].valid || !p[i-2].valid)continue;
                    ++casts;
                    auto bounds=p[i].bounds;
                    if(!bounds.cost || bounds.cost>f.map.budget)continue;
                    f.map.raster(p[i-2].position,p[i-1].position,p[i].position,bounds,
                                 {96,90,85},image,&tex[i-2],&tex[i-1],&tex[i],masked);
                }
            }
        }
        return casts;
    }
    template<class Build> void waterPass(const lighting::Frame& f,float w,float h,Interface& list,Build build)const{
        auto shadeWater=[&](std::size_t index) noexcept {
            auto& q=list.water[index];
            Vec pos[4];
            bool visible=true;
            for(unsigned k=0;k<4;k++){
                auto& v=q.p[k];
                float z=v.z*65535.f-f.bias;
                if(!(z>0)){visible=false;break;}
                pos[k]=f.camera.unproject({v.x/w,v.y/h,f.scale/z});
                if(!pos[k].finite()){visible=false;break;}
            }
            if(!visible)return;
            for(unsigned start=0;start<2;start++){
                render::Triangle tri{};
                for(unsigned i=0;i<3;i++)tri.p[i].color=std::bit_cast<std::array<std::uint8_t,4>>(q.p[start+i].color);
                f.shade(tri,w,h,true,lights,shadows,reflections,mist,pos+start,true,start?2:0);
                for(unsigned i=start?2:0;i<3;i++)q.p[start+i].color=std::bit_cast<unsigned>(tri.p[i].color);
            }
        };
        if(list.water.size()>=1024){
            engine::sharedRanges().overlap(list.water.size(),shadeWater,build);
        }else{
            for(std::size_t i=0;i<list.water.size();++i)shadeWater(i);
            build();
        }
    }
};
// Window-only scheduling. Never delay simulation to synthesize a frame.
// Skip stale presents only while another picture is already in the queue.
struct PresentationClock {
    std::uint64_t last{},skipped{};
    unsigned tick{};
    bool select(std::uint64_t now,unsigned frame,unsigned queued,unsigned hz){
        bool continuous=frame==tick+1;
        tick=frame;
        if(continuous && last && now>=last && hz && queued>=2 && queued<=3 &&
           now-last<1000000000ull/hz){
            ++skipped;
            return false;
        }
        last=now;
        return true;
    }
};
struct Frame {
    unsigned w{},h{},outputHeight{},sky{},world{},actors{};
    PlayerStatus status[4]{};
    bool centeredMap{};
    unsigned sprites{},interfaceStart{},glowStart{},panelStart{},foreground{},mapEnd{};
    float scale{},bias{};
    unsigned hazeTint{},backgroundRGB{};
    bool gpuLight{};
    void packLighting(const lighting::Frame& light,unsigned flags,unsigned cascades){
        if(!light.ready || !texels.empty() || !light.camera.valid())return;
        auto& map=light.map;
        unsigned side=map.samples.empty()?0u:unsigned(map.side);
        if(side>384 || map.samples.size()!=side*side)return;
        using Lighting=engine::render::gpu::Lighting;
        // Keep only the point list's storage across submissions. Staged
        // lighting is copied into texels here and never escapes this call.
        static thread_local std::vector<Lighting::Point> points;
        Lighting data;
        data.points.swap(points);
        data.points.clear();
        data.cascades=cascades;
        auto vec=[](Vec v){return Lighting::Triple{v.x,v.y,v.z};};
        data.side=side;data.scale=light.scale;data.bias=light.bias;
        auto& cam=light.camera;
        data.eye=vec(cam.pose.origin);data.right=vec(cam.pose.x*(1.f/cam.fx));
        data.down=vec(cam.pose.y*(1.f/cam.fy));data.forward=vec(cam.pose.z);
        data.sun=vec(light.sun);data.focus=vec(light.focus);data.origin=vec(map.basis.origin);
        float scaleXY=map.economy?.5f:1.f;
        data.x=vec(map.basis.x*scaleXY);data.y=vec(map.basis.y*scaleXY);data.z=vec(map.basis.z);
        if(light.sky.valid()){data.ambient=vec(light.sky.ambient);data.direct=vec(light.sky.direct);}
        for(unsigned i=0;i<std::min(light.count,map.economy?4u:16u);i++){
            auto& p=light.points[i];
            data.points.push_back({vec(p.position),vec(p.color),p.radius,p.shadow});
        }
        gpuLight=data.pack<true>(texels,flags,map.samples,[](const auto& s) noexcept {
            auto byte=[](float c){return unsigned(std::clamp(c,0.f,255.f));};
            return Lighting::Sample{s.z,byte(s.color.x)|(byte(s.color.y)<<8)|(byte(s.color.z)<<16)};
        });
        data.points.swap(points);
    }
    bool failed{},direct{};
    float presentationGain=1;
    unsigned detached{},dropped{};
    enum Coverage : unsigned {hud=1,automap=2,overlays=4};
    unsigned coverage{};
    bool gameplay{};
    bool sameWorld(const Frame& old)const{
        return gameplay && old.gameplay && direct && old.direct && world && old.world && zone &&
               !failed && !old.failed && !dropped && !old.dropped && w==old.w && h==old.h &&
               outputHeight==old.outputHeight && epoch==old.epoch && zone==old.zone;
    }
    static bool readLayers(const SceneLayer& list,unsigned width,unsigned height,unsigned& mask){
        mask=0;
        if(list.turntable(float(width),float(height)) || list.merchantBackdrop(float(width),float(height)))return false;
        if(!list.map.empty())mask|=automap;
        if(list.authoredEffects)mask|=overlays;
        for(const auto& q:list.sprites){
            if(q.label || !q.image)continue;
            // Fullscreen fades and replacement panels own their own timing.
            if(q.X-q.x>=1.8f*width && q.Y-q.y>=1.7f*height)return false;
            if(q.isHud(float(height)))mask|=hud;
        }
        return true;
    }
    bool missingLayers(unsigned incoming)const{
        const unsigned lost=coverage & ~incoming;
        return (lost&hud) && (lost&(automap|overlays));
    }
    // Check the detached list before expanding the current world. The
    // previous frame must be a complete, immediately adjacent gameplay frame.
    bool deferLayers(const SceneLayer& list,unsigned width,unsigned height,
                     std::uint64_t next,unsigned generation,std::uint64_t area)const{
        if(!list.serial || !list.detached || list.dropped ||
           (!list.map.empty() && list.authoredEffects))return false;
        if(!direct || !gameplay || !world || !zone || failed || dropped || tick+1!=next ||
           epoch!=generation || zone!=area || width!=w || height!=h || outputHeight!=list.outputHeight)return false;
        unsigned incoming;
        return readLayers(list,width,height,incoming) && missingLayers(incoming);
    }
    bool splitAfter(const Frame& old)const{
        if(!sameWorld(old) || !detached || tick!=old.tick+1)return false;
        // Missing a single optional layer is legal. Hold only a concurrent
        // loss. The retained tick cannot match again on the next refresh.
        // A partial effects list can arrive before both the HUD and map.
        return old.missingLayers(coverage);
    }
    using Range=engine::presentation::Range;
    std::uint64_t zone{},tick{},epoch{};
    std::vector<Range> motion;
    void track(std::uint64_t key,unsigned first){
        if(first<vertices.size())motion.push_back({key,first,unsigned(vertices.size())-first});
    }
    SceneQueue queue;
    std::vector<Vtx> vertices;
    struct Edge {float depth;unsigned first;};
    std::vector<Edge> edges;
    std::vector<unsigned> texels;
    std::unordered_map<std::uint64_t,unsigned> offsets;
    // Clearing an unordered_map retains buckets but frees every node.
    // Recycle a bounded set of empty bindings on this render thread. Both
    // fields are integers and both are overwritten before reinsertion.
    struct SpareBindings {
        std::array<decltype(offsets)::node_type,512> nodes;
        unsigned count{};
    };
    static SpareBindings& spares(){
        static thread_local SpareBindings pool;
        return pool;
    }
    void clear(){
        presentationGain=1;
        backgroundRGB=hazeTint=sprites=interfaceStart=0;w=h=outputHeight=sky=world=actors=0;failed=direct=gpuLight=false;detached=dropped=0;
        motion.clear();centeredMap=false;mapEnd=0;coverage=0;gameplay=false;zone=tick=epoch=0;
        queue.elements.clear();vertices.clear();texels.clear();edges.clear();
        auto& pool=spares();
        while(!offsets.empty() && pool.count<pool.nodes.size())
            pool.nodes[pool.count++]=offsets.extract(offsets.begin());
        offsets.clear();
    }
    unsigned bind(std::uint64_t key,render::Image image){
        if(auto it=offsets.find(key);it!=offsets.end())return it->second;
        auto n=image.rgba.size();
        if(!image.w || !image.h || image.w>2048 || image.h>2048 ||
           n!=image.w*image.h || texels.size()+1+n>wordLimit){failed=true;return 0;}
        unsigned at=unsigned(texels.size());
        auto& pool=spares();
        if(pool.count){
            auto& node=pool.nodes[--pool.count];
            node.key()=key;
            node.mapped()=at;
            offsets.insert(std::move(node));
        }else offsets.emplace(key,at);
        texels.resize(at+n+1);
        texels[at]=image.w|(image.h<<16);
        std::memcpy(texels.data()+at+1,image.rgba.data(),4*n);
        return at;
    }
    // HUD anchors use normalized coordinates inside the active viewport.
    // Split only in empty gutters so adjacent tiles and glyphs stay together.
    void layoutInterface(int percent,bool contrast,unsigned filter=0,float aspect=0,bool scalable=false){
        if(!direct || panelStart>=vertices.size())return;
        for(auto& v:std::span(vertices).subspan(panelStart)){
            if(v.texture&0x10000000u)continue;
            if(v.texture&0x20000000u){
                if(scalable){v.texture|=0x2e000000u;continue;}
                if(contrast)v.texture|=0x02000000u;
            }else if(filter==3)v.texture|=0x0c000000u;
            if(filter==1)v.texture|=0x04000000u;
            if(filter==2)v.texture|=0x08000000u;
        }
        // Ultrawide gameplay expands the camera. Preserve the width of
        // each HUD group relative to display height, anchored to its corner.
        const float fit=aspect>16.f/9 ? (16.f/9)/aspect : 1.f;
        if(percent==100 && fit==1)return;
        const float zoom=std::clamp(percent,75,150)*.01f;
        auto hud=std::span(vertices).subspan(panelStart);
        if(hud.size()%6)return;
        if(!gameplay){
            // Keep the original turntable and any full-screen backdrops in
            // place. Fit the foreground as one unit, including its cursor,
            // highlight and tooltip. Never scale individual lines of text.
            if(mapEnd<panelStart || mapEnd>vertices.size())return;
            auto menu=std::span(vertices).subspan(mapEnd);
            if(menu.empty() || menu.size()%6)return;
            auto backdrop=[](auto q){
                return std::abs(q[0].x-q[2].x)>1.8f && std::abs(q[0].y-q[2].y)>1.7f;
            };
            float l=1,r=-1,b=1,t=-1;
            bool labels=false;
            for(size_t i=0;i<menu.size();i+=6){
                auto q=menu.subspan(i,6);
                if(backdrop(q))continue;
                labels|=bool(q[0].texture&0x20000000u);
                for(auto& v:q){
                    l=std::min(l,v.x);r=std::max(r,v.x);
                    b=std::min(b,v.y);t=std::max(t,v.y);
                }
            }
            if(!labels || r<=l || t<=b)return;
            float s=std::min({zoom,2.f/(r-l),2.f/(t-b)});
            auto offset=[](float a,float b,float factor){
                return std::max(-1-a*factor,std::min(1-b*factor,(a+b)*.5f*(1-factor)));
            };
            float x=offset(l,r,s*fit),y=offset(b,t,s);
            for(size_t i=0;i<menu.size();i+=6){
                auto q=menu.subspan(i,6);
                if(!backdrop(q))for(auto& v:q){v.x=v.x*s*fit+x;v.y=v.y*s+y;}
            }
            return;
        }
        auto transform=[&](std::span<Vtx> group,float x,float y){
            for(auto& v:group){v.x=x+(v.x-x)*zoom*fit;v.y=y+(v.y-y)*zoom;}
        };
        // The map can contain thousands of quads and move as the world
        // scrolls. Pin the entire layer independently of the status panels.
        if(mapEnd>panelStart && mapEnd<=vertices.size()){
            const float anchor=centeredMap?0.f:.96f;
            transform(hud.first(mapEnd-panelStart),anchor,anchor);
            hud=hud.subspan(mapEnd-panelStart);
        }
        constexpr unsigned maxTiles=512;
        if(hud.empty() || hud.size()>6*maxTiles)return;
        // Join adjacent tiles and labels in both axes. Never let an unrelated
        // message across the middle of the viewport move a corner panel.
        struct Rect {
            float l=1,r=-1,b=1,t=-1;
            void include(float x,float y){
                l=std::min(l,x);r=std::max(r,x);b=std::min(b,y);t=std::max(t,y);
            }
            bool touches(const Rect& other)const{
                return l<=other.r+.025f && other.l<=r+.025f &&
                       b<=other.t+.025f && other.b<=t+.025f;
            }
        };
        const unsigned count=unsigned(hud.size()/6);
        // Scaled HUDs have at most 512 tiles after excluding the map.
        static thread_local std::array<Rect,maxTiles> rects;
        static thread_local std::array<unsigned,maxTiles> parent;
        auto root=[&](unsigned i){
            while(i!=parent[i]){parent[i]=parent[parent[i]];i=parent[i];}
            return i;
        };
        for(unsigned i=0;i<count;++i){
            rects[i]=Rect{};
            parent[i]=i;
            for(auto& v:hud.subspan(6*i,6))rects[i].include(v.x,v.y);
            for(unsigned j=0;j<i;++j)if(rects[i].touches(rects[j])){
                auto a=root(i),b=root(j);
                parent[std::max(a,b)]=std::min(a,b);
            }
        }
        for(unsigned i=0;i<count;++i){
            auto& bounds=rects[root(i)];
            bounds.include(rects[i].l,rects[i].b);bounds.include(rects[i].r,rects[i].t);
        }
        auto anchor=[&](float lo,float hi){
            float edge=hi<0?lo:lo>0?hi:(lo+hi)*.5f;
            if(zoom<=1)return edge;
            return std::clamp(edge,(hi*zoom-1)/(zoom-1),(lo*zoom+1)/(zoom-1));
        };
        for(unsigned i=0;i<count;++i){
            auto box=rects[root(i)];
            if((box.r-box.l)*zoom>=2 || (box.t-box.b)*zoom>=2)continue;
            transform(hud.subspan(6*i,6),anchor(box.l,box.r),anchor(box.b,box.t));
        }
    }
    using UiImages=std::unordered_map<const Texture*,const Texture*>;
    void appendInterface(const Interface& list,const UiImages* replacements=nullptr){
        centeredMap=list.mapPreset==0;
        interfaceStart=unsigned(vertices.size());
        // Common page sets fit entirely in local storage. Larger menus
        // can spill to the heap but never retain pointers into another list.
        std::byte scratch[4096];
        std::pmr::monotonic_buffer_resource arena(scratch,sizeof scratch);
        std::pmr::unordered_map<const Texture*,unsigned> images(&arena);
        // Consecutive tiles usually share one page. Cache only within
        // this submission, before applying the per-draw surface flags.
        const Texture* lastPage=nullptr;
        unsigned lastBinding=0;
        auto layer=[&](const LayerQuad& q,bool map,unsigned tag=0){
            if(!q.image || !q.image->width || !q.image->height || !std::isfinite(q.depth))return;
            for(auto& p:q.p)if(!std::isfinite(p.x) || !std::isfinite(p.y) ||
                !std::isfinite(p.z) || !std::isfinite(p.u) || !std::isfinite(p.v))return;
            if(vertices.size()+6>vertexLimit){++dropped;return;}
            if(map){
                // Both the centered automap and corner map share this layer.
                // Cull only quads entirely outside the viewport.
                auto outside=[&](auto test){return std::all_of(std::begin(q.p),std::end(q.p),test);};
                if(outside([&](auto& p){return p.x < -float(w);}) ||
                   outside([&](auto& p){return p.x > float(w);}) ||
                   outside([&](auto& p){return p.y < -float(h);}) ||
                   outside([&](auto& p){return p.y > float(h);}))return;
            }
            if(lastPage!=q.image.get()){
                auto [it,fresh]=images.try_emplace(q.image.get(),0);
                if(fresh){
                    it->second=bind(0xc0000000u+unsigned(images.size()),q.image->image());
                    // The WORLD blend byte supplies coverage for RGB-only ripple
                    // maps. Leave all authored masks and other sprite uses intact.
                    if(tag && std::none_of(q.image->rgba.begin(),q.image->rgba.end(),[](auto& c){return c[3]!=0;})){
                        using Binding=engine::render::gpu::Surface;
                        // W_LAVA2.LMP / lava2.tex on both discs. A WORLD ripple
                        // grid alone does not imply a transmitting water surface.
                        const bool lava=q.image->width==64 && q.image->height==64 &&
                            engine::render::ContentKey::texture(q.image->image())==0x640b5178b1819090ull;
                        it->second|=lava?Binding::unlitRipple:Binding::vertexOpacity;
                    }
                }
                lastPage=q.image.get();
                lastBinding=it->second;
            }
            auto binding=tag?(lastBinding|tag):(lastBinding&0xffffffu);
            if(failed)return;
            auto vertex=[&](const LayerQuad::Corner& p){
                return Vtx{p.x/w,-p.y/h,p.z?p.z:q.depth,1,p.u/q.image->width,p.v/q.image->height,p.color,binding};
            };
            const auto b=vertex(q.p[1]),c=vertex(q.p[2]);
            vertices.insert(vertices.end(),{vertex(q.p[0]),b,c,c,b,vertex(q.p[3])});
            ++sprites;
        };
        // Fractional coverage is blended after opaque depth writes.
        // Merge cutout edges and water in far-to-near reverse depth order.
        // Reserve room for HUD and effects before adding optional edge work.
        auto reserve=6ull*(list.water.size()+list.effects.size()+list.map.size()+list.sprites.size());
        if(vertices.size()+reserve+3ull*edges.size()>vertexLimit){
            for(auto& e:edges)for(unsigned i=0;i<3;i++)vertices[e.first+i].texture|=engine::render::gpu::Surface::singlePass;
            edges.clear();
        }
        std::stable_sort(edges.begin(),edges.end(),[](auto a,auto b){return a.depth<b.depth;});
        auto edge=edges.begin();
        auto blendUntil=[&](float z){
            while(edge!=edges.end() && edge->depth<=z){
                unsigned at=edge++->first;
                for(unsigned i=0;i<3;i++){
                    auto copy=vertices[at+i];
                    vertices.push_back(copy);
                }
            }
        };
        for(auto& q:list.water){blendUntil(q.depth);layer(q,false,engine::render::gpu::Surface::ripple);}
        blendUntil(1.f);
        for(auto& q:list.effects)if(!q.additive)layer(q,false);
        glowStart=unsigned(vertices.size());
        for(auto& q:list.effects)if(q.additive)layer(q,false);
        panelStart=unsigned(vertices.size());
        // The inventory builds its backdrop after the turntable model.
        // Submit the rear panels first and keep labels above the model.
        const bool merchant=direct && list.merchantBackdrop(float(w),float(h));
        const bool inventory=direct && list.turntable(float(w),float(h));
        auto panel=[&](const Widget& source){
            auto q=source;
            const bool fields=direct && q.progressive();
            if(fields)Interface::clipPanelFill(q,std::span(list.sprites).first(&source-list.sprites.data()),w,h);
            if(q.x==q.X || q.y==q.Y || !q.image || vertices.size()+6>vertexLimit)return;
            // Reconstruct progressive boundaries once for every tile.
            // Preserve the same shared edge after clipping or scaling.
            auto align=[&](float n){return q.compactDrop || q.linearPanel?n:std::round(n);};
            float x=align(q.x)+w,y=align(q.y)+h;
            float X=align(q.X)+w,Y=align(q.Y)+h;
            if(x==X || y==Y)return;
            // Overlap the backing tile beneath the transparent final row
            // of the header. The stock list and the cursor stay in place.
            if(merchant && !q.layer && x==0 && X==w && Y>=2*h && y>0 && y<h)
                y-=2;
            float l=std::max(float(q.left),std::min(x,X)),r=std::min(float(q.right),std::max(x,X));
            float t=std::max(float(q.top),std::min(y,Y)),b=std::min(float(q.bottom),std::max(y,Y));
            if(l>=r || t>=b)return;
            const Texture* page=q.image.get();
            if(replacements && replacements->contains(page))page=replacements->at(page);
            auto [it,fresh]=images.try_emplace(page,0);
            if(fresh)it->second=bind(0xc0000000u+unsigned(images.size()),page->image());
            if(failed)return;
            auto vertex=[&](float a,float d){
                auto sample=[](float lo,float hi,float fraction,unsigned size){
                    float p=lo+(hi-lo)*fraction;
                    // Keep magnified atlas tiles out of adjacent icons.
                    if(std::abs(hi-lo)>1 && (std::min(lo,hi)>0 || std::max(lo,hi)<size))
                        p=std::clamp(p,std::min(lo,hi)+.5f,std::max(lo,hi)-.5f);
                    return p/size;
                };
                float u=sample(q.u,q.U,(a-x)/(X-x),q.image->width);
                float v=sample(q.v,q.V,(d-y)/(Y-y),q.image->height);
                // Label coverage has a dedicated sampling rule. Keep the original
                // glyph advances, hit regions and clipping rectangle.
                return Vtx{a/w-1,1-d/h,1,1,u,v,q.color,(it->second&0xffffffu)|(fields && page==q.image.get()?0x01000000u:0u)|(direct && q.label && !q.glyphArt?0x20000000u:0u)};
            };
            // The arch and grid have independently filtered edges. Feather
            // the grid across the disc's one-texel overlap instead of
            // cutting directly between two clamped samples. Leave foreground
            // widgets, clipping and all text coordinates unchanged.
            if(inventory && fields && !q.layer && x==0 && X==w && r==w &&
               Y-y>1.45f*h && r-l>2 && vertices.size()+12<=vertexLimit){
                for(const auto& arch:list.sprites){
                    if(arch.layer || arch.label || !arch.image || arch.x!=-2 ||
                       arch.X-arch.x!=w || arch.Y-arch.y<1.85f*h)continue;
                    auto a=vertex(r-2,t),d=vertex(r-2,b),e=vertex(r,t),g=vertex(r,b);
                    e.color&=0xffffffu;g.color&=0xffffffu;
                    vertices.insert(vertices.end(),{a,e,g,a,g,d});
                    r-=2;
                    break;
                }
            }
            const auto tl=vertex(l,t),br=vertex(r,b);
            vertices.insert(vertices.end(),{tl,vertex(r,t),br,tl,br,vertex(l,b)});
            ++sprites;
        };
        // Layout depth belongs to the UI. Bucket by its eight logical
        // layers, preserving front-to-back order within each layer.
        auto panels=[&](unsigned depth){
            // Widgets are produced front to back, including their backing
            // tiles. Two windows can share a depth. A global text pass
            // would lift the covered window's labels over a modal dialog.
            for(auto i=list.sprites.rbegin();i!=list.sprites.rend();++i)
                if(std::min(i->layer,7u)==depth)panel(*i);
        };
        bool preview=!world && actors;
        if(preview)panels(0);
        foreground=unsigned(vertices.size());
        for(auto it=list.map.rbegin();it!=list.map.rend();++it)layer(*it,true);
        mapEnd=unsigned(vertices.size());
        for(unsigned depth=preview?1:0;depth<8;depth++)panels(depth);
    }
    // With per-corner lighting the next triangle shares two fully converted
    // vertices. Keep strip order, including parity across restart markers.
    template<class Actor,class Attributes>
    void actorStrip(const Actor& actor,unsigned tex,Attributes attributes){
        if(failed || !w || !h || actor.count>std::size(actor.corners))return;
        Vtx strip[std::extent_v<decltype(actor.corners)>];
        const bool edge=engine::render::gpu::Surface::needsEdge(tex);
        for(unsigned i=0;i<actor.count;++i){
            const auto& a=actor.corners[i];
            auto [u,v,color]=attributes(i);
            strip[i]={a.clip[0]/w,-a.clip[1]/h,actor.sky?0.f:a.clip[2]/65535.f,a.clip[3],
                      u,v,std::bit_cast<unsigned>(color),tex};
            if(i<2 || a.restart)continue;
            if(vertices.size()+3>vertexLimit){failed=true;return;}
            unsigned first=i-2+(i&1),second=i-1-(i&1);
            if(edge){
                float z=(float(actor.corners[first].z)+float(actor.corners[second].z)+float(a.z))/(3.f*65535);
                edges.push_back({std::clamp(z,0.f,1.f),unsigned(vertices.size())});
            }
            vertices.push_back(strip[first]);
            vertices.push_back(strip[second]);
            vertices.push_back(strip[i]);
        }
    }
    template<class Actor> void actorTriangle(const render::Triangle& tri,unsigned tex,
                       const Actor& actor,const unsigned (&slots)[3]){
        if(failed || !w || !h)return;
        if(vertices.size()+3>vertexLimit){failed=true;return;}
        if(engine::render::gpu::Surface::needsEdge(tex)){
            float z=(tri.p[0].screen.z+tri.p[1].screen.z+tri.p[2].screen.z)/(3.f*65535);
            if(std::isfinite(z))edges.push_back({std::clamp(z,0.f,1.f),unsigned(vertices.size())});
        }
        // Keep the skinned clip coordinates intact through clipping and
        // interpolation. Quantized screen samples are only for scene probes.
        for(unsigned k=0;k<3;k++){
            const auto& p=tri.p[k];
            const auto& c=actor.corners[slots[k]].clip;
            vertices.push_back({c[0]/w,-c[1]/h,actor.sky?0.f:c[2]/65535.f,c[3],
                p.u,p.v,std::bit_cast<unsigned>(p.color),tex});
        }
    }
    void triangle(const render::Triangle& tri,unsigned tex){
        if(failed || !w || !h)return;
        if(vertices.size()+3>vertexLimit){failed=true;return;}
#if defined(__SSE2__)
        // Reject the whole triangle before appending any vertices. Check
        // all 15 floats by exponent, leaving colour and fog bits untouched.
        const auto& p=tri.p;
        auto load=[](const auto& c){return _mm_setr_ps(c.screen.x,c.screen.y,c.screen.z,c.u);};
        auto x=load(p[0]),y=load(p[1]),z=load(p[2]),v=_mm_setr_ps(p[0].v,p[1].v,p[2].v,0.f);
        auto bad=[](__m128 values){
            const auto exponent=_mm_set1_epi32(0x7f800000);
            return _mm_cmpeq_epi32(_mm_and_si128(_mm_castps_si128(values),exponent),exponent);
        };
        auto invalid=_mm_or_si128(_mm_or_si128(bad(x),bad(y)),_mm_or_si128(bad(z),bad(v)));
        if(_mm_movemask_epi8(invalid))return;

        // One lane per corner. Repeat the third in the unused lane. Keep
        // exact divisions and the original subtraction and clamp order,
        // including signed zero at the near depth boundary.
        __m128 clipW=z;
        _MM_TRANSPOSE4_PS(x,y,z,clipW);
        const auto one=_mm_set1_ps(1.f);
        clipW=_mm_div_ps(one,_mm_max_ps(_mm_sub_ps(z,_mm_set1_ps(bias)),one));
        x=_mm_mul_ps(_mm_sub_ps(_mm_div_ps(x,_mm_set1_ps(float(w))),one),clipW);
        y=_mm_mul_ps(_mm_sub_ps(one,_mm_div_ps(y,_mm_set1_ps(float(h)))),clipW);
        z=_mm_div_ps(z,_mm_set1_ps(65535.f));
        z=_mm_mul_ps(_mm_min_ps(one,_mm_max_ps(_mm_setzero_ps(),z)),clipW);
        _MM_TRANSPOSE4_PS(x,y,z,clipW);
        auto push=[&](const auto& c,__m128 coords){
            auto a=std::bit_cast<std::array<float,4>>(coords);
            vertices.push_back({a[0],a[1],a[2],a[3],c.u,c.v,std::bit_cast<unsigned>(c.color),tex});
        };
        push(p[0],x);push(p[1],y);push(p[2],z);
#else
        for(auto& p:tri.p){
            if(!p.screen.finite() || !std::isfinite(p.u) || !std::isfinite(p.v))return;
        }
        for(auto& p:tri.p){
            // Reconstruct homogeneous W for perspective interpolation. The
            // shared scene stores reverse depth in the camera's 16-bit units.
            float z=std::clamp(p.screen.z/65535.f,0.f,1.f);
            float q=std::max(1.f,p.screen.z-bias);
            float clipW=1.f/q;
            vertices.push_back({(p.screen.x/w-1)*clipW,(1-p.screen.y/h)*clipW,
                z*clipW,clipW,p.u,p.v,std::bit_cast<unsigned>(p.color),tex});
        }
#endif
    }
};
}
