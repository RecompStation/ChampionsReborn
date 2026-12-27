#include "../tools/campaign_travel.hpp"
#include <cassert>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

using namespace champions;
using namespace champions::assets;

// Find and then walk a path in small steps. Do not teleport the actor to
// the trigger, which would miss disconnected spans or an unreachable lift.
static Walk::Object& reach(CampaignPreview& a, Walk::Role target,std::string speaker={}){
    auto& w=a.walk;
    struct Cell{Vec point,step;int parent;};
    std::vector<Cell> cells{{w.player,{},-1}};
    std::set<std::pair<int,int>> visited;
    Vec start=w.player;
    for(int i=0;i<int(cells.size()) && i<65000;++i){
        auto p=cells[i].point;
        w.player=p;
        auto* obj=w.nearest();
        w.player=start;
        if(obj && obj->role==target && (speaker.empty() || a.speakers[obj-w.objects.data()]==speaker)){
            std::vector<Vec> steps;
            for(int j=i;j>0;j=cells[j].parent)steps.push_back(cells[j].step);
            for(auto it=steps.rbegin();it!=steps.rend();++it)
                for(int k=0;k<4;k++)w.move(a.scene,a.groups.back().model,*it,2.5f/180);
            assert(w.nearest()==obj);
            std::cout<<"Reached "<<target<<" in "<<steps.size()<<" cells"<<std::endl;
            return *obj;
        }
        for(Vec d:{Vec{1,0,0},Vec{-1,0,0},Vec{0,1,0},Vec{0,-1,0}}){
            Vec q=p;
            std::pair key{int(std::round(p.x+10*d.x)),int(std::round(p.y+10*d.y))};
            if(visited.count(key))continue;
            int j=0;
            while(j<4 && w.advance(a.scene,q,d*2.5f))++j;
            if(j==4){visited.insert(key);cells.push_back({q,d,i});}
        }
    }
    std::cerr<<"No path to "<<target<<" after "<<cells.size()<<" cells\n";
    std::abort();
}

static void fight(Journey& trip,bool capture=false){
    auto& a=trip.active();
    auto& p=a.patrol;
    auto& w=a.walk;
    auto step=[&](int n){while(n--)p.update(w,a.scene,1.f/60);};
    render::Target target(768,768);
    auto render=[&](){a.draw(target,a.view(.2f,.94f,1));};
    assert(!Patrol::hostile(Patrol::Hero,Patrol::Friendly));
    assert(!Patrol::hostile(Patrol::Goblin,Patrol::Goblin));
    std::stringstream legacy;
    legacy<<trip.current<<'\n';
    for(auto& area:trip.areas)area.walk.save(legacy);
    trip.restore(legacy);
    assert(!p.dropped && p.stage==0);
    p.mana=0;
    assert(!p.start(w,true));
    step(15);
    assert(p.mana==1);
    p.health=1;
    for(int i=0;i<240 && p.health==1;i++)step(1);
    assert(p.health==100 && p.mana==60 && Walk::distance(w.player,w.checkpoint)<1);
    assert(p.start(w,false));
    step(9);
    assert(p.hp==32);
    render();
    for(int i=0;i<200 && p.motion!=Patrol::Strike;i++)step(1);
    assert(p.motion==Patrol::Strike && p.nearby(w));
    step(16);
    assert(p.health==100);
    step(1);
    assert(p.health==93);
    render();
    step(1);
    assert(p.health==93);
    // Resolve linked effects at the same reachable contact, without affecting the trip.
    for(int kind=Patrol::NoCast;kind<=Patrol::Charge;++kind){
        auto probe=p;
        probe.linked=true;
        probe.cast=kind;
        probe.health=60;
        probe.nova={7,90,12,30};
        auto previous=w.player;
        if(kind==Patrol::NoCast){
            assert(!probe.start(w,true) && probe.mana==60);
            continue;
        }
        probe.hit(w,a.scene,w.player,true);
        w.player=previous;
        if(kind==Patrol::Heal)assert(probe.health==72 && probe.hp==32);
        else if(kind==Patrol::Ward)assert(probe.armor()==probe.armorBonus+5 && probe.hp==32);
        else if(kind==Patrol::Summon)assert(probe.summoned && probe.power==12 && probe.hp==32);
        else{
            assert(probe.hp==20);
            assert((probe.stun>0)==(kind==Patrol::Control));
            assert((probe.poison>0)==(kind==Patrol::Poison));
            assert(probe.health==(kind==Patrol::Drain?66:60));
        }
    }
    {
        auto probe=p;
        probe.linked=true;
        probe.nova={5,60,15,30};
        probe.cast=Patrol::Ward;
        probe.spellId=13;
        int base=probe.attack();
        probe.hit(w,a.scene,w.player,true);
        assert(probe.attack()==base+5 && !probe.ward);
        probe.spellId=31;
        probe.cast=Patrol::Control;
        probe.hit(w,a.scene,w.player,true);
        assert(probe.stun && probe.hp==p.hp);
        probe.health=60;
        probe.spellId=19;
        probe.cast=Patrol::Heal;
        probe.hit(w,a.scene,w.player,true);
        assert(probe.health==60);
        for(int i=0;i<60;++i)probe.tick(w,a.scene);
        assert(probe.health==63);
    }
    {
        auto probe=p;
        probe.linked=true;
        probe.nova={5,60,15,30};
        probe.spellId=68;
        probe.cast=Patrol::Heal;
        assert(!probe.start(w,true) && probe.mana==60);
        probe.spellId=40;
        probe.cast=Patrol::Control;
        assert(!probe.start(w,true) && probe.mana==60);
        probe.spellId=39;
        probe.hit(w,a.scene,w.player,true);
        assert(probe.converted && !probe.start(w,false));
        for(int i=0;i<300;i++)probe.tick(w,a.scene);
        assert(!probe.converted && probe.health==p.health);
        probe.spellId=91;
        probe.cast=Patrol::Summon;
        assert(!probe.start(w,true));
        probe.hurt(999);
        probe.pos=w.player;
        assert(probe.start(w,true) && !probe.pickup(w));
        for(int i=0;i<12;i++)probe.tick(w,a.scene);
        assert(probe.summoned && !probe.hasCorpse(w) && probe.pickup(w));
        Patrol::Ally ally;
        ally.guard=50;
        ally.take(10);
        assert(ally.life==95);
        ally.take(500);
        assert(ally.life==0);
    }
    assert(p.start(w,true) && p.mana==48);
    step(10);
    assert(p.hp==32 && !p.start(w,true));
    render();
    step(1);
    assert(p.dropped && !p.hp);
    render();
    std::stringstream saved;
    trip.save(saved);
    if(capture){
        std::ofstream pending("pending.txt");
        pending<<saved.str();
    }
    Journey copy;
    copy.load();
    copy.restore(saved);
    assert(copy.active().patrol.dropped);
    copy.use();
    assert(copy.active().patrol.stage==1);
    trip.use();
    p.equip(10,0,0);
    assert(p.stage==1 && !p.pickup(w) && p.attack()>Patrol::leather.damage);
    step(110);
    assert(p.start(w,true));
    step(40);
    assert(p.hp==59 && !p.start(w,true));
    assert(p.start(w,false));
    step(8);
    assert(p.enraged && p.hp==41);
    step(16);
    assert(p.motion==Patrol::Heavy);
    render();
    step(26);
    assert(p.health<90 && p.start(w,true));
    step(34);
    assert(p.hp==6);
    step(6);
    assert(p.start(w,false));
    step(8);
    assert(p.dropped);
    trip.use();
    p.equip(10,4,0);
    assert(p.cleared() && !p.pickup(w) && p.armor()>Patrol::leather.armor);
    std::cout<<"Flame Nova, patrol and loot passed\n";
}

