#pragma once
#include "ps2/rta_skill_adapter.hpp"
#include <algorithm>
#include <cmath>

namespace ps2::skills {
inline float real(unsigned a){return std::bit_cast<float>(ld32(a));}
inline void put(unsigned a,float v){st32(a,std::bit_cast<unsigned>(v));}
inline float squared(float x,float y){return x*x+y*y;}
inline bool actorAddress(unsigned p){return p>=0x100000 && p<0x1fff800 && !(p&3);}
inline const Skill* wave(unsigned w){auto s=lookup(ld32(w+8));return s && !s->type?s:nullptr;}

inline void rankText(unsigned obj,unsigned stack,unsigned current=0){
    auto s=lookup(obj);
    if(s && s->type==10){
        constexpr const char* labels[]={"damage %","crit %","dodge %","guard %","leech %","heal","party heal","freeze","slow %","burn","poison","damage","vulnerability %","STR","INT","DEX","STA"};
        for(unsigned i=0;i<2;i++){
            unsigned rank=std::min(s->ranks,current+i);
            std::string line;
            for(auto &e:s->effects){
                if(!line.empty())line+=", ";
                line+=std::to_string(rank?e.value(rank):0)+" "+labels[e.kind];
            }
            for(unsigned j=0;j<=line.size();j++)st16(stack+1584+i*1024+2*j,line[j]);
        }
        return;
    }
    if(s && s->attribute()){
        constexpr const char* stats[]={"Strength","Intelligence","Dexterity","Stamina"};
        for(unsigned i=0;i<2;i++){
            char line[80];
            std::snprintf(line,sizeof(line),"+%u %s while learned.",s->bonusAt(current+i),stats[s->type-5]);
            for(unsigned j=0;;j++){
                st16(stack+1584+i*1024+2*j,line[j]);
                if(!line[j])break;
            }
        }
        return;
    }
    if(!s || s->type || (!s->element && !s->shape))return;
    constexpr const char* types[]={"fire","cold","poison","shock","physical"};
    constexpr const char* shapes[]={"ring","cone","bolt","chain","cloud"};
    for(unsigned at:{stack+1584,stack+2608}){
        unsigned i=0;
        while(i<32){
            auto c=ld16(at+2*i);
            if((c<'0' || c>'9') && c!='-')break;
            ++i;
        }
        if(!i || i==32)continue;
        char line[96];
        std::snprintf(line,sizeof(line)," %s damage, %u ft %s.",types[s->element],
            (s->shape==2 || s->shape==3)?s->range:s->radius,shapes[s->shape]);
        for(unsigned j=0;;j++){st16(at+2*(i+j),line[j]);if(!line[j])break;}
    }
}

// The native wave owns a linked list of potential contacts. It removes
// expired and consumed links, and checks hostility before the damage call.
// Keep travel state in guest memory, outside the fixed-size disc objects.
constexpr unsigned effects=0x60000;
inline unsigned track(unsigned w,bool create=false){
    for(unsigned n=0;n<128;n++){
        unsigned a=waves+64*(((w>>4)+n)%128);
        if(ld32(a)==w)return a;
    }
    if(!create)return 0;
    for(unsigned n=0;n<128;n++){
        unsigned a=waves+64*(((w>>4)+n)%128);
        if(!ld32(a)){st32(a,w);return a;}
    }
    return 0;
}
inline bool foe(unsigned p){
    if(!actorAddress(p) || (ld32(p+12)&(32|8|1))!=32 || !(real(p+552)>0))return false;
    for(unsigned i=0;i<4;i++)if(ld32(party+i*0x4c30+0x43d8)==p)return false;
    return true;
}
inline unsigned nearest(unsigned w,float limit){
    unsigned best=0;
    float dist=limit*limit;
    unsigned link=ld32(w+24);
    for(unsigned n=0;link && n<512;n++,link=ld32(link)){
        unsigned p=ld32(link+12);
        if(!foe(p))continue;
        float d=squared(real(w+28)-real(p+16),real(w+32)-real(p+20));
        if(d<=dist){dist=d;best=p;}
    }
    return best;
}
inline void beginWave(unsigned w){
    auto s=wave(w);
    if(!s)return;
    unsigned a=track(w,true);
    if(!a)return;
    for(unsigned j=4;j<64;j+=4)st32(a+j,0);
    unsigned caster=ld32(w+12);
    float dx=real(w+28)-real(caster+16),dy=real(w+32)-real(caster+20);
    if(squared(dx,dy)<0.01f){dx=1;dy=0;}
    float length=std::sqrt(squared(dx,dy));
    put(a+8,dx/length);put(a+12,dy/length);
    if(std::getenv("RTA_SKILL_TRACE"))
        std::fprintf(stderr,"[skills] wave %u shape %u element %u particle %u sound %u\n",s->slot,s->shape,s->element,s->particle,s->sound);
}
inline void advance(unsigned w,unsigned &radius,unsigned &maximum){
    auto s=wave(w);
    if(!s)return;
    auto a=track(w);
    if(!a)return;
    unsigned age=ld32(a+4)+1;
    st32(a+4,age);
    float distance=12.f*s->range;
    float size=12.f*s->radius;
    float step=s->speed*.2f;
    bool done=false;
    switch(s->shape){
    case 2: case 3:{
        bool chain=s->shape==3;
        unsigned target=ld32(a+16);
        if(!target){
            target=nearest(w,ld32(a+20)?size:distance);
            st32(a+16,target);
        }
        float x=real(w+28),y=real(w+32);
        float dx=real(a+8),dy=real(a+12);
        if(foe(target)){
            dx=real(target+16)-x;dy=real(target+20)-y;
            float length=std::sqrt(squared(dx,dy));
            if(length>0){dx/=length;dy/=length;}
            step=std::min(step,length);
        }
        put(w+28,x+step*dx);put(w+32,y+step*dy);
        put(a+24,real(a+24)+step);
        size=chain?10.f:std::min(size,24.f);
        done=real(a+24)>distance || ld32(a+20)>=(chain?s->targets:1u) || age>600;
        break;
    }
    case 4:done=age>s->duration;break;
    default:
        if(s->speed==20 && s->radius>1){
            if(std::bit_cast<float>(radius)>std::bit_cast<float>(maximum))st32(a,0);
            return;
        }
        done=age*step>size;
        size=std::min(size,age*step);
    }
    if(done)st32(a,0);
    maximum=std::bit_cast<unsigned>(done?0.f:size);
    radius=std::bit_cast<unsigned>(size);
}
inline bool accepts(unsigned w,unsigned p){
    auto s=wave(w);
    if(!s)return true;
    unsigned a=track(w);
    if(!a)return true;
    if(s->shape==1){
        float x=real(p+16)-real(w+28),y=real(p+20)-real(w+32);
        float dot=x*real(a+8)+y*real(a+12);
        return dot>=0 && 2*dot*dot>=squared(x,y);
    }
    if(s->shape==2 || s->shape==3)
        return ld32(a+20)<(s->shape==2?1u:s->targets) && (!ld32(a+16) || ld32(a+16)==p);
    return true;
}

// One timer per enemy and status. Check both object and spawn coordinates
// before carrying effects across a recycled enemy slot.
inline unsigned timer(unsigned p,unsigned kind){
    unsigned a=effects+ld8(p+560)*160;
    if(ld32(a)!=p || ld32(a+4)!=ld32(p+948) || ld32(a+8)!=ld32(p+952) || ld32(a+12)!=ld32(p+72)){
        st32(a,p);st32(a+4,ld32(p+948));st32(a+8,ld32(p+952));st32(a+12,ld32(p+72));
        for(unsigned n=0;n<5;n++)st32(a+16+n*28,0);
        st32(a+32,0);
    }
    return a+16+kind*28;
}
inline void apply(unsigned p,unsigned kind,const Skill& s,unsigned power,unsigned owner){
    unsigned a=timer(p,kind),remaining=ld32(a);
    unsigned stacks=remaining && s.stacking==2?std::min(s.stacks,ld32(a+4)+1):1;
    st32(a,s.stacking==1?std::min(s.duration*s.stacks,remaining+s.duration):s.duration);
    st32(a+4,stacks);st32(a+8,power);st32(a+12,owner);
}
inline void affectEnemy(const Effect& e,unsigned power,unsigned target,unsigned owner){
    if(e.kind<Effect::Freeze || e.kind>Effect::Poison || !foe(target))return;
    Skill status{};
    status.duration=e.duration;
    apply(target,e.kind-Effect::Freeze+1,status,power,owner);
}
// The native damage accumulator already includes weapon and equipment effects.
inline void combat(unsigned actor,unsigned target,unsigned &bits,bool incoming){
    const auto &book=registry();
    if(!book.composite || ld32(marker)!=magic || !actorAddress(actor) || actor==ld32(prediction))return;
    unsigned seat=ld32(actor+968);
    if(seat>=4 || ld32(party+seat*0x4c30+0x43d8)!=actor)return;
    float damage=std::bit_cast<float>(bits);
    if(!(damage>0 && damage<10000000))return;
    unsigned salt=incoming?0:ld8(target+560)+1;
    unsigned bonus=0,extra=0,guard=0,leech=0;
    bool critical=false,evade=false;
    for(unsigned src=0;src<4;src++){
        unsigned hero=party+src*0x4c30;
        if(src!=seat && !(real(hero+172)>0))continue;
        book.eachLearned(hero,original(0)-18584-2760,ld32,ld8,[&](const Skill &skill,unsigned level){
            auto s=&skill;
            unsigned id=skill.slot;
            unsigned index=0;
            for(auto &e:s->effects){
                ++index;
                if(e.event==Effect::Aura){
                    if(!nearby(src,seat,e.radius))continue;
                }else if(src!=seat)continue;
                if(e.event==Effect::AfterCast){
                    unsigned last=ld32(cooldowns+(id-102)*16+seat*4);
                    if(!last || ld32(bank+3600+seat*4)-(last-1)>=e.duration)continue;
                }else if(e.event!=Effect::Learned && e.event!=Effect::Aura &&
                         e.event!=(incoming?Effect::Hurt:Effect::Dealt))continue;
                if(!passes(e,src,id,salt+index))continue;
                unsigned n=e.value(level);
                switch(e.kind){
                case Effect::Damage:if(!incoming)bonus+=n;break;
                case Effect::Critical:if(!incoming)critical|=roll(seat,id,salt,n);break;
                case Effect::Dodge:if(incoming)evade|=roll(seat,id,salt,n);break;
                case Effect::Guard:if(incoming)guard+=n;break;
                case Effect::Vulnerable:if(incoming)bonus+=n;break;
                case Effect::Leech:if(!incoming)leech+=n;break;
                case Effect::Heal:case Effect::PartyHeal:restore(seat,e,n);break;
                case Effect::Extra:extra+=n;break;
                default:if(!incoming)affectEnemy(e,n,target,actor);break;
                }
            }
        });
    }
    damage=(damage+extra)*(1.f+bonus*.01f);
    if(critical)damage*=2;
    if(evade)damage=0;
    if(guard)damage*=1.f-std::min(90u,guard)*.01f;
    if(leech && real(target+552)>0){
        Effect heal{};heal.kind=Effect::Heal;
        restore(seat,heal,unsigned(std::min(damage,real(target+552))*std::min(100u,leech)*.01f));
    }
    bits=std::bit_cast<unsigned>(damage);
}
inline void incomingHit(unsigned actor,unsigned caller){
    if(caller!=(rta_layout::pal?0x1a64d0u:0x1a5b98u) || !actorAddress(actor) || !registry().composite)return;
    unsigned bits=ld32(actor+200);
    combat(actor,0,bits,true);
    st32(actor+200,bits);
}
inline void outgoingHit(unsigned enemy,unsigned &bits){
    if(!registry().composite || !actorAddress(enemy) || ld32(marker)!=magic)return;
    if(auto pet=petSpec(findPet(enemy)))bits=std::bit_cast<unsigned>(std::bit_cast<float>(bits)*(100-pet->guard)/100.f);
    if(auto pet=petSpec(findPet(ld32(enemy+740)))){
        bits=std::bit_cast<unsigned>(std::bit_cast<float>(bits)*pet->damage/100.f);
        return;
    }
    // Periodic ticks share the native accumulator with hits. Never trigger a new burn from its own tick.
    unsigned base=effects+ld8(enemy+560)*160;
    float periodic=0;
    if(ld32(base)==enemy){
        unsigned pending=timer(enemy,0)+16;
        periodic=real(pending);
        put(pending,0);
        float total=std::bit_cast<float>(bits);
        if(periodic>=total)return;
        bits=std::bit_cast<unsigned>(total-periodic);
    }
    combat(ld32(enemy+740),enemy,bits,false);
    bits=std::bit_cast<unsigned>(std::bit_cast<float>(bits)+periodic);
}
inline bool control(unsigned p){
    if((!registry().count && !registry().composite) || ld32(marker)!=magic || !actorAddress(p))return false;
    if(auto r=findPet(p)){
        auto e=petSpec(r);
        if(!e)return false;
        unsigned ticks=ld32(bank+3600+ld8(p+90)*4)-ld32(r+20);
        if(e->seconds && ticks>=60*e->seconds){
            petBurst(ld8(p+90),p,e->departure);
            put(p+200,real(p+552)*10+10000.f);
            st32(p+740,0);st32(r,0);
            if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[pets] expired %x at %u\n",p,ticks);
        }else if(e->behavior){
            unsigned anchor=e->behavior==1?ld32(r+8)+16:r+24;
            float radius=e->behavior==1?144.f:96.f;
            if(squared(real(anchor)-real(p+16),real(anchor+4)-real(p+20))>radius*radius){
                for(unsigned k=0;k<3;k++)st32(p+16+4*k,ld32(anchor+4*k));
            }
        }
        return false;
    }
    unsigned base=effects+ld8(p+560)*160;
    if(ld32(base)!=p)return false;
    bool hold=false;
    for(unsigned k=0;k<5;k++){
        unsigned a=timer(p,k),left=ld32(a);
        if(!left)continue;
        if(!foe(p)){st32(a,0);continue;}
        unsigned n=ld32(a+4)*ld32(a+8);
        st32(a,left-1);
        if(k==1)hold=true;
        else if(k==2)hold|=(left*37)%100<std::min(95u,n);
        else if((left-1)%30==0){
            if(registry().composite)put(base+32,(real(p+200)>0?real(base+32):0)+n);
            put(p+200,real(p+200)+n);
            unsigned caster=ld32(a+12);
            for(unsigned j=0;j<4;j++)if(caster && ld32(party+j*0x4c30+0x43d8)==caster)st32(p+740,caster);
        }
    }
    return hold && real(p+200)==0;
}
inline void hit(unsigned w,unsigned p,unsigned packet,unsigned damage){
    auto s=wave(w);
    if(!s)return;
    unsigned a=track(w);
    if(!a)return;
    unsigned count=ld32(a+20);
    st32(a+20,count+1);
    if(s->shape==3){st32(a+16,0);put(a+24,0);}
    st16(packet+36,s->element==4?65535:21+s->element);
    if(!foe(p))return;
    if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[skills] hit %u enemy %u element %u base %u-%u status %u\n",s->slot,ld8(p+560),ld16(packet+36),ld32(damage),ld32(damage+4),s->status);
    unsigned caster=ld32(w+12);
    if(caster==ld32(prediction))return;
    if(s->shape==4)apply(p,0,*s,ld32(damage),caster);
    unsigned seat=ld32(caster+968);
    if(seat>=4)return;
    unsigned level=rank(seat,s->slot);
    if(level && level<=s->ranks){
        unsigned index=0;
        for(auto &e:s->effects){
            if(e.event==Effect::Contact && passes(e,seat,s->slot,count+index)){
                unsigned n=e.value(level);
                if(e.kind==Effect::Extra)for(unsigned off:{0u,4u})st32(damage+off,ld32(damage+off)+n);
                else if(e.kind==Effect::Heal || e.kind==Effect::PartyHeal)restore(seat,e,n);
                else affectEnemy(e,n,p,caster);
            }
            ++index;
        }
    }
    unsigned hp=party+seat*0x4c30+172;
    bool trigger=s->trigger==0 || (s->trigger==1 && real(hp)<real(hp+4)*.5f) ||
        (s->trigger==2 && real(p+552)<real(p+556)*.5f) || (s->trigger==3 && !count);
    unsigned roll=(ld32(bank+3600+seat*4)*37u+ld8(p+560)*73u+count*13u)%100;
    if(!trigger || roll>=s->chance)return;
    if(s->status)apply(p,s->status,*s,s->strength,caster);
    for(unsigned off:{0u,4u})st32(damage+off,ld32(damage+off)+s->bonus);
    if(s->drain && real(hp)>0)put(hp,std::min(real(hp+4),real(hp)+std::min(real(p+552),float(ld32(damage)))*s->drain*.01f));
}
inline unsigned particle(unsigned w,unsigned fallback){
    auto s=wave(w);
    if(!s || !s->particle)return fallback;
    constexpr unsigned choices[]={0,0x8e8788,0x8e4bf0,0x8e8378,0x8e6040,0x8e6c90,0x8e7688,0x8e8508};
    unsigned addr=choices[s->particle]+(rta_layout::pal?0x2a00:0);
    return ld32(addr+40)==addr?addr:fallback;
}
inline unsigned audio(unsigned w,unsigned fallback,bool impact){
    auto s=wave(w);
    if(!s)return fallback;
    constexpr const char* casts[]={"","","spel_ew_shockfrost.anm","spel_ew_shock.anm","spel_he_heal.anm",
        "spel_bw_bash.anm","spel_bw_cyclone.anm","spel_ew_firestorm.anm","spel_de_shadowstep.anm","spel_de_sumskel.anm"};
    constexpr const char* hits[]={"","spel_ew_shockfrost_hit.anm","spel_ew_shock_hit.anm","spel_de_disbolt_hit.anm",
        "spel_bw_bull_hit.anm","spel_ew_firestorm_hit.anm","spel_ew_flares_hit.anm","spel_ew_coldwpn_hit.anm"};
    if((impact && !s->impact) || (!impact && !s->sound))return fallback;
    auto str=impact?hits[s->impact]:casts[s->sound];
    unsigned addr=extra(s->slot-102)+(impact?448:400);
    for(unsigned i=0;;i++){st8(addr+i,str[i]);if(!str[i])break;}
    return addr;
}
}
