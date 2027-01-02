#include "ps2/rta_fifth_ui.hpp"
#include <cassert>
#include <cstdio>
#include <sstream>

using namespace ps2;
using namespace ps2::room::five;
using champions::display::Widget;

// Model the native depth-six four-seat batch, including integer scissor
// rectangles. Exercise the same draw pass used by the in-game HUD.
void check(unsigned w,unsigned h,unsigned count) {
    float sx=w/640.f,sy=h/224.f;
    auto texture=[&](float x,float y){
        auto t=std::make_shared<ui::Texture>();
        t->width=unsigned(x*sx); t->height=unsigned(y*sy);return t;
    };
    auto plate=texture(160,46),remote=texture(160,46),red=texture(100,8),blue=texture(100,8),xp=texture(100,6);
    ui::List frame{};
    auto put=[&](auto t,float left,float top,float width,float height){
        frame.sprites.push_back({t,0x80808080,left*sx-w,top*sy-h,0,0,
            (left+width)*sx-w,(top+height)*sy-h,float(t->width),float(t->height),
            unsigned(left*sx),0,unsigned((left+width/2)*sx),2*h,6});
    };
    for(float x:{16.f,326.f,638.f,948.f}){
        put(x==16?plate:remote,x,36,320,46);
        put(red,x+38,46,200,8);
        put(xp,x+38,56,200,6);
        put(blue,x+38,62,200,8);
    }
    reset();
    auto load=frame;
    fifth::drawCapacity(load,w,h,[](unsigned i,float& used,float& max){
        max=i==3?0.f:100.f;
        used=i==0?89.99f:i==1?90.f:100.f;
        return true;
    });
    unsigned gold=0,redText=0;
    for(const auto& q:load.sprites)if(q.label){
        if(q.color==0x8036c9ff){assert(q.x>=-float(w)*.5f && q.X<=0);++gold;}
        else {assert(q.color==0x80394bff && q.x>=0 && q.X<=w*.5f);++redText;}
    }
    assert(gold==std::strlen("Weight90/100") && redText==std::strlen("Weight100/100"));
    fifth::drawParty(frame,w,h);
    assert(frame.sprites.size()==16);
    auto partial=frame;
    partial.sprites.erase(partial.sprites.begin());
    capacity=count;
    active=true;
    {
        ui::List overlay;
        unsigned consumed=0;
        auto title=[]()->std::string_view{return "Champion of Norrath";};
        auto toast=[&]()->std::string_view{++consumed;return "Achievement unlocked - Champion of Norrath";};
        fifth::drawAchievements(overlay,w,h,title,toast);
        assert(!consumed && overlay.sprites.empty());
        overlay=frame;
        fifth::drawCapacity(overlay,w,h,[](unsigned i,float& used,float& limit){
            used=95;limit=100;return i==0;
        });
        fifth::drawAchievements(overlay,w,h,title,toast);
        assert(consumed==1);
        float warningBottom=-float(h),titleTop=0;
        unsigned titles=0,messages=0;
        for(const auto& q:overlay.sprites){
            if(!q.label)continue;
            if(q.layer==6){warningBottom=std::max(warningBottom,q.Y);continue;}
            assert(q.layer==7 && q.color==0x8055cfff);
            if(q.x < -300*sx){
                titleTop=std::min(titleTop,q.y);
                assert(q.x>=-float(w) && q.X<=-float(w)+262*sx);
                ++titles;
            }else{
                assert(q.x>=-266*sx && q.X<=266*sx && q.y>=95*sy-h && q.Y<=123*sy-h);
                ++messages;
            }
        }
        assert(titles && messages && titleTop>=-float(h) && titleTop<warningBottom);
        for(bool below:{false,true}){
            for(bool expanded:{false,true}){
                active=expanded;
                auto pair=frame;
                if(!expanded)fifth::hudLabel(pair,w,h,frame.sprites.front(),146,-2,16,244,0x80112233,"Player");
                auto idle=pair;
                auto original=pair;
                if(expanded)fifth::drawParty(original,w,h);
                comfort::playClock.tick(true);
                fifth::drawAchievements(pair,w,h,title,[]{return std::string_view{};},below);
                if(expanded)fifth::drawParty(pair,w,h,below);
                // Pausing and losing focus stop the play clock. Neither
                // should change the title or the geometry of the name.
                comfort::focused=false;
                comfort::playClock.tick(false);
                fifth::drawAchievements(idle,w,h,title,[]{return std::string_view{};},below);
                if(expanded)fifth::drawParty(idle,w,h,below);
                comfort::focused=true;
                assert(pair.sprites.size()==idle.sprites.size());
                for(size_t i=0;i<pair.sprites.size();++i){
                    const auto& a=pair.sprites[i];
                    const auto& b=idle.sprites[i];
                    assert(a.x==b.x && a.X==b.X && a.y==b.y && a.Y==b.Y);
                }
                float left[2]={0,0},right[2]={-float(w),-float(w)};
                float top[2]={0,0},bottom[2]={-float(h),-float(h)};
                for(auto& q:pair.sprites){
                    if(!q.label || q.x>-(expanded?.59f:.5f)*w || q.y>=(expanded?36*.82f:36.f)*sy-h)continue;
                    unsigned row=(q.layer==7)==below?1:0;
                    left[row]=std::min(left[row],q.x);right[row]=std::max(right[row],q.X);
                    top[row]=std::min(top[row],q.y);
                    bottom[row]=std::max(bottom[row],q.Y);
                }
                assert(top[0]>=4*sy-h && top[1]<0 && bottom[0]<=top[1]);
                if(below)assert(bottom[1]<(expanded?36*.82f:36.f)*sy-h);
                else{
                    float originalTop=0,originalBottom=-float(h);
                    for(auto& q:original.sprites){
                        if(!q.label || q.x>-(expanded?.59f:.5f)*w || q.y>=(expanded?36*.82f:36.f)*sy-h)continue;
                        originalTop=std::min(originalTop,q.y);
                        originalBottom=std::max(originalBottom,q.Y);
                    }
                    assert(top[1]==originalTop && bottom[1]==originalBottom);
                }
                assert(std::abs(left[0]+right[0]-left[1]-right[1])<.01f);
            }
        }
    }
    fifth::drawParty(partial,w,h);
    assert(partial.sprites.size()==15);
    for(unsigned i=0;i<count;++i){
        auto& r=party[i];
        r.hp=100.f*i/(count-1);r.maxHp=100;r.mana=100-r.hp;r.maxMana=100;
        r.action=11+i;
        std::memcpy(room::lobbyState.heroNames[i],"longheroexample",15);
    }
    const float team=std::min(.74f,3.18f/(count-1));
    const float start=-float(w)+320*sx*.82f;
    for(local=0;local<count;++local){
        // A parked peer's wire sample can be stale or unavailable. The
        // confirmed simulation controls the bars on every local seat.
        presentation=party;
        auto saved=party;
        party[3].hp=0;
        party[count-1]={};
        auto out=frame;
        if(local==4)out.sprites.erase(out.sprites.begin()+4,out.sprites.begin()+8);
        if(local==5)for(auto& q:out.sprites)if(q.image==remote){q.y++;q.Y++;}
        // The odd mana field starts a scanline lower than the panel.
        for(auto& q:out.sprites)if(q.image==blue && local%2==0){
            q.y++;q.Y++;q.v=q.V/2;
            q.top=unsigned(q.y+h);q.bottom=unsigned(q.Y+h);
        }
        fifth::drawCapacity(out,w,h,[](unsigned i,float& used,float& max){
            used=99;max=100;return i==0;
        });
        fifth::drawParty(out,w,h);
        assert(std::count_if(out.sprites.begin(),out.sprites.end(),[](const auto& q){
            return q.label && q.color==0x8036c9ff;
        })==std::strlen("Weight99/100"));
        party=saved;
        unsigned plates=0,health=0,mana=0,experience=0;
        bool names[8]{},levels[8]{};
        const unsigned colors[]={0x80394bff,0x8030df42,0x8022eaff,0x80ff6040,0x80efe059,0x80bd00df,0x80002eff,0x80eee8ee};
        for(auto& q:out.sprites){
            assert(q.x>=-float(w) && q.X<=float(w) && q.x<q.X);
            assert(q.y>=-float(h) && q.Y<=float(h) && q.y<q.Y);
            unsigned slot=q.x<start-.01f?0:1+unsigned((q.x-start+.01f)/(320*sx*team));
            assert(slot<count);
            const float scale=slot?team:.82f;
            const float left=slot?start+(slot-1)*320*sx*team:-float(w);
            assert(q.X<=left+320*sx*scale+.01f);
            unsigned i=slot==0?local:slot<=local?slot-1:slot;
            assert(i<count);
            auto close=[](float x,float y){assert(std::abs(x-y)<.02f);};
            if(q.label){
                if(q.color==colors[i])names[i]=true;
                if(q.color==0x80506a71)levels[i]=true;
            }
            if(q.image==plate || q.image==remote){
                assert(q.image==(i==local?plate:remote));
                ++plates;close(q.X-q.x,320*sx*scale);
                close(q.x,left);
                assert(q.compactDrop);
                close(q.y+h,36*.82f*sy);
                close(q.Y-q.y,46*scale*sy);
            }
            if(q.image==red){
                ++health;close(q.X-q.x,200*sx*scale*i/(count-1));
                close(q.Y-q.y,8*sy*scale);
                close(q.y+h,(36*.82f+10*scale)*sy);
                close(q.U-q.u,red->width*float(i)/(count-1));
            }
            if(q.image==blue){
                close(q.y+h,(36+26)*.82f*sy);
                assert(!q.top && q.bottom==2*h);
                assert(i==local);
                ++mana;
                close(q.X-q.x,200*sx*scale*(count-1-i)/(count-1));
            }
            if(q.image==xp){
                ++experience;
                assert(i==local);
                assert(std::abs(q.X-q.x-100*sx*scale)<1); // integer scissor
            }
        }
        for(unsigned i=0;i<count;++i)assert(names[i] && levels[i]);
        assert(plates==count && health==count-1 && mana==unsigned(local<count-1) && experience==1);
    }
}
int main(){
    comfort::PlayClock clock;
    clock.peakParty=8;
    clock.heroes[0].kills=9;
    clock.heroes[0].onlineKills=7;
    clock.heroes[0].onlineBosses=1;
    std::istringstream receipt(clock.snapshot());
    unsigned fields[32]{},extra;
    for(auto& n:fields)assert(receipt>>n);
    assert(!(receipt>>extra) && fields[3]==9 && fields[23]==8 && fields[24]==7 && fields[25]==1);
    clock.reset();
    assert(!clock.peakParty && !clock.heroes[0].onlineKills && !clock.heroes[0].onlineBosses);
    for(unsigned n=5;n<=8;++n){
        check(640,224,n);
        check(512,256,n);
    }
    puts("All 5-8 owner layouts, full, partial and inactive, US and PAL passed");
}
