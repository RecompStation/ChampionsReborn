// Standalone C++20 renderer. Input is an imported model or world.
#include "champions/assets.hpp"
#include <iostream>
#ifdef ASSET_VIEWER
#define SDL_MAIN_HANDLED
#include <SDL.h>

static int view(champions::assets::Asset& asset,const char* name){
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
    bool moving=asset.rig.frames>1,dirty=true,quit=false;
    const float startPitch=asset.textures.size()>10?1.f:.25f;
    float yaw=.2f,pitch=startPitch,zoom=1.f,frame=0;
    champions::Vec pan{};
    const auto rest=asset.bounds;
    auto reference=asset.view(yaw,pitch);
    auto extent=asset.bounds.hi-asset.bounds.lo;
    float radius=std::max(.1f,std::sqrt(extent.dot(extent)));
    auto previous=SDL_GetTicks();
    while(!quit){
        SDL_Event e;
        while(SDL_PollEvent(&e)){
            if(e.type==SDL_QUIT)quit=true;
            if(e.type==SDL_WINDOWEVENT)dirty=true;
            if(e.type==SDL_KEYDOWN){
                switch(e.key.keysym.sym){
                case SDLK_ESCAPE:quit=true;break;
                case SDLK_r:yaw=.2f;pitch=startPitch;zoom=1;pan={};frame=0;break;
                case SDLK_SPACE:if(asset.rig.frames>1)moving=!moving;break;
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
        auto now=SDL_GetTicks();
        if(moving){
            frame=std::fmod(frame+(now-previous)*.03f,float(asset.rig.frames));
            dirty=true;
        }
        previous=now;
        if(dirty){
            if(asset.rig.frames){asset.sample(frame);asset.bounds=rest;}
            pitch=std::clamp(pitch,-1.57f,1.57f);
            reference=asset.view(yaw,pitch,zoom);
            reference.pose.origin=reference.pose.origin+pan;
            asset.draw(target,reference);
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
        if(argc!=2 && argc!=7 && argc!=3)return 2;
        std::ifstream in(argv[1],std::ios::binary);
        champions::assets::Asset asset;
        asset.load(in);
        std::cerr<<asset.scene.indices.size()/3<<" triangles, "<<asset.textures.size()
                 <<" textures, "<<asset.rig.frames<<" animation frames\n";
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
