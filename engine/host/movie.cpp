// Standalone disc playback and verification share the renderer's SDL host.
// Playback owns SDL only while running outside the simulation.
#include "champions/video.hpp"
#include "champions/platform.hpp"
#include "ps2/disc.hpp"
#include <SDL.h>
#include <cstdio>
#include <vector>
#include <cstring>

namespace {
using namespace champions::video;
using Byte=std::uint8_t;
std::vector<Byte> readTrack(const char* name,unsigned limit){
    using namespace ps2::disc;
    auto file=find(name);
    if(!file || file->directory || !file->size || file->size>limit)return {};
    unsigned blocks=(file->size+kSector-1)/kSector;
    std::vector<Byte> bytes(blocks*kSector);
    if(!read(file->sector,blocks,bytes.data()))return {};
    bytes.resize(file->size);
    return bytes;
}
using champions::platform::StereoStream;
void feed(void* client,Uint8* dst,int bytes){
    auto& music=*static_cast<StereoStream*>(client);
    std::memset(dst,0,bytes);
    music.read({reinterpret_cast<std::int16_t*>(dst),std::size_t(bytes)/2});
}
struct Player {
    SDL_Window* window{};
    SDL_Renderer* renderer{};
    SDL_Texture* texture{};
    SDL_AudioDeviceID device{};
    SDL_GameController* pad{};
    ~Player(){
        if(device)SDL_CloseAudioDevice(device);
        if(pad)SDL_GameControllerClose(pad);
        if(texture)SDL_DestroyTexture(texture);
        if(renderer)SDL_DestroyRenderer(renderer);
        if(window)SDL_DestroyWindow(window);
        SDL_Quit();
    }
    bool start(Format f,StereoStream& audio){
        SDL_SetMainReady();
        if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER))return false;
        for(int i=0;!pad && i<SDL_NumJoysticks();i++)
            if(SDL_IsGameController(i))pad=SDL_GameControllerOpen(i);
        window=SDL_CreateWindow("Champions",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
                                int(f.width),int(f.height),SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
        if(!window)return false;
        renderer=SDL_CreateRenderer(window,-1,0);
        if(!renderer || SDL_RenderSetLogicalSize(renderer,f.width,f.height))return false;
        texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_IYUV,SDL_TEXTUREACCESS_STREAMING,f.width,f.height);
        if(!texture)return false;
        if(audio.frames && !SDL_InitSubSystem(SDL_INIT_AUDIO)){
            SDL_AudioSpec spec{};
            spec.freq=48000;spec.channels=2;spec.format=AUDIO_S16SYS;spec.samples=1024;
            spec.callback=feed;
            spec.userdata=&audio;
            device=SDL_OpenAudioDevice(nullptr,0,&spec,nullptr,0);
        }
        return true;
    }
    bool wait(std::uint64_t target){
        for(;;){
            SDL_Event event;
            while(SDL_PollEvent(&event)){
                if(event.type==SDL_QUIT || event.type==SDL_CONTROLLERBUTTONDOWN ||
                   (event.type==SDL_KEYDOWN && !event.key.repeat))return false;
            }
            auto now=SDL_GetPerformanceCounter();
            if(now>=target)return true;
            SDL_Delay(1);
        }
    }
    int play(Decoder& decoder,StereoStream& audio){
        auto f=decoder.format();
        if(!start(f,audio))return 1;
        Picture pic;
        auto state=decoder.next(pic);
        auto startTime=SDL_GetPerformanceCounter();
        auto freq=SDL_GetPerformanceFrequency();
        if(device)SDL_PauseAudioDevice(device,0);
        auto end=startTime;
        while(state==Result::frame){
            if(!wait(end))return 0;
            if(SDL_UpdateYUVTexture(texture,nullptr,pic.y.data(),f.width,pic.u.data(),f.width/2,
                                    pic.v.data(),f.width/2))return 1;
            SDL_RenderClear(renderer);
            if(SDL_RenderCopy(renderer,texture,nullptr,nullptr))return 1;
            SDL_RenderPresent(renderer);
            end=startTime+(pic.index+1)*freq*f.divisor/f.rate;
            state=decoder.next(pic);
        }
        if(state!=Result::end)return 1;
        if(device)end=std::max(end,startTime+freq*audio.frames/48000);
        wait(end);
        return 0;
    }
};
}
int discMovie(const char* iso,bool verify){
    if(!ps2::disc::open(iso))return 1;
    auto data=readTrack("BG/DATA/PORKO.SMG",64u<<20);
    auto bytes=readTrack("BG/DATA/PORKO.VAG",8u<<20);
    StereoStream audio;
    audio.open(bytes,1024);
    auto stream=champions::video::mpeg2(data);
    if(!stream || !audio.frames){
        std::fprintf(stderr,"Movie unavailable (%zu bytes, %zu samples)\n",data.size(),audio.frames*2);
        return 1;
    }
    if(!verify)return Player{}.play(*stream,audio);
    Picture pic;
    auto fmt=stream->format();
    unsigned count=0,changes=0,previous=0;
    for(;;){
        auto state=stream->next(pic);
        if(state==Result::end)break;
        if(state!=Result::frame || pic.index!=count || ++count>36000 ||
           pic.y.size()!=fmt.width*fmt.height || pic.u.size()!=pic.y.size()/4 ||
           pic.v.size()!=pic.u.size())return 1;
        unsigned hash=0;
        for(auto value:pic.y)hash=hash*31+value;
        changes+=hash!=previous;previous=hash;
    }
    std::fprintf(stderr,"[video] %ux%u %u/%u frames=%u changes=%u stereo=%zu\n",
                 fmt.width,fmt.height,fmt.rate,fmt.divisor,count,changes,audio.frames);
    std::int16_t block[2048];
    std::size_t decoded=0;
    bool sound=false;
    while(auto n=audio.read(block)){
        decoded+=n;
        sound|=std::any_of(block,block+2*n,[](int s){return s!=0;});
    }
    return count && changes>1 && sound && decoded==audio.frames?0:1;
}
