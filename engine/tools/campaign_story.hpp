#pragma once
#include "ps2/rta_type_data.hpp"
#include "../host/focus_audio.hpp"
#include <sstream>

namespace champions::assets {
// The Python owner holds the indexed disc and runs SCR callbacks. Only render
// data crosses the pipe. Speech is replaced after the previous WAV is closed.
struct StoryView {
    std::string speaker,text;
    std::vector<std::string> options;
    unsigned responses{};
    int choice{},potions{};
    SDL_AudioDeviceID audio{};
    Uint8 *speech{};
    Uint32 position{},length{};
    SDL_AudioSpec format{};
    struct Key {float time;Vec value;};
    std::array<std::vector<Key>,3> camera;
    float elapsed=-1;
    bool open()const{return !options.empty();}
    bool playing()const{return elapsed>=0;}
    ~StoryView(){
        if(audio)SDL_CloseAudioDevice(audio);
        SDL_FreeWAV(speech);
    }
    // Consume mono and stereo speech at the clip's native rate even in the background
    // so returning to the window never replays dialogue from an earlier line.
    static void SDLCALL feed(void *user,Uint8 *out,int size){
        auto& view=*static_cast<StoryView*>(user);
        auto bytes=std::min(Uint32(size),view.length-view.position);
        SDL_memset(out,view.format.silence,size);
        if(bytes && !ps2::comfort::backgroundMuted())SDL_memcpy(out,view.speech+view.position,bytes);
        view.position+=bytes;
    }
    void sound(bool play){
        if(audio)SDL_PauseAudioDevice(audio,1);
        SDL_FreeWAV(speech);
        speech=nullptr;
        if(!play)return;
        SDL_AudioSpec spec{};
        if(!SDL_LoadWAV("speech.wav",&spec,&speech,&length))return;
        if(audio && (spec.freq!=format.freq || spec.format!=format.format || spec.channels!=format.channels)){
            SDL_CloseAudioDevice(audio);
            audio=0;
        }
        position=0;
        spec.callback=feed;
        spec.userdata=this;
        if(!audio && (SDL_WasInit(SDL_INIT_AUDIO) || SDL_InitSubSystem(SDL_INIT_AUDIO)==0))
            audio=SDL_OpenAudioDevice(nullptr,0,&spec,&format,0);
        if(audio)SDL_PauseAudioDevice(audio,0);
    }
    void send(Journey& trip,const std::string& command){
        std::cout<<command<<std::endl;
        std::string line;
        require(bool(std::getline(std::cin,line)));
        std::istringstream in(line);
        auto field=[&](){
            std::string raw,result;
            require(bool(in>>raw));
            if(raw=="-")return result;
            require(raw.size()%2==0 && raw.size()<16384);
            for(size_t i=0;i<raw.size();i+=2)result+=char(std::stoi(raw.substr(i,2),nullptr,16));
            return result;
        };
        auto& home=trip.areas[0];
        bool active=field()=="1";
        if(active!=home.defending)home.patrol.reset();
        home.defending=active;
        potions=std::stoi(field());
        int damage=std::stoi(field()),defense=std::stoi(field()),magic=std::stoi(field());
        for(auto& area:trip.areas)area.patrol.equip(damage,defense,magic);
        bool voiced=field()=="1";
        speaker=field();text=field();
        options.clear();choice=0;
        while(in>>std::ws && !in.eof())options.push_back(field());
        ++responses;
        sound(voiced);
    }
    void load(Journey& trip){
        std::ifstream hero("hero.txt");
        if(hero){
            int tier,level;
            require(bool(hero>>tier>>level) && tier>=1 && tier<=3 && level>=1 && level<=255);
            for(auto& a:trip.areas){
                a.patrol.tier=tier;
                a.patrol.levelBonus=std::min(12,(level-1)/3);
            }
        }
        if(std::ifstream party{"party.txt"}){
            int seat,count;
            require(bool(party>>seat>>count) && count>=2 && count<=4 && seat>=0 && seat<count);
            for(auto& a:trip.areas){
                auto& patrol=a.patrol;
                patrol.players=count;
                if(patrol.hp>0)patrol.hp=patrol.maxHp();
            }
            send(trip,"stage "+std::to_string(trip.areas[1].patrol.stage));
            return;
        }
        std::ifstream file("opening.txt");
        float t;int channel;Vec v;
        while(file>>t>>channel>>v.x>>v.y>>v.z){
            require(channel>=0 && channel<3 && v.finite());
            camera[channel].push_back({t,v});
        }
        for(auto& keys:camera)require(!keys.empty());
        send(trip,"stage "+std::to_string(trip.areas[1].patrol.stage));
    }
    Camera shot(const CampaignPreview& area){
        auto sample=[&](int track){
            auto& keys=camera[track];
            auto left=keys.front();
            for(auto right:keys){
                if(right.time>elapsed && right.time-left.time<.15f)return left.value;
                if(right.time>elapsed && right.time>left.time)
                    return left.value+(right.value-left.value)*((elapsed-left.time)/(right.time-left.time));
                left=right;
            }
            return keys.back().value;
        };
        // CUT yaw starts on +X and positive pitch looks up.
        auto view=area.view(1.57079633f-sample(1).x*.0000958738f,-sample(2).x*.0000958738f);
        view.pose.origin=sample(0);
        view.fx=view.fy=1.55f;
        return view;
    }
    bool key(Journey& trip,SDL_Keycode key){
        auto& a=trip.active();
        if(playing()){
            if(key==SDLK_ESCAPE || key==SDLK_c || key==SDLK_e)elapsed=-1;
            return true;
        }
        if(open()){
            int n=int(options.size());
            if(key==SDLK_UP || key==SDLK_w)choice=(choice+n-1)%n;
            if(key==SDLK_DOWN || key==SDLK_s)choice=(choice+1)%n;
            if(key==SDLK_RETURN || key==SDLK_e)send(trip,std::to_string(choice));
            if(key==SDLK_ESCAPE)send(trip,"cancel");
            return true;
        }
        if(!a.closeUp)return false;
        if(key==SDLK_i){send(trip,"inventory");return true;}
        if(key==SDLK_c && !trip.current){elapsed=0;return true;}
        if(key==SDLK_q){send(trip,"journal");return true;}
        if(key==SDLK_h && potions && a.patrol.health<100){
            send(trip,"drink");
            a.patrol.health=std::min(100,a.patrol.health+45);
            return true;
        }
        if(key==SDLK_e && !trip.current){
            auto obj=a.walk.nearest();
            if(obj && obj->role==Walk::Npc){
                send(trip,a.speakers[obj-a.walk.objects.data()]);
                return true;
            }
            if(obj && obj->role==Walk::Lift)send(trip,"lift");
        }
        if(key==SDLK_e && trip.current==1 && a.patrol.dropped && a.patrol.nearby(a.walk)){
            trip.use();
            send(trip,"pickup "+std::to_string(a.patrol.stage));
            return true;
        }
        return false;
    }
    void draw(render::Target& t,const std::string& hero={},const std::string& prompt={}){
        if(!open() && hero.empty() && prompt.empty())return;
        const int stride=int(t.width()),offset=(stride-768)/2;
        using namespace ps2::type;
        // Downsample the existing HD atlas to the viewer's 768-pixel canvas.
        static const auto atlas=[]{
            std::vector<unsigned char> pixels(640*height);
            auto src=coverage;
            for(auto& face:faces)for(auto& g:face){
                int left=0,value=0;
                for(int y=g.y;y<g.y+g.h;y++)for(int x=g.x;x<g.x+g.w;x++){
                    if(!left){
                        value=*src++;
                        left=(value==0 || value==128 || value==255)?1+*src++:1;
                    }
                    pixels[y*640+x]=std::max(0,value-128)*2;
                    --left;
                }
            }
            return pixels;
        }();
        auto glyph=[](unsigned char c)->const Letter&{
            for(auto& g:faces[1])if(g.code==c)return g;
            static constexpr Letter space{32,0,0,0,0,0,0,224};
            return c==' '?space:faces[1]['?'-33];
        };
        auto width=[&](const std::string& s){
            int n=0;
            for(auto c:s)n+=(glyph(c).advance+24)/48;
            return n;
        };
        auto print=[&](int x,int y,const std::string& s,Pixel ink){
            for(auto c:s){
                auto& g=glyph(c);
                for(int j=0;j+2<g.h;j+=3)for(int i=0;i+2<g.w;i+=3){
                    int u=x+(g.left+i)/3,v=y+(g.top+j)/3;
                    if(u<0 || v<0 || u>=stride || v>=int(t.height()))continue;
                    int a=0;
                    for(int k=0;k<3;k++)for(int l=0;l<3;l++)
                        a+=atlas[(g.y+j+k)*640+g.x+i+l];
                    auto& p=t.pixels[v*stride+u];
                    for(int k=0;k<3;k++)p[k]=(ink[k]*a+p[k]*(2295-a))/2295;
                }
                x+=(g.advance+24)/48;
            }
        };
        Pixel gold{233,203,122,255},white{243,235,214,255};
        if(!hero.empty()){
            print(23,79,hero,gold);
        }
        if(!open()){
            if(!prompt.empty()){
                int left=std::max(12,(stride-width(prompt))/2);
                for(int y=709;y<747;y++)for(int x=left-10;x<stride-left+10;x++)
                    t.pixels[stride*y+x]=Pixel{24,31,35,255};
                print(left,734,prompt,white);
            }
            return;
        }
        std::istringstream input(text);
        std::vector<std::string> lines(1);
        for(std::string word;input>>word;){
            if(width(lines.back())+width(" "+word)>668)lines.emplace_back();
            if(!lines.back().empty())lines.back()+=" ";
            lines.back()+=word;
        }
        int top=std::max(8,675-25*int(lines.size()+options.size()));
        for(int y=top;y<=742;y++)for(int x=27;x<=741;x++)
            t.pixels[stride*y+offset+x]=(x==27 || x==741 || y==top || y==742)?gold:Pixel{24,31,35,255};
        print(offset+48,top+30,speaker,gold);
        int y=top+60;
        for(auto& line:lines){print(offset+48,y,line,white);y+=25;}
        for(int i=0;i<int(options.size());i++){
            print(offset+48,y+7,(choice==i?"> ":"  ")+options[i],choice==i?Pixel{171,236,122,255}:white);
            y+=25;
        }
    }
};
}
