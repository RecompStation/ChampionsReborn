#pragma once
// Included by the window host so campaign input uses the same device and binding tables.
#ifdef PS2_CHAMPIONS_WINDOW
#include <iostream>
#include "../tools/campaign_travel.hpp"
#include "../tools/campaign_story.hpp"
#include "campaign_build.hpp"

namespace con_game {
using namespace champions::assets;
struct LocalCampaign {
    Journey trip;
    Build build;
    StoryView story,pauseMenu;
    TrailMap map;
    std::string hero;
    bool showMap=true,paused=false,finished=false;
    unsigned last{};
    float yaw=.2f,pitch=.94f,zoom=1,frame{};

    void load(){
        trip.load();
        std::ifstream saved("resume.txt");
        if(saved)trip.restore(saved);
        std::ifstream identity("name.txt");
        std::getline(identity,hero);
        require(hero.size()<=96);
        exportTrees();
        story.load(trip);
        build.sync(trip,story,hero);
        map.build(trip.active());
        pauseMenu.speaker="Champions of Norrath";
        pauseMenu.options={"Resume","Inventory","Journal","Return to checkpoint","Save and exit"};
        if(build.revision)pauseMenu.options.insert(pauseMenu.options.end()-1,"Character and party");
    }
    void update(CampaignPad pad,float dt){
        unsigned pressed=pad.buttons&~last;
        last=pad.buttons;
        auto& area=trip.active();
        auto& w=area.walk;
        if(paused){
            auto& i=pauseMenu.choice;
            int n=int(pauseMenu.options.size());
            if(pressed&(kStart|kCircle))paused=false;
            else if(pressed&kUp)i=(i+n-1)%n;
            else if(pressed&kDown)i=(i+1)%n;
            else if(pressed&kCross){
                paused=false;
                if(i==1)story.key(trip,SDLK_i);
                if(i==2)story.key(trip,SDLK_q);
                if(i==3)w.player=w.checkpoint;
                if(i==n-1)finished=true;
                else if(i==4)story.send(trip,"hero");
            }
            return;
        }
        if(story.open() || story.playing()){
            if(pressed&(kCircle|kStart))story.key(trip,SDLK_ESCAPE);
            else if(pressed&kCross)story.key(trip,SDLK_e);
            else if(pressed&kUp)story.key(trip,SDLK_UP);
            else if(pressed&kDown)story.key(trip,SDLK_DOWN);
            if(story.playing() && (story.elapsed+=dt)>=story.camera[0].back().time)story.elapsed=-1;
            return;
        }
        if(pressed&kStart){paused=true;pauseMenu.choice=0;return;}
        if(build.revision && (pressed&kL1)){story.send(trip,"hero");return;}
        if(pressed&kSelect)showMap=!showMap;
        if(pressed&kUp){story.key(trip,SDLK_i);return;}
        if(pressed&kDown){story.key(trip,SDLK_q);return;}
        if(pressed&kLeft){story.key(trip,SDLK_c);return;}
        if(pressed&kRight)w.player=w.checkpoint;
        if(pressed&kR1)story.key(trip,SDLK_h);
        if(pressed&kCross){
            if(!story.key(trip,SDLK_e))trip.use();
            if(&trip.active()!=&area){
                map.build(trip.active());
                build.arrive(trip.active());
            }
            return;
        }
        auto axis=[](int n){return std::abs(n)<24?0.f:float(n)/128.f;};
        yaw+=axis(pad.rx)*dt*2.8f;
        pitch=std::clamp(pitch+axis(pad.ry)*dt,.38f,1.44f);
        zoom=std::clamp(zoom+dt*(int(bool(pad.buttons&kR2))-int(bool(pad.buttons&kL2))),.65f,2.4f);
        auto& patrol=area.patrol;
        bool combat=area.defending || trip.current==1;
        bool spell=pad.buttons&kTriangle;
        if((combat || (spell && patrol.supportsCast())) && (pad.buttons&(kSquare|kTriangle)))
            patrol.start(w,spell,build.fallen(area)!=nullptr);
        float x=axis(pad.x),y=axis(pad.y),c=std::cos(yaw),s=std::sin(yaw);
        if(patrol.swing)x=y=0;
        w.move(area.scene,area.groups.back().model,{c*x+s*y,c*y-s*x,0},dt);
        if(combat || build.revision)
            patrol.update(w,area.scene,dt,combat?build.nearest(area):nullptr,combat);
        build.updateParty(area,dt);
        if(area.defending && patrol.dropped)story.send(trip,"defeat");
        frame+=dt*30;
    }
    void renderFrame(champions::render::Target& target){
        auto& a=trip.active();
        a.sample(frame);
        auto camera=story.playing()?story.shot(a):a.view(yaw,pitch,zoom);
        camera.fx*=float(target.height())/target.width();
        a.draw(target,camera);
        for(auto& ally:build.party)ally.draw(a,target,camera,frame);
        for(auto& pet:build.pets)pet.draw(a,target,camera,frame);
        if(showMap && !story.playing())map.draw(target.pixels,a.walk,yaw,target.width());
        if(paused){pauseMenu.draw(target);return;}
        if(story.playing())return;
        auto& p=a.patrol;
        if(!a.defending && trip.current!=1){
            for(int y=22;y<47;y++)for(int x=20;x<194;x++){
                bool health=y<34;
                bool fill=x>=22 && x<22+170*(health?p.health:p.mana)/(health?100:p.maxMana)
                          && (health?y>=24 && y<31:y>=37 && y<44);
                target.pixels[y*target.width()+x]=!fill?Pixel{38,29,23,255}:
                    health?Pixel{212,63,47,255}:Pixel{62,151,235,255};
            }
        }
        std::string prompt=trip.current==0?"Kelethin":trip.current==1?"Lesser Faydark":"Greater Faydark";
        if(build.revision && !a.defending && trip.current!=1 && !story.open() && !a.walk.nearest())
            prompt+="   |   Pause for character and party";
        if(trip.current==1 && p.dropped && p.nearby(a.walk))prompt+="   |   Collect loot";
        else if(auto o=a.walk.nearest()){
            switch(o->role){
                case Walk::Npc:prompt+="   |   Talk";break;
                case Walk::LiftReturn:case Walk::Lift:prompt+="   |   Ride lift";break;
                case Walk::GateReturn:case Walk::Gate:prompt+="   |   Travel";break;
                case Walk::Waypoint:prompt+="   |   Set checkpoint";break;
                default:prompt+="   |   Interact";break;
            }
        }
        if(p.converted)prompt+="   |   Goblin allied";
        if(build.fallen(a))prompt+="   |   Ally down";
        if(p.spellId==91 && p.hasCorpse(a.walk))prompt+="   |   Raise before looting";
        story.draw(target,hero,prompt);
    }
};
}

