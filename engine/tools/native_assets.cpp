// Standalone C++20 renderer. Input is an imported model or world.
#include "campaign_travel.hpp"
#include <iostream>
#ifdef ASSET_VIEWER
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "campaign_party.hpp"

static int view(champions::assets::CampaignPreview& initial,const char* name,
                champions::assets::Journey* trip=nullptr){
    SDL_SetMainReady();
    if(SDL_Init(SDL_INIT_VIDEO)!=0)throw std::runtime_error(SDL_GetError());
    struct Shutdown { ~Shutdown(){SDL_Quit();} } shutdown;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"linear");
    SDL_Window* window=SDL_CreateWindow(name,SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
        720,720,SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    if(!window)throw std::runtime_error(SDL_GetError());
    auto* renderer=SDL_CreateRenderer(window,-1,0);
    if(!renderer)throw std::runtime_error(SDL_GetError());
    constexpr int size=768;
    SDL_RenderSetLogicalSize(renderer,size,size);
    auto* texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,size,size);
    if(!texture)throw std::runtime_error(SDL_GetError());
    SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_NONE);
    champions::render::Target target(size,size);
    bool moving=initial.frames()>1,dirty=true,quit=false,showMap=true;
    const float startPitch=trip?.94f:initial.closeUp?.65f:initial.textures.size()>10?1.f:.25f;
    float yaw=.2f,pitch=startPitch,zoom=1.f,frame=0;
    champions::Vec pan{};
    auto rest=initial.bounds;
    auto reference=initial.view(yaw,pitch);
    auto extent=initial.bounds.hi-initial.bounds.lo;
    float radius=std::max(.1f,std::sqrt(extent.dot(extent)));
    if(initial.closeUp)radius=335.f;
    champions::assets::TrailMap map;
    champions::assets::StoryView story;
    if(trip)story.load(*trip);
    if(trip && std::ifstream("party.txt")){
        champions::assets::CampaignParty party;
        party.play(*trip,story,window,renderer,texture,target);
        quit=true;
    }
    std::string title;
    if(trip)map.build(initial);
    auto previous=SDL_GetTicks();
    while(!quit){
        auto& asset=trip?trip->active():initial;
        SDL_Event e;
        while(SDL_PollEvent(&e)){
            if(e.type==SDL_QUIT)quit=true;
            if(e.type==SDL_WINDOWEVENT)dirty=true;
            if(e.type==SDL_KEYDOWN){
                if(trip && moving && (e.key.repeat?(story.open() || story.playing()):
                   story.key(*trip,e.key.keysym.sym))){dirty=true;continue;}
                if(trip && !e.key.repeat){
                    if(e.key.keysym.sym==SDLK_m)showMap=!showMap;
                    if(moving && asset.closeUp && (asset.walk.area==1 || asset.defending) &&
                       (e.key.keysym.sym==SDLK_j || e.key.keysym.sym==SDLK_k))
                        asset.patrol.start(asset.walk,e.key.keysym.sym==SDLK_k);
                    if(e.key.keysym.sym==SDLK_f){
                        asset.walk.player=asset.walk.checkpoint;
                        pan={};asset.closeUp=true;radius=335;zoom=1;
                    }
                    if(e.key.keysym.sym==SDLK_e && moving && asset.closeUp){
                        trip->use();
                        if(&trip->active()!=&asset){
                            auto& dest=trip->active();
                            map.build(dest);
                            rest=dest.bounds;extent=rest.hi-rest.lo;
                            pan={};zoom=1;pitch=startPitch;yaw=.2f;dirty=true;
                            break;
                        }
                    }
                }
                switch(e.key.keysym.sym){
                case SDLK_ESCAPE:quit=true;break;
                case SDLK_r:yaw=.2f;pitch=startPitch;zoom=1;pan={};frame=0;break;
                case SDLK_SPACE:if(asset.frames()>1)moving=!moving;break;
                case SDLK_TAB:
                    if(!asset.groups.empty()){
                        asset.closeUp=!asset.closeUp;pan={};zoom=1;
                        radius=asset.closeUp?335.f:std::sqrt(extent.dot(extent));
                    }
                    break;
                case SDLK_LEFT:yaw-=.12f;break;
                case SDLK_RIGHT:yaw+=.12f;break;
                case SDLK_UP:pitch+=.1f;break;
                case SDLK_DOWN:pitch-=.1f;break;
                default:break;
                }
                dirty=true;
            }
            if(e.type==SDL_MOUSEWHEEL){
                zoom=std::clamp(zoom*std::pow(1.18f,float(e.wheel.y)),.25f,256.f);
                if(asset.closeUp)zoom=std::min(zoom,10.f);
                else if(!asset.groups.empty())zoom=std::min(zoom,40.f);
                dirty=true;
            }
            if(e.type==SDL_MOUSEMOTION && e.motion.state){
                if(e.motion.state&SDL_BUTTON_LMASK){
                    yaw+=e.motion.xrel*.008f;
                    pitch+=e.motion.yrel*.008f;
                }else{
                    auto& pose=reference.pose;
                    pan=pan-(pose.x*float(e.motion.xrel)+pose.y*float(e.motion.yrel))*(radius*1.17f/(size*zoom));
                }
                dirty=true;
            }
        }
        if(trip && &trip->active()!=&asset)continue;
        auto now=SDL_GetTicks();
        if(trip){
            auto keys=SDL_GetKeyboardState(nullptr);
            float x=keys[SDL_SCANCODE_D]-keys[SDL_SCANCODE_A];
            float y=keys[SDL_SCANCODE_W]-keys[SDL_SCANCODE_S];
            if(!asset.closeUp || !moving || !(SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS))x=y=0;
            if(x || y)pan={};
            float c=std::cos(yaw),s=std::sin(yaw);
            float dt=moving && asset.closeUp && (SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS)
                     ?(now-previous)*.001f:0;
            if(story.open() || story.playing()){
                if(story.playing()){
                    story.elapsed+=dt;
                    if(story.elapsed>=story.camera[0].back().time)story.elapsed=-1;
                }
                dt=0;
            }
            if(asset.patrol.swing || !dt)x=y=0;
            asset.walk.move(asset.scene,asset.groups.back().model,{c*x+s*y,c*y-s*x,0},dt);
            if(asset.walk.area==1 || asset.defending)asset.patrol.update(asset.walk,asset.scene,dt);
            if(asset.defending && asset.patrol.dropped)story.send(*trip,"defeat");
            auto next=moving?trip->title():"Paused   |   Space to resume";
            if(story.open())next="Up / Down   E Select   Esc Close";
            else if(story.playing())next="Kelethin   |   C Skip";
            else if(moving && story.potions)next+="   H Heal ("+std::to_string(story.potions)+")";
            if(title!=next){title=next;SDL_SetWindowTitle(window,title.c_str());}
        }
        if(moving){
            frame+=(now-previous)*.03f;
            if(asset.groups.empty())frame=std::fmod(frame,float(asset.frames()));
            dirty=true;
        }
        previous=now;
        if(dirty){
            if(asset.frames()){asset.sample(frame);asset.bounds=rest;}
            pitch=std::clamp(pitch,-1.57f,1.57f);
            if(trip && asset.closeUp)pitch=std::max(pitch,.35f);
            reference=asset.view(yaw,pitch,zoom);
            reference.pose.origin=reference.pose.origin+pan;
            if(story.playing())reference=story.shot(asset);
            asset.draw(target,reference);
            if(trip && showMap && !story.playing())map.draw(target.pixels,asset.walk,yaw);
            story.draw(target);
            if(SDL_UpdateTexture(texture,nullptr,target.pixels.data(),size*4)!=0)
                throw std::runtime_error(SDL_GetError());
            SDL_RenderClear(renderer);
            SDL_RenderCopy(renderer,texture,nullptr,nullptr);
            SDL_RenderPresent(renderer);
            dirty=false;
        }
        SDL_Delay(moving?8:16);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    return 0;
}
#endif
int main(int argc,char** argv){
    try {
#ifdef ASSET_VIEWER
        if(argc==2 && std::string(argv[1])=="--explore"){
            champions::assets::Journey trip;
            trip.load();
            std::ifstream state("resume.txt");
            if(state)trip.restore(state);
            int rc=view(trip.active(),"Campaign exploration",&trip);
            std::ofstream output("result.txt");
            trip.save(output);
            return rc;
        }
#endif
        if(argc!=2 && argc!=7 && argc!=3)return 2;
        std::ifstream in(argv[1],std::ios::binary);
        champions::assets::CampaignPreview asset;
        asset.load(in);
        std::cerr<<asset.scene.indices.size()/3<<" triangles, "<<asset.textures.size()
                 <<" textures, "<<asset.frames()<<" animation frames\n";
        if(argc==2)return 0;
#ifdef ASSET_VIEWER
        if(argc==3)return view(asset,argv[2]);
#else
        if(argc==3)return 2;
#endif
        champions::render::Target target(768,768);
        asset.sample(std::stof(argv[2]));
        auto camera=asset.view(std::stof(argv[3]),std::stof(argv[4]),std::stof(argv[5]));
        asset.draw(target,camera);
        std::ofstream out(argv[6],std::ios::binary);
        out<<"P6\n768 768\n255\n";
        for(auto& p:target.pixels)out.write(reinterpret_cast<const char*>(p.data()),3);
        return out.flush()?0:1;
    }catch(const std::exception& error){
        std::cerr<<error.what()<<"\n";return 1;
    }
}
