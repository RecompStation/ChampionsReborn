#pragma once
#include "campaign_story.hpp"

namespace champions::assets {
// One ordered input batch advances two 60 Hz simulation ticks. Only the
// leader drives dialogue, the shared bag and transfers between areas.
struct CampaignParty {
    struct Ally {
        Vec pos{};
        float heading{},stride{};
        int attack{},recovery{};
        bool casting{};
    };
    std::array<Ally,4> allies{};
    int seat{},count{};
    unsigned pending{};
    void arrive(Journey& trip){
        auto& a=trip.active();
        for(int i=1;i<count;++i){
            auto& p=allies[i];
            p={};
            p.pos=a.walk.player;
            for(int j=0;j<10;j++)
                if(!a.walk.advance(a.scene,p.pos,i==1?Vec{-3,0,0}:i==2?Vec{3,0,0}:Vec{0,3,0}))break;
        }
    }
    static std::string hex(const std::string& text){
        std::string encoded;
        for(unsigned char c:text){
            constexpr char digits[]="0123456789abcdef";
            encoded+=digits[c>>4];encoded+=digits[c&15];
        }
        return encoded;
    }
    void input(SDL_Keycode key){
        switch(key){
        case SDLK_j:pending|=16;break;
        case SDLK_k:pending|=32;break;
        case SDLK_f:pending|=64;break;
        case SDLK_RETURN:case SDLK_e:pending|=128;break;
        case SDLK_UP:pending|=256;break;
        case SDLK_DOWN:pending|=512;break;
        case SDLK_q:pending|=1024;break;
        case SDLK_i:pending|=2048;break;
        case SDLK_h:pending|=4096;break;
        case SDLK_ESCAPE:pending|=8192;break;
        }
    }
    bool advance(Journey& trip,StoryView& story){
        auto& a=trip.active();
        auto& w=a.walk;
        auto& patrol=a.patrol;
        std::ostringstream state,stamp;
        trip.save(state);
        stamp<<std::setprecision(9)<<patrol.hp<<' '<<patrol.pos.x<<' '<<patrol.pos.y<<' '
             <<patrol.swing<<' '<<patrol.age<<' '<<story.choice<<' '<<story.options.size()<<' '<<a.defending;
        for(int i=1;i<count;i++){
            auto& p=allies[i];
            stamp<<' '<<p.pos.x<<' '<<p.pos.y<<' '<<p.pos.z<<' '<<p.attack<<' '<<p.recovery;
        }
        std::cout<<"party "<<pending<<' '<<hex(stamp.str())<<' '<<hex(state.str())<<std::endl;
        pending=0;
        unsigned bits[4]{};
        for(int i=0;i<count;i++){
            require(bool(std::cin>>bits[i]) && bits[i]<65536);
            if(bits[i]&32768)return false;
        }
        std::cin.ignore(4096,'\n');
        if(story.open()){
            if(bits[0]&8192)story.key(trip,SDLK_ESCAPE);
            else if(bits[0]&128)story.key(trip,SDLK_e);
            else if(bits[0]&256)story.key(trip,SDLK_UP);
            else if(bits[0]&512)story.key(trip,SDLK_DOWN);
            return true;
        }
        if(bits[0]&8192)return false;
        if(bits[0]&128){
            if(!story.key(trip,SDLK_e))trip.use();
            if(&trip.active()!=&a)arrive(trip);
            return true;
        }
        if(bits[0]&1024)return story.key(trip,SDLK_q);
        if(bits[0]&2048)return story.key(trip,SDLK_i);
        if(bits[0]&4096)story.key(trip,SDLK_h);
        bool combat=a.defending || trip.current==1;
        constexpr float dt=1.f/30;
        for(int i=0;i<count;i++){
            auto b=bits[i];
            float x=int(bool(b&1))-int(bool(b&2)),y=int(bool(b&4))-int(bool(b&8));
            Vec dir{.98006658f*x+.19866933f*y,.19866933f*x-.98006658f*y,0};
            if(!i){
                if(b&64)w.player=w.checkpoint;
                if(combat && (b&48))patrol.start(w,b&32);
                w.move(a.scene,a.groups.back().model,patrol.swing?Vec{}:dir,dt);
                continue;
            }
            auto& p=allies[i];
            if(b&64)p.pos=w.player;
            if(p.recovery)p.recovery--;
            if(combat && patrol.hp && (b&48) && !p.attack && !p.recovery){
                p.casting=b&32;
                if(!p.casting || (!patrol.cooldown && patrol.mana>=int(patrol.nova.cost))){
                    p.attack=1;
                    if(p.casting){patrol.mana-=patrol.nova.cost;patrol.cooldown=patrol.nova.delay;}
                }
            }
            if(p.attack){
                if(combat && p.attack==(p.casting?6:4))patrol.hit(w,a.scene,p.pos,p.casting);
                if(++p.attack>(p.casting?16:11)){p.attack=0;p.recovery=4;}
            }else{
                auto before=p.pos;
                w.step(a.scene,p.pos,p.heading,dir,dt);
                p.stride+=Walk::distance(before,p.pos)*.17f;
            }
        }
        if(combat)patrol.update(w,a.scene,dt);
        if(a.defending && patrol.dropped)story.send(trip,"defeat");
        return true;
    }
    void draw(CampaignPreview& a,render::Target& target,Camera camera){
        if(seat)camera.pose.origin=camera.pose.origin+(allies[seat].pos-a.walk.player);
        a.draw(target,camera);
        auto& g=a.groups.back();
        for(int i=1;i<count;i++){
            auto& p=allies[i];
            float c=std::cos(p.heading),s=std::sin(p.heading);
            g.model.scene.nodes.front().local={{c,s,0},{-s,c,0},{0,0,1},p.pos};
            if(p.attack){
                auto& clip=a.patrol.attacks[p.casting];
                std::swap(g.model.rig,clip);
                g.model.sample(float(g.model.rig.frames-1)*p.attack/(p.casting?16:11),&a.lights[g.light]);
                std::swap(g.model.rig,clip);
            }else g.model.sample(std::fmod(p.stride,float(g.model.rig.frames)),&a.lights[g.light]);
            g.model.draw(target,camera,true);
        }
    }
    void play(Journey& trip,StoryView& story,SDL_Window* window,SDL_Renderer* renderer,SDL_Texture* texture,render::Target& target){
        require(bool(std::ifstream("party.txt")>>seat>>count) && count>=2 && count<=4 && seat>=0 && seat<count);
        arrive(trip);
        for(;;){
            auto start=SDL_GetTicks();
            SDL_Event e;
            while(SDL_PollEvent(&e)){
                if(e.type==SDL_QUIT)pending|=32768;
                if(e.type==SDL_KEYDOWN && !e.key.repeat)input(e.key.keysym.sym);
            }
            if(SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS){
                auto k=SDL_GetKeyboardState(nullptr);
                pending|=k[SDL_SCANCODE_D]|(k[SDL_SCANCODE_A]<<1)|(k[SDL_SCANCODE_W]<<2)|(k[SDL_SCANCODE_S]<<3);
            }
            if(!advance(trip,story))break;
            auto& a=trip.active();
            auto label="CON P"+std::to_string(seat+1)+" / "+std::to_string(count)+" | "+
                (seat?"J Attack  K Flame Nova  F Regroup | Host leads travel":trip.title());
            SDL_SetWindowTitle(window,label.c_str());
            a.sample(SDL_GetTicks()*.03f);
            draw(a,target,a.view(.2f,.94f,1));
            story.draw(target);
            require(SDL_UpdateTexture(texture,nullptr,target.pixels.data(),768*4)==0);
            SDL_RenderClear(renderer);
            SDL_RenderCopy(renderer,texture,nullptr,nullptr);
            SDL_RenderPresent(renderer);
            auto elapsed=SDL_GetTicks()-start;
            if(elapsed<33)SDL_Delay(33-elapsed);
        }
    }
};
}