int main(int argc,char** argv){
    Journey trip;
    trip.load();
    for(int area=0;area<3;area++){
        std::istringstream arrival(std::to_string(area)+" arrival\n");
        trip.restore(arrival);
        assert(trip.current==unsigned(area));
    }
    trip.current=0;
    auto& patrol=trip.areas[1].patrol;
    for(int players=1;players<=4;players++){
        patrol.players=players;
        for(int stage=0;stage<2;stage++){
            patrol.stage=stage;
            patrol.reset();
            assert(patrol.hp==Patrol::wave[stage].hp*(players+1)/2);
            assert(patrol.hp/players<=Patrol::wave[stage].hp);
        }
    }
    patrol.players=1;
    patrol.stage=0;
    patrol.reset();
    if(argc==2 && std::string(argv[1])=="--resume"){
        std::ifstream input("resume.txt");
        trip.restore(input);
        std::ofstream output("result.txt");
        trip.save(output);
        return 0;
    }
    auto& home=trip.areas[0];
    auto& w=home.walk;
    reach(home,Walk::Npc,"we_guard");
    auto& recruit=home.patrol;
    for(int i=0;i<300 && !recruit.nearby(w);i++)recruit.tick(w,home.scene);
    assert(recruit.nearby(w) && recruit.start(w,true));
    for(int i=0;i<32;i++)recruit.tick(w,home.scene);
    assert(recruit.dropped);
    reach(home,Walk::Npc,"we_shopk");
    w.player=w.start;
    Vec voidPoint{50000,50000,120};
    assert(!w.advance(home.scene,voidPoint,{0,2,0}));
    auto& basket=reach(home,Walk::Basket);
    assert(w.obstacle(basket.pos));
    trip.use();
    assert(basket.used && !w.obstacle(basket.pos));
    reach(home,Walk::Lift);
    trip.use();
    assert(trip.current==1);
    fight(trip,argc==2 && std::string(argv[1])=="--checkpoint");
    reach(trip.active(),Walk::Lift);
    trip.use();
    assert(trip.current==0 && basket.used);
    reach(home,Walk::Gate);
    trip.use();
    assert(trip.current==2);
    auto& door=reach(trip.active(),Walk::Door);
    assert(trip.active().walk.obstacle(door.pos));
    trip.use();
    assert(door.used && !trip.active().walk.obstacle(door.pos));
    reach(trip.active(),Walk::Gate);
    trip.use();
    assert(trip.current==0 && basket.used);
    auto& point=reach(home,Walk::Waypoint);
    trip.use();
    assert(point.used && w.distance(w.checkpoint,w.player)<1);
    std::stringstream snapshot;
    trip.save(snapshot);
    if(argc==2 && std::string(argv[1])=="--checkpoint"){
        std::ofstream output("result.txt");
        output<<snapshot.str();
    }
    Journey resumed;
    resumed.load();
    resumed.restore(snapshot);
    assert(resumed.areas[1].patrol.cleared());
    std::stringstream restored;
    resumed.save(restored);
    assert(restored.str()==snapshot.str());
    auto& active=resumed.active();
    render::Target target(768,768);
    active.draw(target,active.view(.2,.92,1));
    TrailMap map;
    map.build(active);
    map.draw(target.pixels,active.walk,.2);
    std::cout<<"Revisit and restore passed\n";
}
