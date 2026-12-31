// Isolated transport exercise, not the campaign actor pool. Each client owns
// five (x, y, weapon, damage) tuples followed by an initialization marker.
#include "ps2/rta_items.hpp"
#include "ps2/rta_skill_geometry.hpp"
#include "ps2/rta_skills.hpp"

extern "C" __declspec(dllexport) void Step(int* state, const unsigned char* pads) {
    using namespace ps2;
    for(int i=0;i<5;i++){
        auto* hero=state+4*i;
        auto* pad=pads+8*i;
        if(!state[20]){
            hero[0]=i-2;
            hero[2]=i+1;
        }
        auto axis=[](int stick){return (stick>192)-(stick<64);};
        hero[0]=std::clamp(hero[0]+axis(pad[2]),-10,10);
        hero[1]=std::clamp(hero[1]+axis(pad[3]),-4,4);
        if(pad[0]&2){
            unsigned next=hero[2]==i+1?i+11:i+1;
            if(room::items::weaponBaseId(next))hero[2]=next;
        }
        // Stationary target at the origin. A cell is one foot.
        const float range=skill_geometry::waveRadius(4);
        if((pad[0]&1) && std::hypot(hero[0]*12.f,hero[1]*12.f)<=range){
            skills::Effect hit{skills::Effect::Damage,skills::Effect::Cast,
                unsigned(5+hero[2]),1,100,0,0,4,{}};
            hero[3]+=hit.value(1);
        }
    }
    state[20]=1;
}
