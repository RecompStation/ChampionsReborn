#pragma once
#include "campaign_walk.hpp"
#include "ps2/rta_skill_geometry.hpp"

namespace champions::assets {
// A single lift patrol. The test hero borrows the rank-one pack skill without
// changing the installed skill tree, character or equipment on the card.
struct Patrol {
    enum Team { Hero, Friendly, Goblin };
    static bool hostile(Team a,Team b){return (a==Goblin)!=(b==Goblin);}
    enum Motion { Idle, Run, Strike, Heavy, Hurt, Death };
    struct Gear {int damage,armor;};
    struct Creature {const char* name; Team team; int hp; Gear gear; float speed;};
    static constexpr Creature wave[]={
        {"Goblin Recruit",Goblin,32,{10,0},105},
        {"Goblin Soldier",Goblin,94,{16,4},122}
    };
    static constexpr Gear leather{12,3};
    struct Skill {Id cost,delay,power,radius;} nova{};
    Asset enemy;
    std::array<animation::Rig,5> clips;
    std::array<animation::Rig,2> attacks;
    Vec post{},pos{};
    int stage{},hp{},health=100,mana=60,cooldown{},swing{},recovery{},age{},grace{},regen{};
    bool casting{},dropped{},enraged{};
    Motion motion=Idle;
    float heading{},fraction{};
    bool cleared()const{return stage==2;}
    int weaponBonus{},armorBonus{},maxMana=60,tier=1,levelBonus=0;
    // Standalone preview and room sessions retain their original combat defaults.
    enum Cast {NoCast,Attack,Heal,Ward,Control,Drain,Poison,Summon,Charge};
    struct Ally {
        Vec position{};
        int life=100,capacity=100,guard=0;
        void take(int amount){life=std::max(0,life-std::max(1,amount*(100-guard)/100));}
    };
    unsigned spellId{};
    int converted{},groupHeal{};
    bool spentCorpse{},revive{};
    bool supportsCast()const{return linked && (cast==Heal || cast==Ward || cast==Summon);}
    bool hasCorpse(const Walk& w)const{return dropped && !spentCorpse && nearby(w);}
    int imbued{},weaponPower{},healingTicks{},healAmount{};
    int cast=Attack,critical{},meter{},ward{},stun{},poison{},summoned{},power{};
    bool ranged=false,linked=false;
    int players=1;
    // Extra attackers share one target. Preserve the original solo encounter.
    int maxHp()const{return cleared()?0:wave[stage].hp*(2+players-1)/2;}
    int attack()const{return (linked?0:leather.damage)+weaponBonus+levelBonus+(imbued?weaponPower:0);}
    int armor()const{return (linked?0:leather.armor)+armorBonus+(ward?5:0);}
    void equip(int damage,int defense,int magic){
        require(damage>=0 && damage<=18 && defense>=0 && defense<=12 && magic>=0 && magic<=30);
        weaponBonus=damage;
        armorBonus=defense;
        maxMana=60+magic;
        if(!linked)mana=std::min(maxMana,mana);
    }
    void reset(){
        pos=post;
        hp=maxHp();
        grace=45;
        motion=Idle;
        spentCorpse=revive=false;
        converted=groupHeal=0;
        stun=poison=imbued=healingTicks=ward=summoned=0;
        swing=recovery=age=0;
        enraged=casting=false;
    }
    void load(Reader& r,Walk& w,const Scene& scene,Vec origin){
        Vec marker=r.vec();
        nova={r.number(),r.number(),r.number(),r.number()};
        require(nova.cost<=60 && nova.delay<=3600 && nova.power && nova.power<=7700 &&
                nova.radius && nova.radius<=30);
        enemy.load(r.input,true);
        for(auto& clip:clips)require(clip.load(r.blob()));
        for(auto& clip:attacks)require(clip.load(r.blob()));
        // Prefer the patrol bearing. Sweep alternate lanes if scenery blocks it.
        float angle=std::atan2(marker.y-origin.y,marker.x-origin.x);
        float best=0;
        for(int i=0;i<32 && best<174;i++){
            float a=angle+((i+1)/2)*(i%2?-1:1)*.19634954f;
            Vec step{3*std::cos(a),3*std::sin(a),0},p=origin;
            if(!w.floor(scene,p,24))continue;
            for(int j=1;j<=60;j++){
                if(!w.area && j<=12)p=p+step;
                else if(!w.advance(scene,p,step))break;
                if(j*3>best){post=p;best=j*3;}
            }
        }
        require(best>=84);
        reset();
    }
    void save(std::ostream& out)const{
        out<<"patrol1 "<<stage<<' '<<dropped<<' '<<health<<' '<<mana<<' '<<cooldown;
        if(dropped)out<<' '<<pos.x<<' '<<pos.y<<' '<<pos.z;
        out<<'\n';
    }
    void restore(std::istream& in,Walk& w,const Scene& scene){
        std::string tag;
        in>>std::ws;
        if(in.eof())return; // Exploration records before encounters.
        require(bool(in>>tag>>stage>>dropped>>health>>mana>>cooldown) && tag=="patrol1" &&
                stage>=0 && stage<=2 && health>0 && health<=100 && mana>=0 && mana<=90 &&
                cooldown>=0 && cooldown<=3600 && !(cleared() && dropped));
        reset();
        if(dropped){
            in>>std::ws;
            if(in.peek()=='l'){
                std::string marker;
                require(bool(in>>marker) && marker=="local");
                pos=w.start;
            }else require(bool(in>>pos.x>>pos.y>>pos.z) && pos.finite());
            Vec check=pos;
            require(w.floor(scene,check,24) || w.advance(scene,check,{.001f,0,0}) ||
                    w.advance(scene,check,{-.001f,0,0}));
            hp=0;motion=Death;age=60;
        }
    }
    bool nearby(const Walk& w)const{
        return Walk::distance(w.player,pos)<=64 && std::abs(w.player.z-pos.z)<40;
    }
    bool pickup(const Walk& w){
        if(!dropped || !nearby(w) || (linked && casting && swing && spellId==91 && !spentCorpse))return false;
        dropped=false;
        ++stage;
        health=100;mana=maxMana;cooldown=0;
        reset();
        return true;
    }
    bool start(Walk& w,bool spell,bool fallen=false){
        if(linked && spell){
            if(spellId==68 && !fallen)return false;
            if(spellId==91 && !hasCorpse(w))return false;
            // The lift encounter has only living goblins.
            if(spellId==40 || spellId==21 || spellId==22)return false;
        }
        if(((!hp || converted) && !(spell && supportsCast())) || swing || recovery || (spell && (!cast || mana<int(nova.cost) || cooldown)))return false;
        casting=spell;
        if(spell){mana-=nova.cost;cooldown=nova.delay;regen=0;}
        Vec d=pos-w.player;
        if(Walk::distance(pos,w.player)<110)w.heading=std::atan2(d.x,-d.y);
        swing=1;
        return true;
    }
    void change(Motion next){
        if(motion!=next){motion=next;age=0;}
    }
    static bool clear(Walk& w,const Scene& scene,Vec from,Vec to){
        int n=std::max(1,int(std::ceil(Walk::distance(from,to)/6)));
        for(int i=1;i<n;i++){
            Vec p=from+(to-from)*(float(i)/n);
            if(w.obstacle(p) || w.wall(scene,p) || !w.floor(scene,p,18))return false;
        }
        return std::abs(from.z-to.z)<42;
    }
    void hit(Walk& walkForHit,const Scene& scene,Vec from,bool spell){
        if(spell){
            if(spellId==68){revive=true;return;}
            if(spellId==91){
                if(!hasCorpse(walkForHit))return;
                spentCorpse=true;
            }
            if(spellId==55 || spellId==86)groupHeal=std::max(1,int(nova.power)/2);
            if(spellId==19){healingTicks=300;healAmount=std::max(1,int(nova.power)/5);return;}
            if(cast==Ward)switch(spellId){
                case 12:case 13:case 14:case 26:case 51:case 65:case 77:case 78:case 97:case 98:case 99:
                    imbued=360;weaponPower=std::max(1,int(nova.power)/3);return;
            }
            if(cast==Heal){health=std::min(100,health+int(nova.power));return;}
            if(cast==Ward){ward=360;return;}
            if(cast==Summon){summoned=480;power=int(nova.power);return;}
            if(cast==Charge && Walk::distance(from,pos)<280 && clear(walkForHit,scene,from,pos)){
                for(int i=0;i<16 && Walk::distance(from,pos)>56;++i){
                    walkForHit.step(scene,from,walkForHit.heading,pos-from,.075f);
                }
                walkForHit.player=from;
            }
        }
        if(!hp || converted || !hostile(Hero,wave[stage].team) ||
           Walk::distance(from,pos)>(spell?ps2::skill_geometry::waveRadius(nova.radius):ranged?300:72) ||
           !clear(walkForHit,scene,pos,from))return;
        if(spell && spellId==39){
            converted=300;
            poison=stun=0;
            change(Idle);
            return;
        }
        if(spell && (spellId==31 || spellId==32 ||
                     spellId==52 || spellId==85 || spellId==88)){
            stun=180;
            change(Hurt);
            return;
        }
        int damage=spell?int(nova.power):std::max(1,attack()-wave[stage].gear.armor);
        if(!spell && (meter+=critical)>=100){damage*=2;meter-=100;}
        if(spell && cast==Control)stun=72;
        if(spell && cast==Poison)poison=180;
        if(spell && cast==Drain)health=std::min(100,health+std::min(hp,damage)/2);
        hurt(damage);
    }
    void hurt(int damage){
        if(!hp)return;
        hp=std::max(0,hp-damage);
        if(!hp){dropped=true;change(Death);}
        else{
            if(stage==1 && hp<=maxHp()/2)enraged=true;
            if(motion!=Heavy)change(Hurt);
        }
    }
    // Resolve contacts once at impact, including movement during the wind-up.
    void tick(Walk& w,const Scene& scene,Ally* ally=nullptr,bool encounter=true){
        if(imbued)--imbued;
        if(healingTicks && --healingTicks%60==0)health=std::min(100,health+healAmount);
        if(ward)--ward;
        if(poison && --poison%30==0)hurt(3);
        if(!linked && summoned && --summoned%60==0 && hp && Walk::distance(pos,w.player)<280 &&
           clear(w,scene,pos,w.player))hurt(std::max(1,power/3));
        if(cooldown)--cooldown;
        else if(mana<maxMana && ++regen>=15){++mana;regen=0;}
        if(recovery)--recovery;
        if(grace)--grace;
        if(age<60000)++age;
        if(!hp && !swing)return;
        if(ally && !ally->life)ally=nullptr;
        Vec target=ally?ally->position:w.player;
        Vec d=target-pos;
        d.z=0;
        float distance=Walk::distance(target,pos);
        if(swing){
            ++swing;
            if(swing==(casting?12:8))hit(w,scene,w.player,casting);
            if(swing>=(casting?32:22)){swing=0;recovery=8;}
        }
        if(!encounter || !hp)return;
        if(converted){
            --converted;
            Vec follow=w.player-pos;
            if(Walk::distance(pos,w.player)>85){
                change(Run);
                heading=std::atan2(follow.x,-follow.y);
                w.advance(scene,pos,follow.unit()*(wave[stage].speed/60));
            }else change(Idle);
            return;
        }
        if(stun){--stun;change(Hurt);age=0;return;}
        if(!hp || grace)return;
        if(motion==Hurt && age<12)return;
        if(motion==Strike || motion==Heavy){
            bool heavy=motion==Heavy;
            if(age==(heavy?23:17) && distance<=(heavy?85:65) &&
               hostile(wave[stage].team,Hero) &&
               ps2::skill_geometry::cone(d.x,d.y,std::sin(heading),-std::cos(heading),heavy?180:110)
               && clear(w,scene,pos,target)){
                int amount=(wave[stage].gear.damage+4*(tier-1))*(heavy?2:1);
                if(ally)ally->take(amount);
                else health-=std::max(1,amount-armor());
                if(health<=0){
                    w.player=w.checkpoint;
                    health=100;mana=maxMana;cooldown=0;
                    reset();
                }
            }
            if(age>=(heavy?44:60))change(Idle);
            return;
        }
        if(distance>420 || Walk::distance(post,pos)>380){
            reset();
            return;
        }
        heading=std::atan2(d.x,-d.y);
        if(distance<48 && clear(w,scene,pos,target))change(enraged?Heavy:Strike);
        else{
            change(Run);
            Vec step=d.unit()*(wave[stage].speed*(enraged?1.35f:1.f)/60);
            if(!w.advance(scene,pos,step) && !w.advance(scene,pos,{step.x,0,0}))
                w.advance(scene,pos,{0,step.y,0});
        }
    }
    void update(Walk& w,const Scene& scene,float dt,Ally* ally=nullptr,bool encounter=true){
        fraction+=std::min(.1f,dt)*60;
        while(fraction>=1){fraction-=1;tick(w,scene,ally,encounter);}
    }
    std::string hint(const Walk& w)const{
        if(cleared())return "Patrol cleared | I Inventory";
        if(dropped)return std::string(nearby(w)?"E Collect ":"Approach ")+
            (stage?"Patchwork Armor and Gatorsmash Maul":"Short Mace");
        return std::string(wave[stage].name)+(enraged?" (Enraged)":"")+" | J Attack  K Flame Nova | "+
               std::to_string(health)+" HP  "+std::to_string(mana)+" MP";
    }
    void draw(render::Target& target,const Camera& camera,const Walk& w,const Asset::Lighting& light){
        if(cleared())return;
        auto& rig=enemy.rig;
        if(motion!=Idle)std::swap(rig,clips[motion-1]);
        float c=std::cos(heading),s=std::sin(heading);
        enemy.scene.nodes.front().local={{c,s,0},{-s,c,0},{0,0,1},pos};
        float frame=age*.5f;
        if(motion==Strike || motion==Heavy)frame=age*float(rig.frames)/(motion==Heavy?44:60);
        if(motion<=Run)frame=std::fmod(frame,float(rig.frames));
        enemy.sample(std::min(frame,float(rig.frames-1)),&light);
        enemy.draw(target,camera,true);
        if(motion!=Idle)std::swap(rig,clips[motion-1]);
        auto rect=[&](int x,int y,int width,int height,Pixel color){
            for(int j=std::max(y,0);j<std::min(y+height,int(target.height()));++j)
                for(int i=std::max(x,0);i<std::min(x+width,int(target.width()));++i)
                    target.pixels[j*target.width()+i]=color;
        };
        auto bar=[&](int x,int y,int width,int value,int limit,Pixel ink){
            rect(x-2,y-2,width+4,11,{38,29,23,255});
            rect(x,y,width*value/limit,7,ink);
        };
        bar(22,24,170,health,100,{212,63,47,255});
        bar(22,37,170,mana,maxMana,{62,151,235,255});
        if(cooldown && nova.delay)bar(22,50,170,std::max(0,int(nova.delay)-cooldown),nova.delay,{241,161,58,255});
        auto screen=[&](Vec p,auto paint){
            Vec q=camera.project(p);
            if(q.z>0 && std::abs(q.x)<1 && std::abs(q.y)<1)
                paint(int((1+q.x)*target.width()*.5f),int((1+q.y)*target.height()*.5f));
        };
        screen(pos+Vec{0,0,dropped?20.f:76.f},[&](int x,int y){
            if(dropped){
                for(int i=-9;i<=9;++i){
                    int r=(10-std::abs(i))/2;
                    rect(x-r,y+i,2*r+1,1,{255,211,77,255});
                }
            }else bar(x-38,y,76,hp,maxHp(),enraged?Pixel{255,125,27,255}:Pixel{205,48,42,255});
        });
        if(ward)bar(22,62,170,ward,360,{120,202,247,255});
        if(summoned)bar(22,62,170,summoned,480,{170,230,155,255});
        if(casting && swing>=7)
            for(int i=0;i<96;i++){
                float a=i*.06545f;
                float r=ps2::skill_geometry::waveRadius(nova.radius)*std::min(1.f,(swing-6)/6.f);
                if(cast==Heal || cast==Ward || cast==Summon)r=42;
                Pixel color=cast==Heal?Pixel{80,255,120,255}:cast==Ward || cast==Control?
                    Pixel{80,190,255,255}:cast==Poison?Pixel{180,236,54,255}:cast==Drain || cast==Summon?
                    Pixel{213,96,255,255}:Pixel{255,static_cast<unsigned char>(218-5*swing),38,255};
                screen(w.player+Vec{r*std::cos(a),r*std::sin(a),8.f+float((i+swing)%8)},
                    [&](int x,int y){rect(x-2,y-3,4,6,color);});
            }
    }
};
}