int run_campaign(bool smoke){
    using champions::assets::require;
    try{
        campaignActive=true;
        ps2::comfort::load();
        const auto aspect=ps2::os::env("RTA_ASPECT");
        ps2::g_options.widescreen=!aspect.empty() && aspect!="4:3";
        if(!open_window(ps2::os::env("RTA_FULL")=="1") || !create_renderer())return 1;
        struct Cleanup { ~Cleanup(){SDL_Quit();} } cleanup;
        auto game=std::make_unique<con_game::LocalCampaign>();
        game->load();
        if(smoke && game->build.revision){
            auto& area=game->trip.active();
            auto& patrol=area.patrol;
            // Exercise the disc-backed companion meshes and lifetime without saving test actors.
            auto selected=game->build.packs;
            game->build.packs={{11,1,1,1,12},{90,1,1,1,12}};
            patrol.summoned=1;
            game->build.updateParty(area,0);
            require(game->build.pets.size()==2);
            champions::render::Target check(768,768);
            game->renderFrame(check);
            auto& pets=game->build.pets;
            pets.front().take(1000);
            game->build.updateParty(area,0);
            require(pets.size()==1 && pets.front().creature==90);
            if(!game->build.party.empty()){
                auto& ally=game->build.party.front();
                ally.take(1000);
                require(game->build.fallen(area)==&ally);
                patrol.revive=true;
                game->build.updateParty(area,0);
                require(ally.life==50);
                patrol.groupHeal=50;
                game->build.updateParty(area,0);
                require(ally.life==100);
            }
            game->build.updateParty(area,1);
            require(game->build.pets.empty());
            game->build.packs=selected;
            if(patrol.cast && patrol.hp && patrol.nova.cost<=unsigned(patrol.mana)){
                auto saved=area.walk.player;
                int mana=patrol.mana,hp=patrol.hp;
                area.walk.player=patrol.pos;
                require(patrol.start(area.walk,true));
                for(int i=0;i<13;i++)patrol.tick(area.walk,area.scene);
                require(patrol.mana==mana-int(patrol.nova.cost));
                if(patrol.cast==champions::assets::Patrol::Poison)require(patrol.hp<hp);
                area.walk.player=saved;
                patrol.mana=mana;
                patrol.cooldown=0;
                patrol.dropped=false;
                patrol.reset();
            }
        }
        int width=std::clamp(int(768*ps2::display_aspect()+.5f),768,3072);
        champions::render::Target target(width,768);
        auto previous=SDL_GetTicks();
        auto beforeTalk=game->trip.active().walk.player;
        unsigned tick=0;
        while(!game->finished){
            SDL_Event e;
            while(SDL_PollEvent(&e)){
                if(e.type==SDL_QUIT)game->finished=true;
                if(e.type==SDL_KEYDOWN && !e.key.repeat && e.key.keysym.scancode==SDL_SCANCODE_F11)
                    toggle_fullscreen();
                if(e.type==SDL_CONTROLLERDEVICEADDED)open_pad(e.cdevice.which);
                if(e.type==SDL_CONTROLLERDEVICEREMOVED)close_pad(e.cdevice.which);
                if(e.type==SDL_MOUSEWHEEL)game->zoom=std::clamp(game->zoom+.12f*e.wheel.y,.65f,2.4f);
            }
            if(game->finished)break;
            ps2::comfort::updateFocus(g_window);
            auto now=SDL_GetTicks();
            poll_port(0);
            CampaignPad input=campaignPad;
            if(smoke){
                input={};
                if(tick<8)input.x=120;
                if(tick==8)input.buttons=kUp;
                if(tick==10)input.buttons=kCircle;
                auto& town=game->trip.active();
                if(tick==12){
                    beforeTalk=town.walk.player;
                    const auto& names=town.speakers;
                    auto guard=std::find(names.begin(),names.end(),"we_guard");
                    require(guard!=names.end());
                    town.walk.player=town.walk.objects[guard-names.begin()].pos;
                    input.buttons=kCross;
                }
                if(tick==14)input.buttons=kCircle;
                if(tick==16){town.walk.player=beforeTalk;input.buttons=game->build.revision?kL1:kStart;}
                if(tick==18 && game->build.revision)input.buttons=kCircle;
                if(tick==20 && game->build.revision)input.buttons=kStart;
                unsigned end=game->build.revision?24:20;
                if(tick==end-2)input.buttons=kUp;
                if(tick==end)input.buttons=kCross;
                require(tick++<28);
            }
            bool focus=smoke || (SDL_GetWindowFlags(g_window)&SDL_WINDOW_INPUT_FOCUS);
            if(focus)game->update(input,smoke?1.f/60:std::min(.1f,(now-previous)*.001f));
            game->build.sync(game->trip,game->story,game->hero);
            previous=now;
            if(smoke && tick==9)require(game->story.open());
            if(smoke && tick==13)require(game->story.open() && !game->story.text.empty());
            if(smoke && tick==17 && game->build.revision)require(game->story.open());
            if(smoke && tick==(game->build.revision?21:17))require(game->paused);
            game->renderFrame(target);
            show_pixels(reinterpret_cast<const std::uint32_t*>(target.pixels.data()),width,768);
            auto elapsed=SDL_GetTicks()-now;
            if(elapsed<16)SDL_Delay(16-elapsed);
        }
        std::ofstream result("result.txt");
        game->trip.save(result);
        return 0;
    }catch(const std::exception& e){
        std::fprintf(stderr,"[campaign] %s\n",e.what());
        return 1;
    }
}
#else
int run_campaign(bool){return 1;}
#endif
