// Exercise the actual HD layout without starting the disc reader.
namespace ps2::scene {
bool hdHeading(unsigned,bool,float);
bool valid(unsigned p,unsigned n){return p==4096 && n<=2916;}
}
#include "ps2/rta_type.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>

namespace ps2 {
std::uint8_t g_ram[8192],g_spr[kScratchpadSize];
std::uint16_t slow_ld16(unsigned){std::abort();}
std::uint32_t slow_ld32(unsigned){std::abort();}
}

// Run the HD grouping pass against the actual disc font metrics.
static void hintSpacing(const char* path){
    using namespace ps2;
    constexpr unsigned font=4096,texture=font+2892;
    std::ifstream input(path,std::ios::binary);
    input.read(reinterpret_cast<char*>(g_ram+font),2916);
    assert(input);
    store<unsigned>(g_ram+font+16,texture);
    auto image=std::make_shared<champions::assets::Texture>();
    image->height=ld16(texture+2);
    auto draw=[&](std::string_view text,float y,unsigned color=0x80808080){
        std::vector<type::Widget> line;
        float x=-350;
        for(char c:text){
            unsigned m=font+532;
            while(m<font+2884 && ld16(m)!=unsigned(c))m+=16;
            assert(m<font+2884);
            if(c!=' '){
                type::Widget q{};
                q.image=image;q.label=true;q.color=color;
                q.u=ld16(m+2);q.U=ld16(m+4);
                q.v=ld16(m+6)*.5f;q.V=ld16(m+8)*.5f;
                q.x=x;q.X=x+2*(q.U-q.u);
                q.y=y+std::int16_t(ld16(m+10));q.Y=q.y+2*(q.V-q.v);
                line.push_back(q);
            }
            x+=2*ld16(m+12);
        }
        scene::typeset(texture,line);
        for(auto& q:line)assert(q.linearPanel);
        return line;
    };
    for(float y:{-90.f,40.f}){
        auto single=draw("Gate scrolls are very useful. They will",y);
        auto twice=draw("Gate scrolls are very useful.  They will",y);
        auto gap=[](const auto& line){return line.at(25).x-line.at(24).X;};
        assert(std::abs(gap(single)-gap(twice))<.1f);
        assert(gap(draw("Gate scrolls are very useful.    They will",y))>gap(single)+20);
    }
    auto slot=draw("1.  Kelethin",40,0x80323c3c);
    assert(slot.at(2).x-slot.at(1).X>20);
    std::printf("HD sentence spacing and save tab passed for %s\n",path);
}

int main(int argc,char** argv){
    for(int i=1;i<argc;i++)hintSpacing(argv[i]);
    using namespace ps2::type;
    auto draw=[](bool pal,float x,float y,unsigned digits,unsigned color){
        std::vector<Widget> line(digits);
        std::vector<Slot> slots;
        float step=pal?16.f:20.f;
        for(unsigned i=0;i<digits;++i){
            auto& q=line[i];
            q.color=color;
            q.x=x+(float(i)-digits*.5f)*step;
            q.X=q.x+step;
            slots.push_back({'2'-33+i,y,0});
        }
        layout(line,slots,false,pal);
        return line;
    };
    for(bool pal:{false,true})for(float side:{-1.f,1.f})for(float edge:{-1.f,1.f})
        for(unsigned digits:{1u,2u,3u}){
            float x=side*(pal?280:350),y=edge*(pal?190:175);
            auto normal=draw(pal,x,y,digits,0x80313b3b);
            for(unsigned tint:{0x80323c3cu,0x80333d3du,0x80808080u}){
                auto pulse=draw(pal,x,y,digits,tint);
                for(unsigned i=0;i<digits;++i){
                    auto& a=normal[i];auto& b=pulse[i];
                    if(a.x!=b.x || a.X!=b.X){
                        std::fprintf(stderr,"badge %.2f..%.2f changed to %.2f..%.2f\n",a.x,a.X,b.x,b.X);
                        return 1;
                    }
                    assert(a.y==b.y && a.Y==b.Y && b.color==tint);
                }
            }
        }
    // Keep the wider, left-aligned metrics of actual table values.
    assert(draw(false,-350,0,2,0x80323c3c)[0].x<draw(false,-350,0,2,0x80313b3b)[0].x);
    std::puts("Level badge positions stable across tints, corners, digit counts and editions");
}
