#pragma once
#include "ps2/rta_skill_adapter.hpp"
#include <algorithm>
#include <cmath>

namespace ps2::skills {
inline const Skill* wave(unsigned w){auto s=lookup(ld32(w+8));return s && !s->type?s:nullptr;}

inline void rankText(unsigned obj,unsigned stack,unsigned current=0,unsigned seat=0){
    auto s=lookup(obj);
    if(s){
        auto pattern=s->rankDescription.empty()?defaultRank(*s):s->rankDescription;
        if(!pattern.empty()){
            for(unsigned i=0;i<2;i++){
                unsigned n=current+i;
                auto line=n && n<=s->ranks?format(*s,pattern,n,seat):std::string{};
                const unsigned dest=stack+1584+i*1024;
                // Preserve the game's computed damage range for modular spells.
                // Its prefix is valid with the original power formula only.
                if(!line.empty() && !s->type && !s->rule(2) && s->rankDescription.empty()){
                    std::string amount;
                    for(unsigned j=0;j<32;j++){
                        auto ch=ld16(dest+2*j);
                        if((ch<'0' || ch>'9') && ch!='-')break;
                        amount+=char(ch);
                    }
                    auto dash=amount.find('-'),end=line.find(" power,");
                    if(amount.size()<32 && dash>0 && dash!=std::string::npos && dash+1<amount.size() &&
                       amount.find('-',dash+1)==std::string::npos && end!=std::string::npos)
                        line=amount+" "+property(*s,"element",n,casterLevel(seat))+" damage"+line.substr(end+6);
                }
                writeLine(dest,line,512);
            }
            return;
        }
    }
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
}

// The native wave owns a linked list of potential contacts. It removes
// expired and consumed links, and checks hostility before the damage call.
// Keep travel state in guest memory, outside the fixed-size disc objects.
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
inline unsigned nearest(unsigned w,float limit,bool weakest=false){
    float hp=1e30f;
    unsigned best=0;
    float dist=limit*limit;
    unsigned link=ld32(w+24);
    for(unsigned n=0;link && n<512;n++,link=ld32(link)){
        unsigned p=ld32(link+12);
        if(!foe(p))continue;
        float d=squared(real(w+28)-real(p+16),real(w+32)-real(p+20));
        if(d<=dist && (!weakest || real(p+552)<hp)){if(!weakest)dist=d;hp=real(p+552);best=p;}
    }
    return best;
}
inline unsigned waveRange(unsigned w,const Skill& s){
    auto a=track(w);
    unsigned n=a?ld32(a+28):1;
    return s.value(4,n,s.range)+s.value(3,n,s.radius);
}
// Wave bytes 48..55 hold lane hit counts, 56..59 hold presentation only.
// The scene reads these coordinates directly without advancing simulation.
inline bool shaped(const Skill& s){
    return s.travel.flightFx || s.shape==1 || s.travel.count>1;
}
inline bool skipEmitter(unsigned w){
    auto s=wave(w);
    return s && shaped(*s) && track(w);
}
inline void beginWave(unsigned w){
    auto s=wave(w);
    if(!s)return;
    unsigned a=track(w,true);
    if(!a)return;
    for(unsigned j=4;j<64;j+=4)st32(a+j,0);
    unsigned caster=ld32(w+12);
    auto seat=ld32(caster+968);
    st32(a+28,seat<4?rank(seat,s->slot):1);
    float dx=real(w+28)-real(caster+16),dy=real(w+32)-real(caster+20);
    if(s->travel.facing || squared(dx,dy)<0.01f){
        float heading=ld16(caster+56)*.00009587379924f;
        dx=std::cos(heading);dy=std::sin(heading);
    }
    float length=std::sqrt(squared(dx,dy));
    put(a+8,dx/length);put(a+12,dy/length);
    if(s->travel.origin==3){
        float range=12.f*s->value(4,ld32(a+28),s->range);
        put(w+28,real(caster+16)+range*real(a+8));put(w+32,real(caster+20)+range*real(a+12));
    }else if(s->travel.origin){
        if(auto p=rules::choose(caster,s->value(4,ld32(a+28),s->range),s->travel.origin==2)){
            put(w+28,real(p+16));put(w+32,real(p+20));
        }
    }
    put(a+32,real(w+28));put(a+36,real(w+32));
    put(a+40,real(a+8));put(a+44,real(a+12));
    if(shaped(*s) && s->travel.flightFx!=1){
        unsigned style=s->travel.flightFx?s->travel.flightFx-1:6+s->particle;
        unsigned angle=s->shape==1?s->travel.arc:s->travel.spread;
        st32(a+56,style|(s->shape<<4)|(s->travel.count<<8)|(angle<<12)|(s->travel.pierce<<24));
    }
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
    float distance=12.f*s->value(4,ld32(a+28),s->range);
    float size=skill_geometry::waveRadius(s->value(3,ld32(a+28),s->radius));
    float step=s->value(5,ld32(a+28),s->speed)*.2f;
    bool done=false;
    switch(s->shape){
    case 2: case 3:{
        bool chain=s->shape==3;
        unsigned target=ld32(a+16);
        bool bounce=s->travel.bounce && ld32(a+20)>s->travel.pierce;
        if(!foe(target) && (chain || bounce || s->travel.aim!=1)){
            target=nearest(w,(chain && ld32(a+20))?size:distance,s->travel.aim==3);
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
        put(a+40,dx);put(a+44,dy);
        put(w+28,x+step*dx);put(w+32,y+step*dy);
        put(a+24,real(a+24)+step);
        size=chain?10.f:std::min(size,24.f);
        if(s->travel.count>1){
            size+=2*real(a+24)*std::sin(s->travel.spread*.00436332313f);
        }
        done=real(a+24)>distance || ld32(a+20)>=(chain?s->value(9,ld32(a+28),s->targets):s->travel.count*(1+s->travel.pierce+s->travel.bounce)) || age>s->travel.lifetime;
        break;
    }
    case 4:done=age>s->value(6,ld32(a+28),s->duration);break;
    default:
        // The stock expansion rate is driven by the disc. Cosmetic choices
        // must never change the simulation's contact window.
        if(s->value(5,ld32(a+28),s->speed)==20 && s->value(3,ld32(a+28),s->radius)>1){
            size=std::bit_cast<float>(radius);
            put(a+24,size);
            if(size<=std::bit_cast<float>(maximum))return;
            done=true;
            break;
        }
        done=age*step>size;
        size=std::min(size,age*step);
    }
    if(s->shape!=2 && s->shape!=3)put(a+24,size);
    if((done || (!(age%6) && (s->shape==2 || s->shape==3))) && !art::library().empty()){
        auto caster=ld32(w+12);
        if(actorAddress(caster) && ld32(caster+968)<4 && caster!=ld32(prediction))
            art::trigger(s->id,ld32(caster+968),done?"end":"travel",real(w+28),real(w+32),real(caster+24));
    }
    if(done){
        unsigned caster=ld32(w+12);
        if(actorAddress(caster) && ld32(caster+968)<4 && caster!=ld32(prediction))
            rules::linger(ld32(caster+968),caster,s->travel,real(w+28),real(w+32));
        st32(a,0);
    }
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
        return skill_geometry::cone(x,y,real(a+8),real(a+12),s->travel.arc);
    }
    if(s->shape==2 && s->travel.count>1){
        // Each lane has its own hit budget. Test the fan in wave-local space.
        float laneRadius=std::min(24.f,12.f*s->value(3,ld32(a+28),s->radius));
        float length=real(a+24),dx=real(a+40),dy=real(a+44);
        for(unsigned i=0;i<s->travel.count;i++){
            if(ld8(a+48+i)>s->travel.pierce)continue;
            auto dir=skill_geometry::lane(dx,dy,i,s->travel.count,s->travel.spread);
            float x=real(a+32)+length*dir.x;
            float y=real(a+36)+length*dir.y;
            if(rules::dist(p,x,y)<=laneRadius*laneRadius){st32(a+60,i);return true;}
        }
        return false;
    }
    if(s->shape==2 || s->shape==3)
        return ld32(a+20)<(s->shape==2?1u+s->travel.pierce+s->travel.bounce:s->value(9,ld32(a+28),s->targets)) && (!ld32(a+16) || ld32(a+16)==p);
    return true;
}

inline void affectEnemy(const Effect& e,unsigned power,unsigned target,unsigned owner){
    if(e.kind<Effect::Freeze || e.kind>Effect::Poison || !foe(target))return;
    Skill status{};
    status.duration=e.duration;
    apply(target,e.kind-Effect::Freeze+1,status,power,owner);
}
// The native damage accumulator already includes weapon and equipment effects.
inline float creatureDamage(unsigned source,unsigned target,float value){
    using namespace rules;
    if(!registry().advanced || !(value>0) || source==target)return value;
    if(hostile(source) || findPet(source)){
        value*=1+received(source,Damage)*.01f;
        value*=1-std::min(100u,received(source,Damage,true))*.01f;
        if(roll(0,353,source>>4,received(source,Critical)))value*=2+received(source,CriticalPower)*.01f;
    }
    if(hostile(target) || findPet(target)){
        if(roll(0,359,target>>4,received(target,Evade)) || roll(0,367,target>>4,received(target,Shield)))return 0;
        value*=1-std::min(90u,received(target,Guard))*.01f;
        value*=1+received(target,Guard,true)*.01f;
    }
    return value;
}
inline void creatureLeech(unsigned source,float damage){
    if(!registry().advanced || !(damage>0) || !(rules::hostile(source) || findPet(source)))return;
    auto n=rules::received(source,rules::Life);
    if(n && real(source+556)>real(source+552))
        put(source+552,std::min(real(source+556),real(source+552)+damage*std::min(n,100u)*.01f));
}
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
    namespace cr=rules;
    bool blocked=false,nativeCrit=!incoming && cr::consumeCritical(seat,target);
    if(book.advanced){
        auto stat=[&](unsigned k){return cr::stat(seat,k,target);};
        if(!incoming){
            bonus+=stat(cr::Damage)+cr::modifier(seat,cr::Expose,target);
            leech+=stat(cr::Life);
            critical|=roll(seat,311,salt,stat(cr::Critical));
            if(real(target+552)>0)cr::mana(seat,unsigned(std::min(damage,real(target+552))*std::min(100u,stat(cr::ManaDrain))*.01f));
        }else{
            guard+=stat(cr::Guard);
            evade|=roll(seat,317,salt,stat(cr::Evade));
            blocked=!evade && roll(seat,319,salt,stat(cr::Shield));
            if(cr::hostile(target))guard+=cr::modifier(seat,cr::Weaken,target);
        }
    }
    damage=(damage+extra)*(1.f+bonus*.01f);
    if(nativeCrit)damage*=1+cr::stat(seat,cr::CriticalPower,target)*.01f;
    else if(critical)damage*=2+cr::stat(seat,cr::CriticalPower,target)*.01f;
    if(evade || blocked)damage=0;
    if(book.advanced){
        if(incoming){
            damage=creatureDamage(target,actor,damage);
            damage*=1+cr::reduction(seat,cr::Guard)*.01f;
        }else damage*=1-cr::reduction(seat,cr::Damage)*.01f;
    }
    if(guard)damage*=1.f-std::min(90u,guard)*.01f;
    if(incoming)creatureLeech(target,std::min(real(cr::hero(seat)+172),damage));
    if(leech && real(target+552)>0){
        Effect heal{};heal.kind=Effect::Heal;
        restore(seat,heal,unsigned(std::min(damage,real(target+552))*std::min(100u,leech)*.01f));
    }
    if(book.advanced){
        if(incoming)cr::dispatch(seat,evade?cr::Dodge:blocked?cr::Block:cr::Hurt,cr::hostile(target)?target:0);
        else if(cr::hostile(target)){
            cr::dispatch(seat,cr::Hit,target,&damage);
            if(critical || nativeCrit)cr::dispatch(seat,cr::Crit,target,&damage);
            if(damage>=real(target+552))cr::dispatch(seat,cr::Kill,target,&damage);
        }
    }
    bits=std::bit_cast<unsigned>(damage);
}
inline void incomingHit(unsigned actor,unsigned caller){
    if(caller!=(rta_layout::pal?0x1a64d0u:0x1a5b98u) || !actorAddress(actor) || !registry().composite)return;
    unsigned bits=ld32(actor+200);
    combat(actor,ld32(actor+740),bits,true);
    st32(actor+200,bits);
}
inline void outgoingHit(unsigned enemy,unsigned &bits,unsigned attacker=0){
    if(!registry().composite || !actorAddress(enemy) || ld32(marker)!=magic)return;
    // Keep periodic damage separate from directed weapon modifiers.
    if(registry().advanced && attacker!=enemy && (findPet(attacker) || findPet(enemy)))
        bits=std::bit_cast<unsigned>(creatureDamage(attacker,enemy,std::bit_cast<float>(bits)));
    if(auto pet=petSpec(findPet(enemy)))bits=std::bit_cast<unsigned>(std::bit_cast<float>(bits)*(100-pet->guard)/100.f);
    // The credited attacker may already have been replaced by the owner.
    // Status ticks can be self-inflicted. They must not inherit outgoing
    // damage bonuses or display as another attack by this companion.
    auto sourcePet=attacker==enemy?0:findPet(attacker);
    if(std::getenv("RTA_SKILL_TRACE") && std::bit_cast<float>(bits)>0)
        std::fprintf(stderr,"[skill-hit] target=%x attacker=%x credit=%x damage=%.2f hp=%.2f\n",enemy,attacker,ld32(enemy+740),std::bit_cast<float>(bits),real(enemy+552));
    if(auto pet=petSpec(sourcePet)){
        bits=std::bit_cast<unsigned>(std::bit_cast<float>(bits)*pet->damage/100.f);
        // A short per-owner ring is part of rollback state. The renderer never
        // writes hit events or changes the killer to get a floating label.
        float amount=std::min(real(enemy+552),std::bit_cast<float>(bits));
        creatureLeech(attacker,amount);
        if(amount>0 && amount<10000000.f){
            unsigned seat=ld8(ld32(sourcePet)+90),b=petSeat(seat),n=ld32(b+848);
            if(rules::hostile(enemy)){
                float dealt=std::bit_cast<float>(bits);
                rules::dispatch(seat,rules::PetHit,enemy,&dealt);
                bits=std::bit_cast<unsigned>(dealt);
            }
            unsigned row=b+852+24*(n%7),tick=ld32(bank+3600+seat*4);
            st32(b+848,n+1);st32(row,0x48495431);st32(row+4,tick);
            st32(row+8,std::max(1u,unsigned(amount+.5f)));
            for(unsigned k=0;k<3;k++)st32(row+12+4*k,ld32(enemy+16+4*k));
            if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[pets] hit %x for %u\n",enemy,ld32(row+8));
        }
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
    if(registry().advanced && attacker!=enemy && !findPet(enemy))
        bits=std::bit_cast<unsigned>(creatureDamage(attacker,enemy,std::bit_cast<float>(bits)));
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
            if(auto owner=registry().find(ld32(r+12)))
                art::trigger(owner->id,ld8(p+90),"departure",real(p+16),real(p+20),real(p+24));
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
    const bool trackEnemy=registry().advanced && rules::hostile(p);
    if(!trackEnemy && ld32(base)!=p)return false;
    // Validate the spawn once before reading any of its five timers. The
    // status loop can change health and credit, but never recycles a slot.
    const unsigned first=timer(p,0);
    if(trackEnemy)st32(base+156,rules::tick(0)+1);
    bool hold=false;
    for(unsigned k=0;k<5;k++){
        unsigned a=first+k*28,left=ld32(a);
        if(!left)continue;
        if(!foe(p)){st32(a,0);continue;}
        unsigned n=ld32(a+4)*ld32(a+8);
        st32(a,left-1);
        if(k==1)hold=true;
        else if(k==2)hold|=(left*37)%100<std::min(95u,n);
        else if((left-1)%30==0){
            if(registry().advanced && ld32(a+16)==0x52554c45){
                unsigned owner=ld32(a+12);
                if(actorAddress(owner) && ld32(owner+968)<4 && rules::actor(ld32(owner+968))==owner)
                    rules::secondary(ld32(owner+968),p,float(n));
                continue;
            }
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
    if(s->shape==2){
        if(s->travel.count>1){
            auto lane=a+48+ld32(a+60);
            st8(lane,ld8(lane)+1);
        }
        st32(a+16,0);
        if(s->travel.bounce && count>=s->travel.pierce)put(a+24,0);
    }
    if(s->shape==3){st32(a+16,0);put(a+24,0);}
    st16(packet+36,s->element==4?65535:21+s->element);
    if(!foe(p))return;
    if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[skills] hit %u enemy %u element %u base %u-%u status %u\n",s->slot,ld8(p+560),ld16(packet+36),ld32(damage),ld32(damage+4),s->status);
    unsigned caster=ld32(w+12);
    if(caster==ld32(prediction))return;
    if(s->shape==4)apply(p,0,*s,ld32(damage),caster,ld32(a+28));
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
    art::trigger(s->id,seat,"impact",real(p+16),real(p+20),real(p+24));
    petBurst(seat,p,s->travel.hitFx);
    rules::dispatch(seat,rules::Contact,p,nullptr,s->slot);
    bool trigger=s->trigger==0 || (s->trigger==1 && real(hp)<real(hp+4)*.5f) ||
        (s->trigger==2 && real(p+552)<real(p+556)*.5f) || (s->trigger==3 && !count);
    unsigned roll=(ld32(bank+3600+seat*4)*37u+ld8(p+560)*73u+count*13u)%100;
    if(!trigger || roll>=s->value(12,ld32(a+28),s->chance))return;
    if(s->status)apply(p,s->status,*s,s->value(8,ld32(a+28),s->strength),caster,ld32(a+28));
    for(unsigned off:{0u,4u})st32(damage+off,ld32(damage+off)+s->value(11,ld32(a+28),s->bonus));
    if(s->value(10,ld32(a+28),s->drain) && real(hp)>0)put(hp,std::min(real(hp+4),real(hp)+std::min(real(p+552),float(ld32(damage)))*s->value(10,ld32(a+28),s->drain)*.01f));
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
    if((impact && !s->impact && !s->travel.impactSound) || (!impact && !s->sound))return fallback;
    auto str=impact?(s->travel.impactSound?casts[s->travel.impactSound]:hits[s->impact]):casts[s->sound];
    unsigned addr=extra(s->slot-102)+(impact?448:400);
    for(unsigned i=0;;i++){st8(addr+i,str[i]);if(!str[i])break;}
    return addr;
}
}
