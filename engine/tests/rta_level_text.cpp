// Exercise the actual HD layout without starting the disc reader.
namespace ps2::scene {
bool hdHeading(unsigned,bool,float);
bool valid(unsigned,unsigned){return false;}
}
#include "ps2/rta_type.hpp"
#include <cassert>
#include <cstdio>

int main(){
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
