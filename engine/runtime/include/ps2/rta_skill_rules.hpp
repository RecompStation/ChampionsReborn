inline float real(unsigned a){return std::bit_cast<float>(ld32(a));}
inline void put(unsigned a,float v){st32(a,std::bit_cast<unsigned>(v));}
inline float squared(float x,float y){return x*x+y*y;}
inline bool actorAddress(unsigned p){return p>=0x100000 && p<0x1fff800 && !(p&3);}
constexpr unsigned effects=0x60000;
inline bool foe(unsigned p){
    if(!actorAddress(p) || (ld32(p+12)&(32|8|1))!=32 || !(real(p+552)>0))return false;
    for(unsigned i=0;i<4;i++)if(ld32(party+i*0x4c30+0x43d8)==p)return false;
    return true;
}
// One timer per enemy and status. Check both object and spawn coordinates
// before carrying effects across a recycled enemy slot.
inline unsigned timer(unsigned p,unsigned kind){
    unsigned a=effects+ld8(p+560)*160;
    if(ld32(a)!=p || ld32(a+4)!=ld32(p+948) || ld32(a+8)!=ld32(p+952) || ld32(a+12)!=ld32(p+72)){
        st32(a,p);st32(a+4,ld32(p+948));st32(a+8,ld32(p+952));st32(a+12,ld32(p+72));
        for(unsigned n=0;n<5;n++)st32(a+16+n*28,0);
        st32(a+32,0);st32(a+156,0);
    }
    return a+16+kind*28;
}
inline void apply(unsigned p,unsigned kind,const Skill& s,unsigned power,unsigned owner,unsigned n=1){
    unsigned a=timer(p,kind),remaining=ld32(a);
    unsigned limit=s.value(7,n,s.stacks),duration=s.value(6,n,s.duration);
    unsigned stacks=remaining && s.stacking==2?std::min(limit,ld32(a+4)+1):1;
    st32(a,s.stacking==1?std::min(duration*limit,remaining+duration):duration);
    st32(a+4,stacks);st32(a+8,power);st32(a+12,owner);
    if(kind)st32(a+16,0);
}
// Included after the skill adapter's guest memory helpers, inside ps2::skills.
// All per-player state rolls back with EE RAM. 384 counters (48 learned
// entries x 8 rules) and 48 live effects per player. No host frame clock.
namespace rules {
constexpr unsigned state=skill_geometry::ruleBase, stride=skill_geometry::ruleStride;
static_assert(state+4*stride<=0x70000);
enum Event {Hit,Crit,Kill,Hurt,Dodge,Block,Cast,Contact,Periodic,PetDeath,Learned,PetHit};
enum Action {Blast,Heal,Mana,Freeze,Slow,Burn,Poison,Push,Pull,Dash,Damage,Critical,
    CriticalPower,Evade,Shield,Guard,Life,ManaDrain,HealthMax,ManaMax,Cooldown,
    Strength,Intelligence,Dexterity,Stamina,Weaken,Expose,PartyHeal,HealthRegen,ManaRegen,
    Armor,Fire,Cold,PoisonResist,Disease,Magic,AttackSpeed,ManaDiscount,Experience,Gold,Movement};
inline unsigned hero(unsigned seat){return party+seat*0x4c30;}
inline unsigned actor(unsigned seat){return ld32(hero(seat)+0x43d8);}
inline unsigned tick(unsigned seat){return ld32(bank+3600+seat*4);}
inline unsigned live(unsigned seat){return skill_geometry::liveRecords(seat);}
inline void nativeCritical(unsigned owner,unsigned enemy){
    if(!registry().advanced || !actorAddress(owner) || !actorAddress(enemy))return;
    unsigned seat=ld32(owner+968);
    if(seat>=4 || actor(seat)!=owner || owner==ld32(prediction))return;
    st32(live(seat)-48,enemy);st32(live(seat)-44,tick(seat));
}
inline bool consumeCritical(unsigned seat,unsigned enemy){
    if(!registry().advanced || !enemy || ld32(live(seat)-48)!=enemy)return false;
    st32(live(seat)-48,0);
    return ld32(live(seat)-44)==tick(seat);
}
inline bool buff(unsigned k){return (k>=Damage && k<=Stamina) || (k>=HealthRegen && k<=Movement);}
inline bool hostile(unsigned p){return foe(p) && !(ld32(p+12)&0x4000);}
inline bool sameSpawn(unsigned a,unsigned p){
    return ld32(a)==p && ld32(a+4)==ld32(p+948) && ld32(a+8)==ld32(p+952) && ld32(a+12)==ld32(p+72);
}
template<class F> inline void enemies(F visit){
    for(unsigned a=effects;a<state;a+=160){
        unsigned p=ld32(a);
        if(!ld32(a+156) || tick(0)-(ld32(a+156)-1)>120 || !hostile(p) || !sameSpawn(a,p) || ld8(p+560)!=(a-effects)/160)continue;
        if(!visit(p))break;
    }
}
inline float dist(unsigned p,float x,float y){return squared(real(p+16)-x,real(p+20)-y);}
inline unsigned choose(unsigned owner,unsigned radius,bool weakest){
    unsigned best=0;
    float score=1e30f;
    enemies([&](unsigned p){
        float d=dist(p,real(owner+16),real(owner+20));
        float v=weakest?real(p+552):d;
        if(d<=144.f*radius*radius && v<score){score=v;best=p;}
        return true;
    });
    return best;
}
inline void aim(unsigned owner,const Travel& t){
    if(!t.facing)return;
    unsigned p=choose(owner,t.aimRange,t.facing==2);
    if(!p)return;
    float dx=real(p+16)-real(owner+16),dy=real(p+20)-real(owner+20);
    if(squared(dx,dy)>0.001f)st16(owner+56,unsigned(65536+std::atan2(dy,dx)*10430.37835f));
}
inline bool equipped(unsigned seat,unsigned filter){
    if(!filter)return true;
    unsigned hand=hero(seat)+0x43f0,one=ld32(hand),two=ld32(hand+8),item=two?two:one;
    if(filter==1)return !item;
    if(filter==2)return one && !two;
    if(filter==4)return one && ld32(hand+4) && !two;
    if(filter==5)return ld32(hand+12)!=0 && !two;
    if(!actorAddress(item))return false;
    unsigned offset=ld32(item)-(rta_layout::pal?0x3f8f50u:0x3f7650u);
    if(offset%64 || offset>=607*64)return false;
    unsigned id=offset/64;
    bool bow=id<10 || id==555,staff=(id>=111 && id<=119)||id==550;
    bool sword=(id>=14 && id<=31)||id==121||id==551;
    bool axe=(id>=32 && id<=45)||id==562;
    switch(filter){
    case 3:return two && !bow;
    case 6:return bow;
    case 7:return id>=414 && id<=433;
    case 8:return sword||axe||(id>=46 && id<=60)||id==549||id==553||id==560;
    case 9:return staff||(id>=69 && id<=110)||id==120||id==552||id==556||id==557||id==561;
    case 10:return (id>=11 && id<=13)||(id>=61 && id<=68)||id==554||id==558||id==559;
    case 11:return sword;
    case 12:return axe;
    case 13:return staff;
    }
    return false;
}
inline unsigned modifier(unsigned seat,unsigned action,unsigned target=0,bool penalty=false){
    unsigned total=0;
    for(unsigned a=live(seat);a<live(seat)+3072;a+=64)
        if(ld32(a) && ld32(a+4)==action && (!buff(action) || ld32(a+28)==unsigned(penalty)) && ld32(a+8)==target && ld32(a+12)==actor(seat) &&
           (!target || (ld32(a+48)==ld32(target+72) && ld32(a+52)==ld32(target+948) && ld32(a+56)==ld32(target+952))))
            total+=ld32(a+16)*ld32(a+20);
    return total;
}
// Recipient effects live in the source seat so changing class, death and
// expiry use the same cleanup as self buffs. Never resolve a recycled target.
inline unsigned received(unsigned p,unsigned action,bool penalty=false){
    if(!actorAddress(p) || !registry().advanced)return 0;
    unsigned n=0;
    for(unsigned src=0;src<4;src++)if(actorAddress(actor(src)))n+=modifier(src,action,p,penalty);
    return std::min(n,10000u);
}
inline unsigned reduction(unsigned seat,unsigned action){
    return std::min(100u,modifier(seat,action,0,true)+received(actor(seat),action,true));
}
inline bool matches(unsigned seat,const CombatRule& r,unsigned p){
    unsigned h=hero(seat),a=actor(seat);
    bool all=true,any=false,used=false;
    auto test=[&](bool ok){used=true;all&=ok;any|=ok;};
    bool gear=equipped(seat,r.weapon);
    if(r.weapon && r.match<2)test(gear);
    if(r.health)test(real(h+172)*100<=real(h+176)*r.health);
    if(r.mana)test(real(h+192)*100<=real(h+196)*r.mana);
    if(r.enemyHealth)test(hostile(p) && real(p+552)*100<=real(p+556)*r.enemyHealth);
    if(r.distance)test(hostile(p) && actorAddress(a) && dist(p,real(a+16),real(a+20))<=144.f*r.distance*r.distance);
    if(r.status)test(hostile(p) && (r.status<=4?ld32(timer(p,r.status)):modifier(seat,r.status==5?Weaken:Expose,p)));
    if(r.match==2)return gear && (!used || any);
    if(r.match==3)return (r.weapon && gear) || (used && all);
    return !used || (r.match?any:all);
}
template<class F> inline void learned(unsigned seat,F visit){
    registry().eachLearned(hero(seat),original(0)-18584-2760,ld32,ld8,visit);
}
inline unsigned stat(unsigned seat,unsigned kind,unsigned p=0){
    if(!registry().advanced || seat>=4 || ld32(marker)!=magic)return 0;
    unsigned n=modifier(seat,kind)+received(actor(seat),kind);
    learned(seat,[&](const Skill& s,unsigned rank){
        for(auto &r:s.combatRules)if(r.event==Learned && r.action==kind && matches(seat,r,p))
            n+=r.amount+(rank-1)*r.growth;
    });
    return std::min(10000u,n);
}
inline unsigned playerStat(unsigned h,unsigned k){
    return (h-party)%0x4c30?0:stat((h-party)/0x4c30,k);
}
inline void haste(unsigned h,unsigned& bits){
    if(auto n=playerStat(h,AttackSpeed))
        bits=std::bit_cast<unsigned>(std::bit_cast<float>(bits)*(1+std::min(n,100u)*.01f));
}
inline void discount(unsigned h,unsigned& bits){
    if(auto n=playerStat(h,ManaDiscount))
        bits=std::bit_cast<unsigned>(std::bit_cast<float>(bits)*(1-std::min(n,100u)*.01f));
}
inline void reward(unsigned seat,unsigned& amount,unsigned kind){
    if(amount && amount<=99999999)if(auto n=stat(seat,kind))
        amount+=unsigned((std::uint64_t(amount)*std::min(300u,n))/100);
}
inline void mana(unsigned seat,unsigned n){
    unsigned at=hero(seat)+192;
    if(real(at)<real(at+4))put(at,std::min(real(at+4),real(at)+n));
}
// Record fields: key, action, subject, owner, amount, stacks, remaining,
// next update, X/Y, caster X/Y, spawn signature and rule index.
inline unsigned reserve(unsigned seat,unsigned key,const CombatRule& r,unsigned p,unsigned n,unsigned remaining){
    unsigned empty=0;
    for(unsigned a=live(seat);a<live(seat)+3072;a+=64){
        if(!ld32(a)){if(!empty)empty=a;continue;}
        if(ld32(a)!=key || ld32(a+4)!=r.action || ld32(a+8)!=p || ld32(a+12)!=actor(seat))continue;
        if(p && (ld32(a+48)!=ld32(p+72)||ld32(a+52)!=ld32(p+948)||ld32(a+56)!=ld32(p+952)))continue;
        if(r.stacking==3)return 0;
        st32(a+16,n);
        st32(a+20,r.stacking==2?std::min(r.stacks,ld32(a+20)+1):1);
        st32(a+24,r.stacking==1?std::min(remaining*r.stacks,ld32(a+24)+remaining):remaining);
        return a;
    }
    if(!empty)return 0;
    unsigned a=empty;
    st32(a,key);st32(a+4,r.action);st32(a+8,p);st32(a+12,actor(seat));
    st32(a+28,r.change);st32(a+16,n);st32(a+20,1);st32(a+24,remaining);
    if(p){put(a+32,real(p+16));put(a+36,real(p+20));st32(a+48,ld32(p+72));st32(a+52,ld32(p+948));st32(a+56,ld32(p+952));}
    return a;
}
inline void secondary(unsigned seat,unsigned p,float n){
    // Mirror the enemy hit commit (HP, accumulated damage, credit) without
    // entering the outgoing attack hook again.
    put(p+552,real(p+552)-n);
    put(p+200,real(p+200)+n);
    st32(p+740,actor(seat));
}
inline bool inside(const CombatRule& r,unsigned owner,unsigned p,float x,float y){
    float dx=real(p+16)-x,dy=real(p+20)-y,d=squared(dx,dy);
    if(!r.footprint)return d<=144.f*r.radius*r.radius;
    float angle=ld16(owner+56)*.00009587379924f;
    float forward=dx*std::cos(angle)+dy*std::sin(angle);
    if(r.footprint==1)return d<=144.f*r.radius*r.radius &&
        skill_geometry::cone(dx,dy,std::cos(angle),std::sin(angle),r.arc);
    return forward>=0 && forward<=12.f*r.radius && std::abs(dx*std::sin(angle)-dy*std::cos(angle))<=6.f*r.width;
}
inline bool playerAlive(unsigned p){
    for(unsigned i=0;i<4;i++)if(actor(i)==p && real(hero(i)+172)>0)return true;
    return false;
}
inline bool pulse(unsigned seat,unsigned key,const CombatRule& r,unsigned n,unsigned primary,
                  float x,float y,float *direct){
    unsigned owner=actor(seat),hits=0;
    auto affect=[&](unsigned p){
        if(!hostile(p) || !inside(r,owner,p,x,y))return true;
        if(r.action==Blast){
            if(p==primary && direct)*direct+=n;
            else secondary(seat,p,n);
        }else if(r.action>=Freeze && r.action<=Poison){
            unsigned kind=r.action-Freeze+1;
            if(r.stacking==3 && ld32(timer(p,kind)))return true;
            Skill s{};s.stacking=r.stacking;s.duration=r.duration;s.stacks=r.stacks;
            apply(p,kind,s,n,owner);
            st32(timer(p,kind)+16,0x52554c45);
        }else if(r.action==Push || r.action==Pull){
            auto a=reserve(seat,key,r,p,n,n*12);
            if(!a)return true;
            put(a+32,p==primary?real(owner+16):x);put(a+36,p==primary?real(owner+20):y);
        }else if(!reserve(seat,key,r,p,n,r.duration))return true;
        return ++hits<r.limit;
    };
    if(primary && !r.primary && !affect(primary))return true;
    enemies([&](unsigned p){return p==primary || affect(p);});
    return hits!=0;
}

inline unsigned heldButtons(unsigned seat){
    // The guest's confirmed pad record has held, edge and repeat at 8/12/16.
    return ld32(rta_layout::yes+28+seat*88+8)&0xff;
}
inline void burst(unsigned seat,unsigned anchor,unsigned visual,float x,float y){
    if(!visual)return;
    petBurst(seat,anchor,visual);
    unsigned fx=petSeat(seat)+560+((ld32(petSeat(seat)+548)-1)%12)*24;
    put(fx+12,x);put(fx+16,y);
}
inline void linger(unsigned seat,unsigned anchor,const Travel& t,float x,float y){
    if(t.lingerFx)burst(seat,anchor,t.lingerFx|(t.lingerTicks<<8),x,y);
}
// A directed rule can travel independently of the donor. Only the destination
// is sampled at launch. No target pointer is dereferenced after a slot changes.
constexpr unsigned projectile=skill_geometry::shotTag;
inline bool launch(unsigned seat,unsigned key,const CombatRule& r,unsigned n,unsigned p,float x,float y){
    unsigned owner=actor(seat);
    for(unsigned a=live(seat);a<live(seat)+3072;a+=64){
        if(ld32(a))continue;
        st32(a,key);st32(a+4,projectile);st32(a+8,0);st32(a+12,owner);
        st32(a+16,n);st32(a+20,r.trail);st32(a+24,3600);
        put(a+32,real(owner+16));put(a+36,real(owner+20));put(a+40,x);put(a+44,y);
        st32(a+48,p);st32(a+52,p?ld32(p+72):0);
        st32(a+56,p?ld32(p+948):0);st32(a+60,p?ld32(p+952):0);
        return true;
    }
    return false;
}
inline bool fire(unsigned seat,unsigned key,const CombatRule& r,unsigned n,unsigned p,float* direct,
                 unsigned impact=0){
    unsigned owner=actor(seat),anchor=owner;
    bool area=r.recipient || (!buff(r.action) && r.action!=Heal && r.action!=Mana && r.action!=PartyHeal);
    if(area && !impact){
        if(!r.origin)anchor=p;
        if(r.origin==2 || r.origin==3)anchor=choose(owner,r.reach,r.origin==3);
        if(!actorAddress(anchor))return false;
    }
    float x=real(anchor+16),y=real(anchor+20);
    if(area && !impact && r.origin==4){
        // Native heading is one turn in 65536 units.
        float radians=ld16(owner+56)*.00009587379924f;
        float range=12.f*(r.action==Dash?n:r.delivery?r.reach:r.radius);
        x+=std::cos(radians)*range;y+=std::sin(radians)*range;
    }
    if(impact){
        x=real(impact+40);y=real(impact+44);
    }else if(r.delivery)return launch(seat,key,r,n,p,x,y);
    if(r.afterFx)burst(seat,anchor,r.afterFx|(r.afterTicks<<8),x,y);
    if(buff(r.action) || r.recipient){
        unsigned applied=0;
        auto grant=[&](unsigned subject){
            if(applied>=r.limit || !actorAddress(subject) || !inside(r,owner,subject,x,y))return;
            if(r.action==Heal || r.action==Mana){
                unsigned at=subject+552;
                for(unsigned j=0;j<4;j++)if(actor(j)==subject)at=hero(j)+(r.action==Heal?172:192);
                if(real(at)>=real(at+4))return;
                put(at,std::min(real(at+4),real(at)+n));
            }else if(!reserve(seat,key,r,subject==owner?0:subject,n,r.duration))return;
            ++applied;
            burst(seat,subject,r.visual,real(subject+16),real(subject+20));
        };
        if(!r.recipient){
            if(!reserve(seat,key,r,0,n,r.duration))return false;
        }else{
            if(r.recipient==5){
                if(!r.primary && hostile(p))grant(p);
                enemies([&](unsigned q){if(q!=p)grant(q);return applied<r.limit;});
            }else if(r.recipient==4){
                for(unsigned j=0;j<6;j++){
                    auto rec=petRecord(seat,j);
                    if(alivePet(rec,seat))grant(ld32(rec));
                }
            }else{
                unsigned nearest=0;
                for(unsigned j=0;j<4;j++){
                    auto q=actor(j);
                    if(!actorAddress(q) || real(hero(j)+172)<=0 || (j==seat && r.recipient!=2))continue;
                    if(r.recipient!=3)grant(q);
                    else if(inside(r,owner,q,x,y) && (!nearest || dist(q,x,y)<dist(nearest,x,y)))nearest=q;
                }
                if(nearest)grant(nearest);
            }
            return applied!=0;
        }
    }else if(r.action==Heal || r.action==PartyHeal){
        Effect e{};e.kind=r.action==Heal?Effect::Heal:Effect::PartyHeal;e.radius=r.radius;
        restore(seat,e,n);
    }else if(r.action==Mana)mana(seat,n);
    else if(r.action==Dash){
        auto a=reserve(seat,key,r,0,n,n*12);
        if(!a)return false;
        put(a+32,x);put(a+36,y);
    }else{
        bool hit=pulse(seat,key,r,n,p,x,y,direct);
        if(r.repeats>1){
            auto a=reserve(seat,key,r,0,n,r.repeats-1);
            if(!a)return hit;
            st32(a+28,r.delay);put(a+32,x);put(a+36,y);
            put(a+40,real(owner+16));put(a+44,real(owner+20));
            st32(a+60,p);st32(a+48,heldButtons(seat));
        }else if(!hit)return false;
    }
    burst(seat,anchor,r.visual,x,y);
    return true;
}
inline void dispatch(unsigned seat,unsigned event,unsigned p=0,float *direct=nullptr,unsigned slot=0){
    if(!registry().advanced || seat>=4 || !actorAddress(actor(seat)) || real(hero(seat)+172)<=0)return;
    if(ld32(live(seat)-64)!=actor(seat) || ld32(live(seat)-52)!=ld32(actor(seat)+72)){
        for(unsigned b=state+seat*stride;b<live(seat)+3072;b+=4)st32(b,0);
        st32(live(seat)-64,actor(seat));st32(live(seat)-52,ld32(actor(seat)+72));
        put(live(seat)-60,real(actor(seat)+16));put(live(seat)-56,real(actor(seat)+20));
    }
    unsigned now=tick(seat);
    learned(seat,[&](const Skill& s,unsigned rank){
        if(slot && s.slot!=slot)return;
        bool success=false;
        for(unsigned i=0;i<s.combatRules.size();i++){
            auto& r=s.combatRules[i];
            bool chain=success;success=false;
            if(r.event!=event || (r.dependency==1 && !chain) || !matches(seat,r,p))continue;
            if(r.dependency==2){
                bool active=false;
                for(unsigned src=0;src<4 && !active;src++){
                    for(unsigned a=live(src);a<live(src)+3072;a+=64){
                        unsigned subject=ld32(a+8);
                        if(ld32(a) && buff(ld32(a+4)) && !ld32(a+28) && ld32(a+12)==actor(src) &&
                           ((!subject && src==seat) || (subject==actor(seat) && ld32(a+48)==ld32(subject+72)))){active=true;break;}
                    }
                }
                if(!active)continue;
            }
            unsigned index=0;
            while(index<47 && ld16(hero(seat)+0x4b08+4*index)!=s.slot)index++;
            if(index==47)continue;
            unsigned key=s.slot*8+i,c=state+stride*seat+(index*8+i)*8;
            unsigned count=ld16(c)==key?ld16(c+2):0,last=ld16(c)==key?ld32(c+4):0;
            if(last && now-(last-1)<r.interval)continue;
            if(event==Periodic && !last && now<r.interval)continue;
            st16(c,key);st16(c+2,++count);
            if(event==Periodic)st32(c+4,now+1);
            else if(!last)st32(c+4,0);
            if(count%r.every || !roll(seat,key,count+(p?ld8(p+560):0),r.chance))continue;
            success=fire(seat,key,r,r.amount+(rank-1)*r.growth,p,direct);
            if(success)st32(c+4,now+1);
        }
    });
}
inline void update(unsigned seat,unsigned owner){
    if(!registry().advanced || actor(seat)!=owner || !actorAddress(owner))return;
    // eachLearned reserves the last row as a terminator. Its unused counter
    // row holds the per-seat position and owner cookie, also restored on rewind.
    unsigned pos=live(seat)-64;
    if(ld32(pos)!=owner || ld32(pos+12)!=ld32(owner+72)){
        for(unsigned b=state+seat*stride;b<live(seat)+3072;b+=4)st32(b,0);
        st32(pos,owner);st32(pos+12,ld32(owner+72));
        put(pos+4,real(owner+16));put(pos+8,real(owner+20));
    }
    float dx=real(owner+16)-real(pos+4),dy=real(owner+20)-real(pos+8);
    // Ignore warps and forced displacement. Store the adjusted sample to
    // avoid feeding the bonus back into next update's displacement.
    if(real(hero(seat)+172)>0 && squared(dx,dy)>0 && squared(dx,dy)<=64){
        float extra=std::min(100u,stat(seat,Movement))*.01f-std::min(95u,reduction(seat,Movement))*.01f;
        put(owner+16,real(owner+16)+dx*extra);put(owner+20,real(owner+20)+dy*extra);
    }
    bool alive=real(hero(seat)+172)>0;
    for(unsigned a=live(seat);a<live(seat)+3072;a+=64){
        unsigned key=ld32(a);
        if(!key)continue;
        auto s=registry().find(key/8);
        unsigned p=ld32(a+8),k=ld32(a+4),left=ld32(a+24);
        if(!alive || !s || key%8>=s->combatRules.size() || !rank(seat,key/8) || owner!=ld32(a+12) ||
           (p && (!actorAddress(p) || !(buff(k)?(playerAlive(p)||findPet(p)||hostile(p)):hostile(p)) ||ld32(a+48)!=ld32(p+72)||ld32(a+52)!=ld32(p+948)||ld32(a+56)!=ld32(p+952)))){
            st32(a,0);continue;
        }
        auto& r=s->combatRules[key%8];
        if(k==projectile){
            float dx=real(a+40)-real(a+32),dy=real(a+44)-real(a+36);
            float distance=std::sqrt(squared(dx,dy)),step=r.speed*.2f;
            if(distance<=step){
                unsigned primary=ld32(a+48);
                if(!actorAddress(primary) || ld32(primary+72)!=ld32(a+52) ||
                   ld32(primary+948)!=ld32(a+56) || ld32(primary+952)!=ld32(a+60))primary=0;
                st32(a,0);
                fire(seat,key,r,ld32(a+16),primary,nullptr,a);
                continue;
            }
            put(a+32,real(a+32)+dx*step/distance);put(a+36,real(a+36)+dy*step/distance);
            --left;
        }else if(k==Dash || ((k==Push || k==Pull) && p)){
            unsigned subject=p?p:owner;
            float dx=real(a+32)-real(subject+16),dy=real(a+36)-real(subject+20);
            float d=std::sqrt(squared(dx,dy));
            if(!(d>1)){st32(a,0);continue;}
            unsigned step=std::min(left,(tick(seat)*r.speed)/5-((tick(seat)-1)*r.speed)/5);
            float scale=(k==Push?-float(step):std::min(float(step),d))/d;
            put(subject+16,real(subject+16)+dx*scale);put(subject+20,real(subject+20)+dy*scale);
            left-=step;
        }else if(p || buff(k)){
            if(p && !playerAlive(p)){
                if(k==HealthRegen && tick(seat)%60==0 && real(p+556)>real(p+552))
                    put(p+552,std::min(real(p+556),real(p+552)+ld32(a+16)*ld32(a+20)));
                if(k==Movement){
                    float mx=real(p+16)-real(a+32),my=real(p+20)-real(a+36);
                    if(left<r.duration && squared(mx,my)<=64){
                        float scale=std::min(r.change?95u:100u,ld32(a+16)*ld32(a+20))*(r.change?-.01f:.01f);
                        put(p+16,real(p+16)+mx*scale);put(p+20,real(p+20)+my*scale);
                    }
                    put(a+32,real(p+16));put(a+36,real(p+20));
                }
            }
            left--;
        }
        else{
            if(r.sustain==3 && !(heldButtons(seat)&ld32(a+48))){st32(a,0);continue;}
            if(r.sustain==1 && dist(owner,real(a+40),real(a+44))>36){st32(a,0);continue;}
            if(ld32(a+28)>1){st32(a+28,ld32(a+28)-1);continue;}
            if(real(hero(seat)+192)<r.upkeep){st32(a,0);continue;}
            if(r.upkeep)put(hero(seat)+192,real(hero(seat)+192)-r.upkeep);
            float x=r.sustain==2?real(owner+16):real(a+32),y=r.sustain==2?real(owner+20):real(a+36);
            pulse(seat,key,r,ld32(a+16)*ld32(a+20),ld32(a+60),x,y,nullptr);
            burst(seat,owner,r.visual,x,y);
            st32(a+28,r.delay);left--;
        }
        st32(a+24,left);
        if(!left)st32(a,0);
    }
    put(pos+4,real(owner+16));put(pos+8,real(owner+20));
    if(!alive)return;
    if(tick(seat)%60==0){
        Effect e{};e.kind=Effect::Heal;
        restore(seat,e,stat(seat,HealthRegen));
        mana(seat,stat(seat,ManaRegen));
    }
    for(unsigned i=0;i<6;i++){
        auto a=petRecord(seat,i),p=ld32(a);
        if(actorAddress(p) && ld32(a+8)==owner && ld32(a+4)==ld32(p+72) && real(p+552)<=0){
            st32(a,0);dispatch(seat,PetDeath,p);
        }
    }
    dispatch(seat,Periodic);
}
} // namespace rules
