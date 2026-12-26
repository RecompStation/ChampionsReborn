#pragma once
#include "ps2/rta_skills.hpp"

namespace con_game {
using namespace champions::assets;
using champions::Vec;
using champions::Camera;

// A fresh mesh is produced only on equipment or party changes. Read it after
// the story response so the owner has closed its output stream.
struct Companion:Patrol::Ally {
    Asset model;
    champions::animation::Rig jog,attack;
    std::string identity;
    float heading{},stride{},recovery{};
    bool moving{};
    int damage{};
    void load(unsigned index,bool summon=false){
        std::ifstream in((summon?"summon":"ally")+std::to_string(index)+".bin",std::ios::binary);
        model.load(in,true);
        CampaignPreview::cutouts(model);
        Reader reader{in};
        require(jog.load(reader.blob()) && attack.load(reader.blob()));
    }
    void update(CampaignPreview& area,Vec leader,float dt){
        auto& walk=area.walk;
        auto& p=area.patrol;
        if(!life)return;
        bool fight=!p.converted && (area.defending || walk.area==1) && p.hp && !p.grace &&
                   Walk::distance(p.pos,walk.player)<245;
        Vec target=fight?p.pos:leader;
        if(Walk::distance(position,walk.player)>340)position=walk.player;
        float range=Walk::distance(position,target);
        recovery=std::max(0.f,recovery-dt);
        Vec before=position;
        if(range>58)walk.step(area.scene,position,heading,target-position,dt);
        else if(fight && recovery==0 && Patrol::clear(walk,area.scene,position,target)){
            heading=std::atan2(target.x-position.x,position.y-target.y);
            p.hurt(std::max(1,damage/3));
            recovery=1.2f;
        }
        float d=Walk::distance(before,position);
        moving=d>.001f;
        stride+=d*.17f;
    }
    void draw(CampaignPreview& area,champions::render::Target& target,const Camera& camera,float frame){
        if(!life)return;
        auto* clip=recovery>.84f?&attack:moving?&jog:nullptr;
        if(clip)std::swap(model.rig,*clip);
        float c=std::cos(heading),s=std::sin(heading);
        model.scene.nodes.front().local={{c,s,0},{-s,c,0},{0,0,1},position};
        model.sample(std::fmod(clip==&attack?(1.2f-recovery)*60:moving?stride:frame,
                               float(model.rig.frames)),&area.lights[1]);
        if(clip)std::swap(model.rig,*clip);
        model.draw(target,camera,true);
    }
};

// Use the installed content registry for edited classes and trees. Only
// identifiers and display metadata go to the menu owner. Evaluate rank curves
// here, including curves relative to the active character level.
inline void exportTrees(){
    const auto& registry=ps2::skills::registry();
    std::ofstream out("trees.txt");
    out<<"party-v3\npet 11\npet 90\n";
    for(unsigned j=0;j<ps2::skills::classEnd;j++){
        const auto& b=registry.branches[j];
        if(auto p=registry.profile(j))out<<"traits "<<j<<' '<<p->extraSkills<<' '<<p->damage<<' '<<p->critical<<'\n'
            <<"class "<<j<<' '<<p->base<<' '<<p->name<<'\n';
        for(unsigned i=0;i<b.size;i++){
            const auto& node=b.nodes[i];
            out<<"node "<<j<<' '<<node.source<<' '<<node.parent;
            for(unsigned k=0;k<node.prerequisites.size();k++){
                out<<' '<<node.prerequisites[k]<<' '<<(k<node.groups.size()?int(node.groups[k]):0);
            }
            out<<'\n';
        }
    }
    for(unsigned i=0;i<registry.count;i++){
        const auto& s=registry.entries[i];
        for(auto& pet:s.pets)out<<"pet "<<pet.creature<<' '<<s.slot<<' '<<s.id<<'\n';
        out<<"motion "<<s.slot<<' '<<s.animation<<'\n';
        out<<"skill "<<s.slot<<' '<<s.level<<' '<<s.ranks<<' '<<s.passive()<<' '<<s.title<<'\n';
    }
    require(bool(out.flush()));
}

struct Build {
    unsigned revision{},responses{};
    std::vector<Companion> party;
    struct Pet:Companion {
        unsigned creature{};
        float remaining{};
    };
    struct Pack {unsigned creature,count,limit,seconds,damage,health=100,guard=0,skill=0;};
    std::vector<Pack> packs;
    std::vector<Pet> pets;
    Companion* fallen(CampaignPreview& area){
        for(auto& ally:party)if(!ally.life && Walk::distance(ally.position,area.walk.player)<170)return &ally;
        return nullptr;
    }
    Patrol::Ally* nearest(CampaignPreview& area){
        auto& p=area.patrol;
        Patrol::Ally* result=nullptr;
        float range=Walk::distance(p.pos,area.walk.player);
        auto consider=[&](Companion& ally){
            float d=Walk::distance(p.pos,ally.position);
            if(ally.life && d<range && Patrol::clear(area.walk,area.scene,p.pos,ally.position)){
                range=d;result=&ally;
            }
        };
        for(auto& ally:party)consider(ally);
        for(auto& pet:pets)consider(pet);
        return result;
    }
    void updateParty(CampaignPreview& area,float dt){
        auto& patrol=area.patrol;
        if(patrol.revive){
            if(auto ally=fallen(area))ally->life=ally->capacity/2;
            patrol.revive=false;
        }
        if(patrol.groupHeal){
            for(auto& ally:party)if(ally.life && Walk::distance(ally.position,area.walk.player)<170)
                ally.life=std::min(ally.capacity,ally.life+patrol.groupHeal);
            patrol.groupHeal=0;
        }
        std::erase_if(pets,[](const Pet& pet){return !pet.life;});
        if(patrol.summoned){
            patrol.summoned=0;
            for(auto pack:packs){
                unsigned existing=0;
                for(auto& pet:pets)if(pet.creature==pack.creature)++existing;
                for(unsigned i=0;i<pack.count && existing<pack.limit && pets.size()<6;++i,++existing){
                    auto& pet=pets.emplace_back();
                    pet.creature=pack.creature;
                    pet.load(pack.skill*1000+pack.creature,true);
                    pet.position=area.walk.player;
                    pet.life=pet.capacity=std::max(1u,pack.health/2);
                    pet.guard=std::min(90u,pack.guard);
                    pet.damage=std::max(1u,pack.damage);
                    pet.remaining=pack.seconds?float(pack.seconds):-1.f;
                }
            }
        }
        for(auto& pet:pets)if(pet.remaining>=0)pet.remaining=std::max(0.f,pet.remaining-dt);
        std::erase_if(pets,[](const Pet& pet){return pet.remaining==0;});
        auto leader=area.walk.player;
        for(auto& ally:party)if(ally.life){ally.update(area,leader,dt);leader=ally.position;}
        for(auto& pet:pets){pet.update(area,leader,dt);leader=pet.position;}
    }
    void arrive(CampaignPreview& area,bool travel=true){
        for(auto& pet:pets)pet.position=area.walk.player;
        for(auto& ally:party){
            ally.position=area.walk.player;
            if(travel && !ally.life)ally.life=ally.capacity/2;
        }
    }
    void sync(Journey& trip,StoryView& story,std::string& hero){
        if(story.responses==responses)return;
        responses=story.responses;
        std::ifstream input("build.txt");
        if(!input && !revision)return;
        unsigned next,count,slot,rank,level;
        int damage,armor,mana,ranged,critical,kind;
        Patrol::Skill active;
        require(bool(input>>next>>damage>>armor>>mana>>ranged>>critical>>kind>>
                     active.power>>active.cost>>active.delay>>active.radius>>slot>>rank>>level>>count));
        const auto& registry=ps2::skills::registry();
        packs.clear();
        if(kind==Patrol::Summon && slot<ps2::skills::firstCustom){
            unsigned n=slot==91?std::min(6u,2+rank/4):1;
            packs.push_back({slot==90?90u:11u,n,n,30,active.power/n});
        }
        if(slot>=ps2::skills::firstCustom){
            auto s=registry.find(slot);
            require(s && !s->passive() && rank && rank<=s->ranks && level>=s->level);
            active.cost=std::min(90u,s->value(0,rank,s->mana,level));
            active.delay=std::min(3600u,s->value(1,rank,s->cooldown,level));
            active.power=s->value(2,rank,s->power+s->growth*(rank-1),level);
            active.radius=std::clamp(s->value(3,rank,s->radius,level),1u,30u);
            for(unsigned group=0;group<s->pets.size();++group){
                auto pet=s->companion(group,rank,level);
                packs.push_back({pet.creature,pet.count,pet.limit,pet.seconds,
                    std::max(3u,pet.level+5)*pet.damage/100,pet.health,pet.guard,slot});
            }
            kind=s->type==1?Patrol::Heal:s->type==2?Patrol::Ward:s->type==4?Patrol::Poison:
                 !s->pets.empty()?Patrol::Summon:Patrol::Attack;
        }
        unsigned learned;
        require(bool(input>>learned) && learned<=47);
        int passiveDamage=0,passiveArmor=0,passiveMana=0;
        for(unsigned i=0;i<learned;i++){
            unsigned id,n;
            require(bool(input>>id>>n));
            auto s=registry.learned(id);
            if(!s || !n || n>s->ranks)continue;
            if(s->attribute()){
                if(s->type==6)passiveMana+=s->bonusAt(n)/3;
                else if(s->type==8)passiveArmor+=s->bonusAt(n)/4;
                else passiveDamage+=s->bonusAt(n)/4;
            }
            for(auto& effect:s->effects)if(effect.event==ps2::skills::Effect::Learned){
                using E=ps2::skills::Effect;
                if(effect.kind==E::Damage)passiveDamage+=damage*effect.value(n)/100;
                if(effect.kind==E::Guard)passiveArmor+=effect.value(n)/4;
                if(effect.kind==E::Critical)critical=std::min(100,critical+int(effect.value(n)));
            }
        }
        require(next && count<=3 && damage>=0 && damage<=90 && armor>=0 && armor<=18 &&
                mana>=0 && mana<=30 && kind>=0 && kind<=Patrol::Charge &&
                active.cost<=999 && active.delay<=36000 && active.radius<=30 && active.power<=1000000);
        bool changed=next!=revision;
        std::vector<Companion> previous;
        if(changed){previous.swap(party);party.resize(count);}
        require(party.size()==count);
        for(unsigned i=0;i<count;i++){
            auto& ally=party[i];
            std::string identity;
            int defense;
            require(bool(input>>identity>>ally.damage>>defense) && identity.size()==32 &&
                    ally.damage>=0 && ally.damage<=90 && defense>=0 && defense<=18);
            if(changed){
                ally.identity=identity;
                ally.guard=defense*3;
                for(auto& old:previous)if(old.identity==identity)ally.life=old.life;
                ally.load(i);
            }else require(identity==ally.identity);
        }
        require(bool(std::getline(input>>std::ws,hero)) && hero.size()<=160);
        for(auto& area:trip.areas){
            auto& p=area.patrol;
            if(changed){
                auto& actor=area.groups.back().model;
                area.walk.animate(false,actor);
                std::ifstream mesh("avatar.bin",std::ios::binary);
                actor.load(mesh,true);
                CampaignPreview::cutouts(actor);
                Reader reader{mesh};
                require(area.walk.alternate.load(reader.blob()));
                for(auto& attack:p.attacks)require(attack.load(reader.blob()));
            }
            p.linked=true;
            p.ranged=ranged!=0;
            p.critical=critical;
            p.levelBonus=damage+std::min(90,passiveDamage);
            p.armorBonus+=armor+std::min(12,passiveArmor);
            p.maxMana=std::min(90,p.maxMana+mana+passiveMana);
            p.mana=std::min(p.mana,p.maxMana);
            p.cooldown=std::min(p.cooldown,int(active.delay));
            p.nova=active;
            p.cast=kind;
            p.spellId=slot;
            int old=p.maxHp();
            p.players=1+count;
            if(p.hp && old)p.hp=std::max(1,p.hp*p.maxHp()/old);
        }
        if(changed)arrive(trip.active(),false);
        revision=next;
    }
};
}
