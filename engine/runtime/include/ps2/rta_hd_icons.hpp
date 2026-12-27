#pragma once
#include "ps2/rta_keys.hpp"
#include "ps2/rta_type_atlas.hpp"
#include <cmath>
#include <memory>

namespace ps2::prompts {
namespace hd {
using champions::assets::Pixel;
using champions::assets::Texture;
constexpr unsigned tile=128, columns=5;
constexpr unsigned left(unsigned slot){return slot%columns*tile;}
constexpr unsigned top(unsigned slot){return slot/columns*tile;}

// Squared distance to a round-ended stroke, in icon coordinates.
inline float stroke(float x,float y,float a,float b,float c,float d){
    x-=a;y-=b;c-=a;d-=b;
    float t=std::clamp((x*c+y*d)/(c*c+d*d),0.f,1.f);
    x-=t*c;y-=t*d;
    return x*x+y*y;
}
inline float box(float x,float y,float w,float h,float r){
    x=std::abs(x)-w+r;y=std::abs(y)-h+r;
    float inside=std::min(0.f,std::max(x,y));
    x=std::max(x,0.f);y=std::max(y,0.f);
    return std::sqrt(x*x+y*y)+inside-r;
}

// Centerline paths on a 6 by 9 grid. Spaces lift the pen between strokes.
inline std::string_view path(char c){
    switch(c){
    case 'A':return "093069 1555";
    case 'B':return "09004061634404 4465684909";
    case 'X':return "0069 6009";
    case 'Y':return "003560 3539";
    case 'L':return "000969";
    case 'R':return "09005061635404 3469";
    case 'S':return "615010010314556668591908";
    case 'T':return "0060 3039";
    case '1':return "023039 1959";
    case '2':return "0110506163080969";
    case '3':return "006024546568591908";
    default:return {};
    }
}

struct Legend {
    struct Segment {float a,b,c,d;};
    std::array<Segment,48> lines{};
    unsigned count=0;
    float radius=0;
    explicit Legend(unsigned label,float width,float height,float pen){
        int n=label>65535?3:label>255?2:1;
        float unit=std::min(width/(10*n-4),height/6.75f);
        height=std::min(height,unit*12);
        radius=std::min(pen,unit*.89f);
        for(int i=0;i<n;i++){
            float x0=unit*(10*i-(5*n-2));
            float a=0,b=0;
            bool move=true;
            auto p=path(char((label>>(8*i))&255));
            while(!p.empty()){
                if(p.front()==' '){move=true;p.remove_prefix(1);continue;}
                float x=x0+unit*(p[0]-'0'),y=height*((p[1]-'0')/9.f-.5f);
                if(!move)lines[count++]={a,b,x,y};
                move=false;a=x;b=y;p.remove_prefix(2);
            }
        }
    }
    float distance(float x,float y)const{
        float d=10;
        for(unsigned i=0;i<count;i++){
            auto l=lines[i];
            d=std::min(d,stroke(x,y,l.a,l.b,l.c,l.d));
        }
        return std::sqrt(d)-radius;
    }
};

// Use the HD body face (Lora Medium). Measure visible ink, not the black
// outline baked for dialogue. Keep punctuation centred even on its own.
struct KeyText {
    struct Glyph { const type::Letter* letter; float x; };
    Glyph glyphs[3]{};
    unsigned count=0;
    float scale=1,cx=0,cy=0;
    explicit KeyText(unsigned key){
        float pen=0,l=1000,r=-1000,t=1000,b=-1000;
        for(;key && count<3;key>>=8){
            unsigned c=key&255;
            if(c<33 || c>122)c='?';
            const auto& g=type::faces[1][c-33];
            float x=pen+g.left;
            glyphs[count++]={&g,x};
            const auto& font=*type::atlas();
            for(int j=0;j<g.h;j++)for(int i=0;i<g.w;i++){
                if(font.rgba[(g.y+j)*font.width+g.x+i][0]<96)continue;
                l=std::min(l,x+i);r=std::max(r,x+i+1);
                t=std::min(t,float(g.top+j));b=std::max(b,float(g.top+j+1));
            }
            pen+=g.advance/16.f+2;
        }
        if(!count)return;
        cx=(l+r)*.5f;cy=(t+b)*.5f;
        scale=std::min({2.35f,92.f/std::max(1.f,r-l),68.f/std::max(1.f,b-t)});
    }
    float coverage(float x,float y)const{
        x=x*tile*.5f/scale+cx-.5f;y=y*tile*.5f/scale+cy-.5f;
        float value=0;
        const auto& font=*type::atlas();
        for(unsigned i=0;i<count;i++){
            const auto& g=*glyphs[i].letter;
            float u=x-glyphs[i].x,v=y-g.top;
            if(u<0 || v<0 || u>=g.w-1 || v>=g.h-1)continue;
            auto p=&font.rgba[(g.y+int(v))*font.width+g.x+int(u)];
            auto row=[&](int k){return std::lerp(float(p[k][0]),float(p[k+1][0]),u-int(u));};
            value=std::max(value,std::lerp(row(0),row(font.width),v-int(v)));
        }
        return std::clamp((value-96.f)*std::max(1.f,scale)/190.f+.5f,0.f,1.f);
    }
};

inline float symbol(unsigned key,float x,float y,const KeyText& text){
    if(key==pack("LMB") || key==pack("RMB") || key==pack("MMB")){
        float rim=box(x,y,.36f,.56f,.27f);
        bool active=key==pack("LMB")?x<-.09f:key==pack("RMB")?x>.09f:std::abs(x)<.065f;
        if(y<-.095f && active && (key!=pack("MMB") || y>-.45f))return rim;
        return std::max(rim,std::min({-rim-.076f,std::abs(y+.02f)-.036f,
            std::max(std::abs(x)-.036f,y+.02f)}));
    }
    if(key==pack("LFT") || key==pack("RGT") || key==pack("UP") || key==pack("DN")){
        if(key==pack("LFT") || key==pack("RGT"))std::swap(x,y);
        if(key==pack("RGT") || key==pack("DN"))y=-y;
        return std::sqrt(std::min(stroke(x,y,0,-.45f,0,.45f),
                                  stroke(std::abs(x),y,0,-.45f,.38f,-.07f)))-.076f;
    }
    if(key==pack("SPC"))
        return std::min(box(x,y-.14f,.55f,.065f,.045f),box(std::abs(x)-.485f,y,.065f,.2f,.045f));
    if(key==pack("ENT"))
        return std::sqrt(std::min({stroke(x,y,.45f,-.39f,.45f,.12f),
            stroke(x,y,.45f,.12f,-.48f,.12f),stroke(x,std::abs(y-.12f),-.48f,0,-.2f,.28f)}))-.075f;
    if(key==pack("LSH") || key==pack("RSH")){
        float side=key==pack("LSH")?-.32f:.32f;
        return std::min({std::max(std::abs(x)+.94f*(-y-.56f),y+.03f),
            box(x,y-.14f,.21f,.2f,.02f),box(x-side,y-.49f,.15f,.04f,.025f)});
    }
    // Convert the font coverage to the same signed edge range as the symbols.
    return (.5f-text.coverage(x,y))*2/tile;
}

inline void draw(Texture& page,unsigned slot,bool xbox,unsigned key){
    constexpr std::string_view pad[]={"B","Y","X","A","LB","LT","RB","RT","RS","LS"};
    constexpr std::string_view ps[]={"O","Y","X","S","L1","L2","R1","R2","R3","L3"};
    constexpr Pixel colors[][4]={
        {{255,105,100,255},{99,234,189,255},{255,148,210,255},{117,185,255,255}},
        {{255,92,77,255},{255,214,55,255},{87,177,255,255},{124,235,88,255}}};
    bool face=!key && slot<4,round=face || (!key && slot>=8);
    Pixel ink=face?colors[xbox][slot]:Pixel{255,246,218,255};
    KeyText pc(key);
    Legend text(pack((xbox?pad:ps)[slot]),face?.68f:round?.96f:1.13f,
                face?.94f:round?.63f:.74f,face?.09f:.073f);
    auto cover=[](float d){return std::clamp(.5f-d*(tile*.5f),0.f,1.f);};
    for(unsigned j=0;j<tile;j++)for(unsigned i=0;i<tile;i++){
        float x=(i+.5f)*2/tile-1,y=(j+.5f)*2/tile-1;
        float edge=round?std::sqrt(x*x+y*y)-.97f:box(x,y,.97f,key?.94f:.8f,key?.22f:.32f);
        if(edge>=.01f)continue;
        float mark;
        if(face && !xbox){
            switch(slot){
            case 0:mark=std::abs(std::sqrt(x*x+y*y)-.5f)-.078f;break;
            case 1:mark=std::sqrt(std::min(stroke(std::abs(x),y,0,-.55f,.56f,.4f),
                                         stroke(x,y,-.56f,.4f,.56f,.4f)))-.072f;break;
            case 2:mark=std::abs(box(x,y,.445f,.445f,.04f))-.074f;break;
            default:mark=std::sqrt(stroke(std::abs(x),std::abs(y),0,0,.398f,.398f))-.083f;
            }
        }else mark=key?symbol(key,x,y,pc):text.distance(x,y);
        // Warm metal keycaps, cool graphite pads and a narrow dark outer edge.
        float rim=cover(edge+.044f)-cover(edge+.107f);
        float shine=(1-.39f*y-.14f*x)*rim;
        float base=9+cover(edge+.11f)*(20-11*y);
        float t=cover(mark);
        Pixel p{};
        for(int c=0;c<3;c++){
            float metal=key?(c==0?153.f:c==1?126.f:78.f):112.f+7*c;
            float shade=std::min(255.f,base+metal*shine);
            p[c]=std::uint8_t(shade+(ink[c]-shade)*t+.5f);
        }
        p[3]=std::uint8_t(255*cover(edge)+.5f);
        page.rgba[(top(slot)+j)*page.width+left(slot)+i]=p;
    }
}

// Published widgets retain their original page even if the next frame swaps devices.
inline const auto& atlas(){
    static thread_local std::shared_ptr<const Texture> pages[3];
    static thread_local std::uint64_t lastKeys=0;
    auto version=iconVersion();
    unsigned device=version&3;
    auto& page=pages[device];
    if(!page || (device==2 && lastKeys!=version)){
        auto next=std::make_shared<Texture>();
        next->width=tile*columns;next->height=tile*2;
        next->rgba.resize(next->width*next->height);
        for(unsigned i=0;i<10;i++){
            unsigned key=device==2?labels[i].load():0;
            draw(*next,i,device==1,device==2 && !key?pack("-"):key);
        }
        page=std::move(next);
        if(device==2)lastKeys=version;
    }
    return page;
}
} // namespace hd
} // namespace ps2::prompts
