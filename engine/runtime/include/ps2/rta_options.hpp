#pragma once
#include "rta_glyphs.hpp"
#include "ps2/rta_campaign.hpp"
#include "ps2/disc.hpp"
#include "ps2/rta_keys.hpp"
#include "ps2/rta_comfort.hpp"
#include "ps2/rta_achievements.hpp"
#include "ps2/rta_pointer.hpp"
#include "ps2/rta_scene.hpp"
#include "ps2/rta_five.hpp"
#include "ps2/rta_party.hpp"
#include "ps2/rta_skill_adapter.hpp"
#include "ps2/rta_room.hpp"
#include "ps2/rta_aspect.hpp"
#include "ps2/video.hpp"
#include "ps2/fps.hpp"
#include "ps2/rta_visual.hpp"
#include "ps2/generated.hpp"
#include <bit>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

namespace ps2 {
struct RtaOptions {
    static constexpr unsigned title=rta_layout::title;
    unsigned table=0, pad=0, cursor=0, page=0, count=0;
    // Reborn Display has nine entries including Apply and Reset.
    // The original menu also needs a separate terminating cursor record.
    static constexpr unsigned maxRows=9;
    unsigned backup[4*(maxRows+1)]{};
    int ids[maxRows]{};
    std::string labels[maxRows];
    unsigned long long last=0;
    unsigned owner=0;
    struct Mode { int w,h; };
    std::vector<Mode> modes;
    int mode=0, aspect=0, scale=1, full=0;
    static constexpr int rates[]={0,90,120,144,165,240,-1};
    unsigned rateIndex{},savedRate{};
    bool showFps=fps::enabled().load();
    int savedMode=0, savedAspect=0, savedScale=1, savedFull=0;
    bool applied=false, resetDone=false;
    // Synthetic menu actions share the same input dispatcher across pages.
    enum Action : int {
        modelsRow=-43, attackRow=-42, branchRow=-41, qualityRow=-40, apiRow, saturationRow, contrastRow, lightRow, shadowRow,
        geometryRow, interfaceRow, sizeRow, featureRow, groupRow,
        highlightRow=-22, timestampRow, copyRow, limitRow,
        weightRow=-18, cameraPageRow, speedRow, blockRow, vibrationRow, muteRow,
        beamRow=-12, groundRow, fpsRow, rateRow, downloadRow, chatKeyRow, chatButtonRow,
        profileRow, assignRow, resetRow
    };
    // Keep the native-only interface group last for development builds.
    static constexpr unsigned visualGroups[]={8,9,10,13,12,14};
    unsigned visualFeature[maxRows]{};
    const char *ratios[5]={"4:3","16:9","16:10","21:9","32:9"};
    static const char *env(const char *key) {
        const char *v=std::getenv(key); return v?v:"";
    }
    bool xbox=false;
    unsigned keyRevision[2]{};
    template<size_t N>
    void updateFont(unsigned slot,unsigned height,const glyphs::Edit (&edits)[N],
                    unsigned marker,const unsigned char *colors,const unsigned sizes[][2]){
        unsigned font=ld32(rta_layout::fonts+slot*4);
        if(font<0x100000 || font>0x1ff0000 || (font&3) || ld16(font)!=147 ||
           ld32(font+16)!=font+2892 || ld16(font+2892)!=256 || ld16(font+2894)!=height)return;
        prompts::render(edits,N,marker,colors,sizes,glyphs::letters,xbox,prompts::keyboard.load(),keyRevision[slot],
            [font](unsigned i){return ld8(font+i);},
            [font](unsigned i,unsigned char value){st8(font+i,value);});
    }
    void diagram(unsigned texture){
        if(texture>=0x100000 && texture<=0x1fb0000 && !(texture&3) &&
           ld16(texture)==(glyphs::medHeight==172?512:640) &&
           ld16(texture+2)==(glyphs::medHeight==172?512:448))
            applyIcons(texture,glyphs::diagram);
    }
    template<size_t N>
    void applyIcons(unsigned font,const glyphs::Edit (&edits)[N]){
        // Inspect RAM directly so a font reload or quick load can undo a previous edit.
        const auto &marker=edits[N-1];
        if(ld8(font+marker.offset)==(xbox?marker.xbox:marker.ps))return;
        for(auto &e:edits)if(ld8(font+e.offset)!=(xbox?e.ps:e.xbox))return;
        for(auto &e:edits)st8(font+e.offset,xbox?e.xbox:e.ps);
    }
    void syncGlyphs(){
        xbox=prompts::xboxIcons.load();
        updateFont(0,glyphs::medHeight,glyphs::med,glyphs::medMarker,glyphs::medColors,glyphs::medSizes);
        updateFont(1,glyphs::smallHeight,glyphs::small,glyphs::smallMarker,glyphs::smallColors,glyphs::smallSizes);
    }
    std::string draft;
    bool confirmCampaign=std::string_view(env("RTA_CONFIRM_CAMPAIGN"))=="1";
    void saveOnline(){
        std::fprintf(stderr,"[rta-confirm-campaign] %d\n",int(confirmCampaign));
        std::fprintf(stderr,"[rta-online] %d %s\n",room::chatButton.load(),room::profileName.c_str());
    }
    void editProfile(unsigned buttons,unsigned yes,unsigned back){
        bool accept=buttons&yes, cancel=buttons&back;
        while(unsigned key=room::profileKeys.take()){
            if(key==13)accept=true;
            else if(key==27)cancel=true;
            else if(key==8){if(!draft.empty())draft.pop_back();}
            else if(room::profileChar(key) && draft.size()<10)draft+=char(key);
        }
        if(accept || cancel){
            if(accept && !cancel && draft.find_first_not_of(' ')!=std::string::npos){
                room::profileName=draft.substr(0,draft.find_last_not_of(' ')+1);
                room::profileName.erase(0,room::profileName.find_first_not_of(' '));
                saveOnline();
            }
            room::editingProfile=false;
        }
    }
    RtaOptions(){
        for(unsigned i=1;i<std::size(rates);++i)
            if(std::to_string(rates[i])==env("RTA_RENDER_HZ"))rateIndex=i;
        std::string name=env("RTA_PROFILE_NAME");
        if(!name.empty() && name.size()<=10 && name.front()!=' ' && name.back()!=' ' &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-")==std::string::npos)
            room::profileName=name;
        unsigned chat=*env("RTA_CHAT_PAD")?std::atoi(env("RTA_CHAT_PAD")):4;
        room::chatButton=chat<=8?chat:4;
        int w=std::atoi(env("RTA_WIDTH")), h=std::atoi(env("RTA_HEIGHT"));
        for(const char *p=env("RTA_MODES"); *p;){
            Mode m{}; int n=0;
            if(std::sscanf(p,"%dx%d%n",&m.w,&m.h,&n)!=2 || n<=0)break;
            if(m.w==w && m.h==h)mode=int(modes.size());
            modes.push_back(m);
            p+=n;
            if(*p!=',')break;
            ++p;
        }
        if(modes.empty())modes={{640,480},{960,720},{1280,720},{1920,1080},{3840,2160}};
        for(int i=0;i<5;i++)if(std::string_view(env("RTA_ASPECT"))==ratios[i])aspect=i;
        int s=std::atoi(env("PS2_SCALE")); if(s>=1 && s<=4)scale=s;
        full=window_mode::parse(env("RTA_FULL"));
        remember();
    }
    void remember(){
        savedRate=rateIndex;savedMode=mode;savedAspect=aspect;savedScale=scale;savedFull=full;
    }
    void apply(){
        remember();applied=true;
        fps::enabled().store(showFps);
        std::fprintf(stderr,"[rta-fps] %d\n",int(showFps));
        if(visual::nativeStartup)
            std::fprintf(stderr,"[rta-hz] %d\n",rates[rateIndex]);
        // The renderer reallocates its buffers at the next presentation boundary.
        ps2::set_video_scale(static_cast<unsigned>(scale));
        auto [w,h]=modes[mode];
        float values[]={4.f/3.f,16.f/9.f,1.6f,21.f/9.f,32.f/9.f};
        float native=float(w)/h;
        rta_ratio=aspect==3 && native>=2.3f && native<=2.41f ? native : values[aspect];
        std::fprintf(stderr,"[rta-display] %d %d %d %d\n",mode,aspect,scale,full);
        rta_resize=window_mode::pack(w,h,full);
    }
    void row(int id,std::string label={}){
        if(count>=maxRows){
            std::fprintf(stderr,"[options] menu %x page %u exceeded %u rows\n",table,page,maxRows);
            return;
        }
        ids[count]=id; labels[count++]=label;
    }
    void resetCategory(){
        // Shared initial values. Only touch settings in
        // the active panel, using the restored menu's own value pointers.
        constexpr unsigned half=0x3f000000;
        constexpr unsigned defaults[]={half,half,half,0,1,0,1,1,0,1,1,1,1};
        for(unsigned i=0;i<count;++i){
            int id=ids[i];
            if(id<0 || id==3)continue;
            unsigned dest=ld32(owner+16*id+8);
            if(dest)st32(dest,defaults[id]);
        }
        if(page==2){
            mode=0;
            for(unsigned i=0;i<modes.size();++i)
                if(modes[i].w==960 && modes[i].h==720)mode=int(i);
            scale=1;aspect=full=0;rateIndex=0;showFps=false;applied=false;
        }
        if(page==1)comfort::mute=false;
        if(page==3)comfort::vibration=100;
        if(page==4){
            if(unsigned dest=ld32(owner+16*4+8))st32(dest,defaults[4]);
            comfort::sensitivity=100;comfort::toggleBlock=false;comfort::holdAttack=false;
        }
        if(page==1 || page==3 || page==4)comfort::save();
        if(page==7){
            room::setGroundDetails(false);room::setLootBeams(false);
            comfort::models3D=false;comfort::highlightGear=true;comfort::weightWarning=true;comfort::save();
            visual::setShadowQuality(2);visual::setGeometry(0);visual::setTone(0);
            visual::set(visual::defaults);visual::setApi(visual::automatic);
        }
        if(page==5){
            comfort::timestamps=false;comfort::save();
            confirmCampaign=false;room::chatButton=4;room::resetChat=true;room::profileName="Player";saveOnline();
        }
        if(page==3){
            // The game's four player layouts are separate from Windows bindings.
            unsigned layout=ld8(rta_layout::layout);
            if(layout<=1){
                const unsigned buttons[]={layout?64u:32u,layout?32u:16u,layout?16u:64u,128,8,2,1,1024,4};
                for(unsigned player=0;player<4;++player)
                    for(unsigned i=0;i<9;++i)
                        st32(rta_layout::bindings+52+36*player+4*i,buttons[i]);
            }
        }
        resetDone=true;
    }
    static constexpr unsigned gameType=rta_layout::gameType;
    // Both disc layouts put the four player counts after the two lobby
    // records and their terminator. The solo mode table omits versus.
    static constexpr unsigned players=rta_layout::difficulty+3*16;
    static constexpr unsigned campaignLevels=rta_layout::difficulty+0x80;
    static constexpr unsigned partyModes=rta_layout::nextMenu, soloModes=partyModes+4*16;
    // A native selection record contains one model index and four stats.
    // Only lend the class byte to the allocator while it reads its floors.
    struct Sandbox {
        struct Choice { unsigned model=0, job=0; bool choosing=false; } slots[4];
        unsigned borrowed=0, original=0;
        static constexpr unsigned classByte(unsigned model){return rta_layout::templates+620*model+17;}
        static constexpr unsigned record(unsigned slot){return rta_layout::creation+44*slot;}
        void restore(){
            if(borrowed)st8(borrowed,original);
            borrowed=0;
        }
        void reset(){
            restore();
            for(auto& slot:slots)slot={};
        }
        static bool available(unsigned job,unsigned race){
            auto profile=skills::registry().profile(job);
            return profile ? profile->enabled && race<12 && (profile->races&(1u<<race)) : job<7;
        }
        struct Grid {
            std::array<unsigned,skills::classEnd> jobs{};
            unsigned count=0,index=0;
            explicit Grid(const Choice& pick){
                unsigned race=ld8(classByte(pick.model)-1);
                for(unsigned id=0;id<skills::classEnd;++id){
                    if(!available(id,race))continue;
                    if(id==pick.job)index=count;
                    jobs[count++]=id;
                }
            }
            unsigned first()const{return index-index%pointer::ClassGrid::capacity;}
        };
        static unsigned cycle(unsigned job,unsigned race,int delta){
            for(unsigned i=0;i<skills::classEnd;i++){
                job=(job+skills::classEnd+delta)%skills::classEnd;
                if(available(job,race))return job;
            }
            return 0;
        }
        static unsigned identity(unsigned hero){
            return skills::registry().identity(ld32(hero+80),ld32(hero+skills::classOffset));
        }
        static const char* titleOf(unsigned id){
            if(auto p=skills::registry().profile(id))return p->name.c_str();
            return id<7?jobs[id]:"Missing class";
        }
        void look(){
            unsigned slot=ld8(rta_layout::naming);
            if(slot>=4)return;
            unsigned model=ld8(record(slot));
            if(model>=1 && model<=12)slots[slot]={model,cycle(ld8(classByte(model))+skills::classEnd-1,ld8(classByte(model)-1),1),true};
        }
        bool input(){
            unsigned slot=ld8(rta_layout::naming);
            if(slot>=4)return false;
            auto& pick=slots[slot];
            unsigned rec=record(slot);
            if(!pick.model || pick.model!=ld8(rec) || pick.job>=skills::classEnd)return false;
            constexpr unsigned pads=rta_layout::yes+28;
            unsigned buttons=ld32(pads+88*slot+12);
            if(!pick.choosing && !(buttons&ld32(rta_layout::back))){
                borrowed=classByte(pick.model);original=ld8(borrowed);
                st8(borrowed,skills::registry().base(pick.job));
                return false;
            }
            if(pick.choosing && (buttons&ld32(rta_layout::back))){
                scene::raceStage.job=~0u;
                return false;
            }
            Grid grid(pick);
            if(!grid.count)return false;
            int hover=pointer::takeHover(frames_run(),rec,grid.first(),pointer::Screen::classes);
            unsigned index=pointer::ClassGrid::move(grid.index,grid.count,buttons);
            if(hover>=0 && unsigned(hover)<grid.count && unsigned(hover)-grid.first()<pointer::ClassGrid::capacity)
                index=unsigned(hover);
            pick.job=grid.jobs[index];
            scene::raceStage.job=pick.job;
            auto profile=skills::registry().profile(pick.job);
            pick.choosing=!(buttons&ld32(rta_layout::yes));
            for(unsigned i=0;i<4;++i)st8(rec+5+i,profile?profile->stats[i]:ld32(rta_layout::baseStats+16*pick.job+4*i));
            constexpr unsigned remaining=rta_layout::naming-0x51;
            st32(remaining,profile?profile->points:20); // Reset the native point pool on class change or Back.
            return true;
        }
        static void writeText(unsigned dest,const char* text){
            while(*text){st16(dest,static_cast<unsigned char>(*text++));dest+=2;}
            st16(dest,0);
        }
        static constexpr const char* jobs[]={"Warrior","Cleric","Shadow Knight","Ranger","Wizard","Berserker","Shaman"};
        static constexpr const char* races[]={"Barbarian","Barbarian","Wood Elf","Wood Elf",
            "High Elf","High Elf","Erudite","Erudite","Dark Elf","Dark Elf","Vah Shir","Iksar"};
        // The sheet normally derives both words from class alone. Handle
        // mixed records even after loading, preserving localized stock names.
        static bool mixed(unsigned race,unsigned job){
            constexpr unsigned defaults[]={0,0,3,3,1,1,4,4,2,2,5,6};
            return race<12 && job<7 && job!=defaults[race];
        }
        static void summary(unsigned dest,unsigned slot){
            if(slot>=5)return;
            unsigned row=rta_layout::summaryRows+slot*16;
            unsigned race=ld32(row), job=ld32(row+8);
            if(!mixed(race,job))return;
            for(unsigned i=0;i<16 && ld16(dest+2*i);++i){
                if(ld16(dest+2*i)!='(')continue;
                std::string name=std::string(races[race])+" "+titleOf(job);
                writeText(dest+2*(i+1),name.c_str());
                return;
            }
        }
        static void sheet(unsigned dest,unsigned player){
            unsigned race=ld32(player+0x54), job;
            // The browser keeps only the first 168 bytes. Read any extended
            // class from the full selected record, never beyond the preview.
            unsigned table=ld32(PartyImport::tablePtr),index=ld8(PartyImport::cursor);
            if(table && index<ld8(PartyImport::count) && player==table+index*PartyImport::stride+76){
                const std::string* hero=nullptr;
                if(rta_party.picker && rta_party.importIndex<rta_party.choices.size())
                    hero=&rta_party.choices[rta_party.importIndex].record;
                else if(partyImport.start+index<partyImport.roster.size())
                    hero=&partyImport.roster[partyImport.start+index];
                unsigned tag=0;
                if(hero && hero->size()>=skills::classOffset+4)std::memcpy(&tag,hero->data()+skills::classOffset,4);
                job=skills::registry().identity(ld32(player+80),tag);
            }else job=identity(player);
            if(race>=12 || (!mixed(race,job) && !skills::registry().profile(job)))return;
            // Keep the localized level prefix in the native 64-character line.
            unsigned prefix=0;
            for(unsigned i=0;i<64;++i){
                unsigned ch=ld16(dest+2*i);
                if(!ch)break;
                if(ch>='0' && ch<='9')prefix=i+1;
            }
            std::string name=std::string(" ")+races[race]+" "+titleOf(job);
            if(prefix && prefix+name.size()<64)writeText(dest+2*prefix,name.c_str());
        }
        struct Heritage { const char *lore, *effect; };
        static constexpr Heritage heritage[]={
            {"The Barbarians call the frozen north of Norrath home. In Halas, on the edge of Everfrost, winter is a way of life, and close-knit families endure it together.",
             "Hardiness: +5% maximum health."},
            {"The Wood Elves make their home in Kelethin, a village built high in the trees of Greater Faydark. They count the treants among their oldest allies and defend the forest against those who would drive them from it.",
             "Keen Senses: +5% ranged weapon damage."},
            {"After the loss of their ancestral forest, the High Elves made a new home in Felwithe. There, they honour Tunare and preserve the magical traditions they carried with them to Faydwer.",
             "Divine Affinity: +10% healing received."},
            {"The Erudites trace their name to Erud, who founded a city on Odus devoted to the pursuit of knowledge. Their scholars gather books and relics from across Norrath, chasing secrets that have long been forgotten elsewhere.",
             "Arcane Affinity: +5% maximum mana."},
            {"Deep beneath Nektulos Forest lies Neriak, home of the Dark Elves. Known as the Teir'Dal, they trace their origins to Innoruuk, the god of hatred.",
             "Dark Resilience: +10% poison and disease resistance."},
            {"The Vah Shir descend from feline survivors carried to the moon Luclin when a magical disaster tore a piece of Odus from Norrath. They made a home in Shar Vahl, where they pass their history down through stories and songs.",
             "Feral Instinct: +3% critical hit chance."},
            {"The Iksar are a scaled people native to Kunark. From that land rose Sebilis, an empire forged by Venril Sathir when he brought the rival Iksar tribes under his rule.",
             "Regeneration: +25% natural health regeneration."}
        };
        enum Race { Barbarian, Wood, High, Erudite, Dark, Vah, Iksar, None };
        static Race ancestry(unsigned model){
            return model<10?Race(model/2):model==10?Vah:model==11?Iksar:None;
        }
        struct Traits { const char* strengths; const char* weaknesses; };
        static constexpr Traits traits[]={
            {"Powerful melee attacks and a wide choice of weapons.","Relies on kills to regain mana."},
            {"Heals allies and excels against undead.","Limited to blunt weapons."},
            {"Drains life and spreads disease.","Powerful spells cost a lot of mana."},
            {"Skilled with bows and blades.","Needs room to make the most of archery."},
            {"Devastating ranged spells.","Limited weapons and weak melee attacks."},
            {"Throwing axes and bursts of melee damage.","Blood Lust leaves you vulnerable."},
            {"Powerful spirit magic.","Less effective with physical attacks."},
        };
        void describe(unsigned dest){
            unsigned slot=ld8(rta_layout::naming);
            if(slot>=4 || !slots[slot].choosing || slots[slot].job>=skills::classEnd)return;
            // The grid renders the two native traits in separate colours.
            // Free-form pack descriptions still use the original wrapped text.
            auto p=skills::registry().profile(slots[slot].job);
            writeText(dest,p?p->description.c_str():"");
        }
        Race passive(unsigned p) const {
            unsigned offset=p-rta_layout::playerRecords;
            if(offset>=4*0x4c30 || offset%0x4c30 || ld32(p+0x50)>=7)return None;
            return ancestry(ld32(p+0x54));
        }
        bool passiveLine(unsigned dest,unsigned player) const {
            // One line in the footer of the owning player's stat panel.
            static constexpr const char* lines[]={
                "Hardiness: +5% max HP", "Keen Senses: +5% ranged dmg",
                "Divine Affinity: +10% healing", "Arcane Affinity: +5% max mana",
                "+10% poison/disease resist", "Feral Instinct: +3% crit",
                "Regeneration: +25% HP regen"
            };
            Race race=passive(player);
            if(race==None)return false;
            writeText(dest,lines[race]);
            return true;
        }
        static unsigned scaled(unsigned bits,float multiplier){
            return std::bit_cast<unsigned>(std::bit_cast<float>(bits)*multiplier);
        }
        void finishClass(unsigned slot){
            if(slot>=4)return;
            unsigned hero=rta_layout::playerRecords+slot*0x4c30;
            auto job=identity(hero);
            auto profile=skills::registry().profile(job);
            if(!profile)return;
            constexpr unsigned defs=rta_layout::pal?0x3f8f50:0x3f7650;
            unsigned hand=hero+0x130,equipment=hero+0x43f0;
            auto equip=[&](unsigned slot,unsigned item){st32(equipment+slot*4,item);};
            auto add=[&](unsigned group,unsigned base,unsigned count=1){
                unsigned bag=hand+group*0x1208,n=ld32(bag+0x1200),def=defs+base*64;
                if(n>=64 || ld8(def+29)!=group)return 0u;
                unsigned item=bag+n*72;
                for(unsigned i=0;i<72;i+=4)st32(item+i,0);
                st32(item,def);st16(item+4,count);
                st64(item+8,ld64(def+40)&~(31ull<<11));
                st16(item+32,65535);st16(item+34,n);
                st32(bag+0x1200,n+1);
                return item;
            };
            // A fresh weapon kit replaces both drawn and stowed starting
            // weapons. Two-handed weapons and bows use the third hand slot.
            bool two=false;
            if(profile->weapon){
                unsigned id=profile->weapon==607?0:profile->weapon;
                unsigned kind=ld8(defs+id*64+30);
                two=kind>=1 && kind<=4;
                for(unsigned i:{0u,1u,2u,8u,17u,18u})equip(i,0);
                st32(hand+0x1200,0);
                auto item=add(0,id,kind==6?ld16(defs+id*64+12):1);
                room::startingItem(profile->startingItems[0],id,item);
                equip(two?2:0,item);
                equip(two?18:17,item);
                if(kind==4)equip(8,add(0,10,20));
            }
            constexpr unsigned armorSlots[]={3,4,10,9,11,12};
            for(unsigned i=0;i<6;i++){
                unsigned id=profile->armor[i],slot=armorSlots[i];
                if(i==0 && two)id=608;
                if(!id)continue;
                unsigned prior=ld32(equipment+4*slot);
                if(id==608){equip(slot,0);continue;}
                if(prior && prior>=hand+0x1208 && prior<hand+0x2408){
                    st32(prior,defs+64*id);
                    st64(prior+8,ld64(defs+64*id+40)&~(31ull<<11));
                }else{
                    prior=add(1,id);
                    equip(slot,prior);
                }
                room::startingItem(profile->startingItems[i+1],id,prior);
            }
            unsigned bag=hand+2*0x1208;
            for(unsigned i=0;i<64 && i<ld32(bag+0x1200);i++){
                unsigned entry=bag+i*72,def=ld32(entry);
                if(def==defs+307*64 && profile->potions)st16(entry+4,profile->potions);
                if(def==defs+316*64 && profile->manaPotions)st16(entry+4,profile->manaPotions);
            }
            st32(hero+228,profile->gold);
            st32(hero+232,profile->skillPoints);
            st8(hero+19498,1);
            skills::pruneStartingSpells(hero,job);
            if(profile->starter){
                for(unsigned i=0;i<47;i++){
                    unsigned entry=hero+0x4b08+i*4;
                    if(ld16(entry)==profile->starter)break;
                    if(ld16(entry)==65535){
                        st32(entry,65536+profile->starter);st32(entry+4,~0u);break;
                    }
                }
            }
            if(profile->starter){
                unsigned id=profile->starter;
                auto s=skills::registry().find(id);
                if(s?!s->passive():(id!=60 && id!=61))skills::initialBook(hero,id);
                st8(hero+19499,1);
            }
            std::fprintf(stderr,"[classes] P%u %s base=%u tag=%08x starter=%u gold=%u\n",slot+1,
                profile->name.c_str(),profile->base,ld32(hero+skills::classOffset),profile->starter,ld32(hero+228));
        }
        void maxima(unsigned p) const {
            Race race=passive(p);
            if(race==None)return;
            if(auto profile=skills::registry().profile(identity(p))){
                unsigned level=ld8(p+88),last=ld8(p+19498);
                if(level && level<=60){
                    if(last && last<level)st32(p+232,ld32(p+232)+(level-last)*profile->extraSkills);
                    if(last!=level)st8(p+19498,level);
                    auto plus=[&](unsigned at,unsigned n){
                        if(n)st32(p+at,std::bit_cast<unsigned>(std::bit_cast<float>(ld32(p+at))+float(n)));
                    };
                    plus(0xb0,profile->health+(level-1)*profile->healthGrowth);
                    plus(0xc4,profile->mana+(level-1)*profile->manaGrowth);
                }
            }
            if(skills::registry().advanced && (p-skills::party)%0x4c30==0){
                unsigned seat=(p-skills::party)/0x4c30;
                for(unsigned i=0;i<2;i++){
                    auto addr=p+(i?196:176);
                    skills::put(addr,skills::real(addr)+skills::rules::stat(seat,skills::rules::HealthMax+i));
                }
            }
            if(race==Barbarian)st32(p+0xb0,scaled(ld32(p+0xb0),1.05f));
            if(race==Erudite)st32(p+0xc4,scaled(ld32(p+0xc4),1.05f));
        }
        unsigned healing(unsigned p,unsigned amount,bool natural) const {
            Race race=passive(p);
            if(race!=None)if(auto profile=skills::registry().profile(identity(p)))
                amount=scaled(amount,1.f+(natural?profile->regen:profile->healing)*.01f);
            if(race==High)return scaled(amount,1.10f);
            if(natural && race==Iksar)return scaled(amount,1.25f);
            return amount;
        }
        void resist(unsigned p) const {
            if(skills::registry().advanced){
                unsigned a=ld32(p+0x43d8);
                if(skills::actorAddress(a))for(unsigned i=0;i<5;i++){
                    auto at=a+92+4*i;
                    skills::put(at,skills::real(at)+skills::rules::playerStat(p,skills::rules::Fire+i)*.01f);
                }
            }
            if(passive(p)!=Dark)return;
            unsigned actor=ld32(p+0x43d8);
            if(!actor)return;
            // Equipment has been summed. The native cap runs next.
            for(unsigned field:{0x64u,0x68u})
                st32(actor+field,std::bit_cast<unsigned>(std::bit_cast<float>(ld32(actor+field))+0.10f));
        }
        void attack(unsigned actor,unsigned item,unsigned& chance,unsigned& damage) const {
            if(!actor)return;
            for(unsigned n=0;n<4;++n){
                unsigned p=rta_layout::playerRecords+n*0x4c30;
                if(ld32(p+0x43d8)!=actor)continue;
                Race race=passive(p);
                if(auto profile=skills::registry().profile(identity(p))){
                    damage=scaled(damage,1.f+profile->damage*.01f);
                    chance=std::bit_cast<unsigned>(std::bit_cast<float>(chance)+profile->critical*.01f);
                }
                if(race==Vah)chance=std::bit_cast<unsigned>(std::bit_cast<float>(chance)+0.03f);
                if(race==Wood && item && ld32(item)>=0x100000 && ld32(item)<0x01ffffe0){
                    unsigned category=ld8(ld32(item)+0x1e);
                    if(category==4 || category==6)damage=scaled(damage,1.05f);
                }
                return;
            }
        }
        unsigned caption(unsigned row,unsigned dest){
            unsigned slot=ld8(rta_layout::naming);
            if(slot>=4)return 0;
            unsigned model=ld8(record(slot));
            if(!model || model>12)return 0;
            unsigned race=ld8(classByte(model)-1);
            if(race>=12)return 0;
            const auto& info=heritage[ancestry(race)];
            const char* texts[]={"Race","Lore","","Racial Passive",races[race],info.lore,"",info.effect};
            // fp holds only 128 UTF-16 units. Use the preceding 256-unit
            // scratch buffer at sp+16 for the full wrapped description.
            if(row==5)dest-=0x200;
            writeText(dest,texts[row]);
            return dest;
        }
        void heading(unsigned dest){
            unsigned slot=ld8(rta_layout::naming);
            if(slot>=4 || !slots[slot].choosing || slots[slot].job>=skills::classEnd)return;
            std::string title=std::string("Class: < ")+titleOf(slots[slot].job)+" >";
            writeText(dest,title.c_str());
        }
        void create(unsigned slot,unsigned fields,unsigned stats){
            if(slot>=4 || stats!=record(slot)+5)return;
            auto& pick=slots[slot];
            if(!pick.model || pick.choosing || pick.job>=skills::classEnd || pick.model!=ld8(record(slot)))return;
            if(ld32(fields+4)!=ld8(classByte(pick.model)-1))return;
            st32(fields,skills::registry().base(pick.job));
            st32(fields-80+skills::classOffset,pick.job>=8?skills::classTag|pick.job:0);
            std::fprintf(stderr,"[sandbox] P%u model %u class %u stats %u %u %u %u\n",
                slot+1,ld32(fields+4),pick.job,ld8(stats),ld8(stats+1),ld8(stats+2),ld8(stats+3));
            pick={};
        }
    } sandbox;
    enum Screen {normal,lobby,codeEntry,waitingRoom,configure,lan,addressEntry,session,invalidWorld,trustHost,modePicker,difficultyPicker,heroPicker,campaignPicker};
    static bool localLibrary(){
        return *env("RTA_LIBRARY_SESSION") && std::string_view(env("RTA_READONLY"))!="1" &&
               !*env("RTA_CON_TEST_HUB");
    }
    std::uint64_t lastTitle=0;
    struct WorldBrowser {
        std::string resumeVersion,resumeRow;
        static std::string duration(const std::string &row,unsigned index){
            if(row.size()!=192 || index>4)return "-";
            auto p=reinterpret_cast<const unsigned char*>(row.data()+176+3*index);
            unsigned minutes=p[0]+256*p[1]+65536*p[2];
            return std::to_string(minutes/60)+"h "+std::to_string(minutes%60)+"m";
        }
        bool resume=false;
        static unsigned newest(const std::vector<std::string>& list,bool conAvailable){
            // The library orders runs by save time across both campaigns.
            for(unsigned i=0;i<list.size();++i)
                if(list[i].size()>=2 && !list[i][1] && (!list[i][0] || conAvailable))return i;
            return unsigned(list.size());
        }
        static bool canLoadCon(){
            return campaign::kelethin.ready() && campaign::kelethin.checkpoints;
        }
        void scanTitle(){
            resumeVersion.clear();resumeRow.clear();
            if(!localLibrary())return;
            std::vector<std::string> list;
            std::string generation;
            flush_memory_card();
            if(!read_worlds(list,generation))return;
            auto i=newest(list,canLoadCon());
            if(i<list.size()){
                resumeRow=list[i];
                resumeVersion=std::move(generation);
            }
        }
        bool saveAs=false;
        bool automatic() const {
            return ld32(rta_layout::browser)==3 && (room::saveAccess.network || localLibrary() ||
                   std::string_view(env("RTA_READONLY"))=="1");
        }
        std::uint64_t pollFrame=0;
        unsigned polls=0;
        bool pollAgain(){
            const auto now=frames_run();
            if(now!=pollFrame){pollFrame=now;polls=0;}
            return ++polls<12;
        }
        bool beginCheckpoint(){
            if(room::saveAccess.network && room::saveAccess.local && !room::guestCheckpointRequested()){
                room::roomNotice.store("Only the host can save a checkpoint");
                return false;
            }
            if(room::saveAccess.network){
                room::saveAccess.open(ld8(rta_layout::browserPad),rta_layout::browser);
                if(!room::saveAccess.local)room::requestPartyCheckpoint();
            }
            if(std::string_view(env("RTA_READONLY"))=="1")return false;
            room::roomNotice.store("Saving...");
            return mount_active_world(campaign::kelethin.selected.load(),saveAs);
        }
        void finishCheckpoint(bool success){
            if(!automatic())return;
            saveAs=false;
            if(std::string_view(env("RTA_READONLY"))=="1"){
                room::roomNotice.store("Temporary session - progress was not saved");
                return;
            }
            if(room::saveAccess.network && success)return; // PrivateSave owns staged publication.
            if(!success || !commit_active_world()){
                room::roomNotice.store("Save failed. Try again at the checkpoint.");
                std::fprintf(stderr,"[checkpoint] failed\n");
            }
        }
        bool deleting=false;
        unsigned choice=0,removeHeroes=0;
        std::vector<std::string> rows;
        std::string version,notice;
        unsigned cursor=0;
        bool opened=false,wasSaving=false,wasLobby=false,retried=false;
        std::uint64_t readFrame=0;
        // State zero precedes card enumeration. Keep it here until a
        // checked world has been mounted and the guest cache invalidated.
        std::vector<unsigned> libraryIndex;
        std::vector<std::string> overview;
        unsigned person=0;
        static constexpr unsigned gold=0x8055cfff, ivory=0x80cde1ee;
        struct Painter {
            Cpu c;
            unsigned sp,buf;
            explicit Painter(const Cpu& caller):c(caller),sp(caller.r[29].w[0]-512),buf(sp+64){}
            void invoke(unsigned pc,std::initializer_list<unsigned> args){
                unsigned i=4;
                for(auto v:args)set32(c.r[i++],v);
                set32(c.r[29],sp);set32(c.r[31],0x100000);
                c.budget=1000000;call(c,pc,0);
            }
            void text(unsigned x,unsigned y,unsigned color,const std::string& str,bool left=false){
                Sandbox::writeText(buf,str.substr(0,64).c_str());
                invoke(rta_layout::lobbyColor,{color,~0u,0});
                if(!left)invoke(rta_layout::centerText,{x,y,buf,1000000});
                else {
                    // Use the same raw text call as centerText, without its half-width offset.
                    if(rta_layout::pal){x=x*512/640;y=y*256/224;}
                    // Preserve the column anchor when the HD pass replaces the disc font.
                    const bool previous=scene::run.leftAligned;
                    scene::run.leftAligned=true;
                    invoke(rta_layout::pal?0x181528u:0x180f80u,{x,y,buf,1000000});
                    scene::run.leftAligned=previous;
                }
            }
            void stats(const std::vector<std::string>& overview,unsigned person,const char* hero){
                const auto& data=overview[person];
                auto number=[&](unsigned offset){
                    std::uint64_t n=0;
                    std::memcpy(&n,data.data()+offset,sizeof n);
                    return n;
                };
                std::string name(hero,20);
                if(auto end=name.find(char(0));end!=name.npos)name.resize(end);
                name+="  -  Level "+std::to_string(unsigned(std::uint8_t(hero[20])));
                if(overview.size()>1)name="<  "+name+"  >";
                text(320,100,gold,name);
                text(320,127,gold,"Character Statistics");
                auto stat=[&](unsigned x,unsigned y,const char* label,unsigned field){
                    text(x,y,ivory,label,true);
                    text(x+157,y,ivory,std::to_string(number(field*8)),true);
                };
                stat(84,151,"Enemies slain",0);stat(339,151,"Bosses slain",1);
                stat(84,171,"Gold collected",3);stat(339,171,"Deaths",2);
                text(320,192,ivory,"Distance travelled   "+std::to_string(number(32))+" units");
                for(unsigned game=0;game<2;++game){
                    unsigned offset=40+58*game,y=222+70*game;
                    auto minutes=number(offset);
                    unsigned mask=data[offset+8],level=data[offset+9];
                    std::string heading=game?"Return to Arms":"Champions of Norrath";
                    text(320,y,gold,heading+"    "+std::to_string(minutes/60)+"h "+std::to_string(minutes%60)+"m");
                    std::string location=data.c_str()+offset+10;
                    if(location.size()>30)location=location.substr(0,27)+"...";
                    text(320,y+19,ivory,level?location+"  -  "+levels[level%4]:mask?"Completed":"No checkpoint");
                    std::string completed;
                    for(unsigned i=1;i<=3;++i)if(mask&(1u<<(i-1))){
                        if(!completed.empty())completed+=", ";
                        completed+=levels[i];
                    }
                    text(320,y+38,mask?0x8077d794:ivory,mask?"Cleared: "+completed:"No recorded clears");
                }
                text(320,365,ivory,overview.size()>1?"Left / Right  Change hero       {  Back":"{  Back");
                invoke(rta_layout::lobbyFlush,{});
                st32(sp,0);
                invoke(rta_layout::lobbyPanel,{36,89,569,306,6,0x80808080,0,0});
            }
        };
        int step(const Cpu& caller,bool saving,RtaOptions* lobby=nullptr){
            const bool con=campaign::kelethin.selected.load();
            const unsigned press=caller.r[21].w[0],repeat=press|caller.r[30].w[0];
            // A new browser context must not inherit a filtered or empty view.
            // An async first save may finish after the initial enumeration.
            const bool localLoad=!saving && !lobby;
            const bool modified=std::string_view(env("RTA_SAVES")).find("Modified")!=std::string_view::npos;
            const auto now=frames_run();
            if(wasSaving!=saving || wasLobby!=bool(lobby))opened=false;
            bool refresh=opened && localLoad && rows.empty() && !(press&ld32(rta_layout::back)) &&
                ((press&ld32(rta_layout::yes)) || (!retried && now-readFrame>=60));
            if(!opened || refresh){
                wasSaving=saving;wasLobby=bool(lobby);retried=refresh;readFrame=now;
                opened=true;deleting=false;cursor=0;rows.clear();notice.clear();overview.clear();
                flush_memory_card();
                if(!read_worlds(rows,version))notice="Cannot read saves. Back to retry";
                if(lobby){
                    libraryIndex.clear();
                    for(unsigned j=0;j<rows.size();++j){
                        if(bool(rows[j][0])!=lobby->lobbyCon)continue;
                        unsigned dest=unsigned(libraryIndex.size());
                        if(dest!=j)rows[dest]=std::move(rows[j]);
                        libraryIndex.push_back(j);
                    }
                    rows.resize(libraryIndex.size());
                }
                std::fprintf(stderr,"[worlds] %s rows=%zu frame=%u mode=%u\n",saving?"save":"load",rows.size(),unsigned(frames_run()),ld32(rta_layout::browser));
            }else if(press&ld32(rta_layout::back)){
                if(!overview.empty()){overview.clear();return 0;}
                if(deleting){deleting=false;return 0;}
                if(lobby){lobby->pickingCampaign=false;lobby->screen=campaignPicker;lobby->selection=lobby->lobbyCon?0:1;}
                opened=false;
                return -1;
            }
            const bool continuing=localLoad && resume;
            if(continuing){
                resume=false;
                auto latest=newest(rows,canLoadCon());
                if(version!=resumeVersion || latest>=rows.size())
                    notice="Save list changed. Back to refresh";
                else cursor=latest;
            }
            const unsigned total=unsigned(rows.size())+saving;
            const unsigned pageId=0x40000000u+cursor/5*2+saving;
            if(!continuing && !deleting && overview.empty() && total){
                int hover=pointer::takeHover(frames_run(),rta_layout::browser,pageId,pointer::Screen::slots);
                const unsigned previous=cursor;
                if(hover>=0 && unsigned(hover)<total)cursor=unsigned(hover);
                if(repeat&0x1001000u)cursor=(cursor+total-1)%total;
                else if(repeat&0x2004000u)cursor=(cursor+1)%total;
                else if(repeat&0x802000)cursor=cursor/5+1<(total+4)/5?std::min(cursor+5,total-1):0;
                else if(repeat&0x408000)cursor=cursor>=5?cursor-5:total-1;
                if(cursor!=previous && lobby)notice.clear();
            }
            const int index=int(cursor)-int(saving);
            std::string reason;
            bool target=con;
            if(total && index>=0){
                auto& r=rows[index];
                target=r[0]!=0;
                if(r[1]==1)reason="Completed - import from character creation";
                else if(r[1])reason="Requires another campaign layout";
                else if(saving && target!=con)reason="Cannot overwrite a different campaign";
                else if(target && (!campaign::kelethin.ready() || (!campaign::kelethin.checkpoints &&
                        !(lobby && *env("RTA_NATIVE_PARTY") && *env("RTA_LOBBY_LIBRARY")))))
                    reason="Build Champions of Norrath in the launcher";
            }
            const bool canDelete=!continuing && !lobby && total && index>=0 && notice.empty() && !replay_active();
            const bool accept=press&ld32(rta_layout::yes);
            constexpr unsigned deletePage=0x50000000u;
            unsigned seats[4]{},eligible=0;
            if(!canDelete)deleting=false;
            // Square / X on a pad. Keep the keyboard R1 binding (F) because
            // the keyboard Square binding is also the primary mouse click.
            const bool keyboard=prompts::keyboard.load();
            const unsigned deleteButton=keyboard?0x08u:0x80u;
            if(!overview.empty()){
                if(press&4){overview.clear();return 0;}
                if(repeat&0x802000)person=(person+1)%overview.size();
                else if(repeat&0x408000)person=(person+overview.size()-1)%overview.size();
            }else if(localLoad && !continuing && total && !deleting && (press&4)){
                person=0;
                if(!read_overview(cursor,version,overview)){
                    overview.clear();notice="Stats unavailable. Back to refresh";
                    return 0;
                }
            }else if(canDelete && !deleting && (press&deleteButton)){
                deleting=true;
                choice=removeHeroes=0;
                return 0;
            }
            if(deleting){
                for(unsigned j=0;j<4;++j)
                    if(rows[index][191]&(1u<<j))seats[eligible++]=j;
                int hit=pointer::takeHover(frames_run(),rta_layout::browser,deletePage,pointer::Screen::list);
                if(hit>=0 && unsigned(hit)<=eligible+1)choice=unsigned(hit);
                if(press&0x1001000u)choice=choice?choice-1:eligible+1;
                else if(press&0x2004000u)choice=(choice+1)%(eligible+2);
                else if(accept){
                    if(!choice){deleting=false;return 0;}
                    if(choice<=eligible)removeHeroes^=1u<<seats[choice-1];
                    else{
                        deleting=false;
                        if(!delete_world(index,target,removeHeroes,version))
                            notice="Check saves. Back to refresh";
                        else opened=false; // re-read sorted rows and generation
                        return 0;
                    }
                }
            }else if(overview.empty() && total && reason.empty() && notice.empty() && (continuing || accept)){
                if(lobby){
                    std::string data;
                    unsigned protocol=target?room::lobbyState.conProtocol():0;
                    if(!read_lobby_world(data,libraryIndex[index],target,version))
                        notice="Save unavailable. Back to refresh";
                    else if((target && !protocol) || !room::validCampaign(data))
                        notice="This save is incompatible with online play";
                    else{
                        std::fprintf(stderr,"[room] lobby world %u campaign=%s rows=%u\n",libraryIndex[index],target?"con":"rta",total);
                        lobby->hostWorld=libraryIndex[index];
                        lobby->hostVersion=version;
                        lobby->pickingCampaign=false;
                        lobby->selection=0;
                        lobby->chooseWorld(std::move(data),protocol);
                        opened=false;
                        return -1; // close the native browser without loading a local game
                    }
                }else{
                    // The guest may have just formatted a blank card. Preserve
                    // its allocation while MCMAN still owns the open directory.
                    if((saving && rows.empty()) || mount_world(index,target,saving,version)){
                        if(!saving)saveAs=false;
                        selectCampaign(target);
                        if(!saving && !disc::restore_defeats(room::worldDefeats)){
                            notice="Enemy data unavailable. Back to refresh";
                            return 0;
                        }
                        if(target)std::fprintf(stderr,"[campaign] card=kelethin (world browser)\n");
                        opened=false;
                        std::fprintf(stderr,"[worlds] selected=%d campaign=%s\n",index,target?"con":"rta");
                        return 1;
                    }
                    notice="Save unavailable. Back to refresh";
                }
            }
            Painter paint(caller);
            if(!overview.empty()){
                paint.stats(overview,person,rows[cursor].data()+50+person*27);
                return 0;
            }
            const unsigned first=cursor/5*5;
            if(deleting){
                const auto& row=rows[index];
                pointer::begin(rta_layout::browser,deletePage);
                auto& menu=pointer::drawing;
                menu.selected=int(choice);
                paint.text(320,96,gold,"Delete save "+std::to_string(index+1)+"?");
                paint.text(320,125,ivory,target?"Champions of Norrath":"Return to Arms");
                paint.text(320,145,ivory,std::string(row.c_str()+2).substr(0,32));
                paint.text(320,165,ivory,row.c_str()+159);
                paint.text(320,190,gold,"Heroes in other saves are always kept");
                for(unsigned i=0;i<=eligible+1;++i){
                    unsigned y=216+i*23;
                    std::string label="Cancel";
                    if(i==eligible+1)label=removeHeroes?"Delete save and marked heroes":"Delete save only";
                    else if(i){
                        unsigned j=seats[i-1];
                        label=std::string(row.data()+50+27*j,20);
                        if(auto end=label.find(char(0));end!=std::string::npos)label.resize(end);
                        if(label.size()>14)label=label.substr(0,11)+"...";
                        label="P"+std::to_string(j+1)+"  "+label+((removeHeroes&(1u<<j))?" - DELETE HERO":" - Keep for Import");
                    }
                    menu.rows[menu.count++]={int(i),320,int(y)+13,250};
                    paint.text(320,y,i==choice?0x80ffffff:ivory,label);
                }
                pointer::publish(frames_run());
                paint.text(320,363,ivory,choice && choice<=eligible?"~  Toggle hero      {  Cancel":"~  Confirm      {  Cancel");
                paint.invoke(rta_layout::lobbyFlush,{});
                unsigned y=221+choice*23;
                paint.invoke(rta_layout::pal?0x17c118u:0x17bd30u,{66,y,574,y+19,6,0x60366876});
                st32(paint.sp,0);
                paint.invoke(rta_layout::lobbyPanel,{36,89,569,306,6,0x80808080,0,0});
                return 0;
            }
            pointer::begin(rta_layout::browser,0x40000000u+first/5*2+saving);
            auto& menu=pointer::drawing;
            menu.screen=pointer::Screen::slots;
            menu.selected=int(cursor);
            paint.text(320,96,gold,saving?"Save Game":"Load Saved Game");
            if(!total && notice.empty()){
                paint.text(320,166,ivory,modified?"No saves for these modified packs":"No saved games");
                if(modified){
                    paint.text(320,252,ivory,"Restore the same packs and settings");
                    paint.text(320,274,ivory,"in the editor, then restart the game.");
                }
            }
            if(localLoad && !total && !notice.empty())paint.text(320,166,ivory,"Could not read the save library");
            for(unsigned i=first;i<first+5 && i<total;++i){
                const unsigned y=129+(i-first)*17;
                menu.rows[menu.count++]={int(i),320,int(y)+13,254};
                unsigned color=i==cursor?0x80ffffff:ivory;
                if(!i && saving){
                    paint.text(98,y,color,"New Save",true);
                    continue;
                }
                auto& row=rows[i-saving];
                paint.text(77,y,color,std::to_string(i+1-saving)+".");
                std::string location=row.c_str()+2;
                if(location.size()>27)location=location.substr(0,24)+"...";
                paint.text(98,y,color,location,true);
                std::string stamp=row.c_str()+159;
                paint.text(411,y,color,stamp.empty()?"-":stamp.substr(0,10));
                paint.text(520,y,color,stamp.size()<16?"-":stamp.substr(11,5));
            }
            pointer::publish(frames_run());
            if(total>5 && !(canDelete && !reason.empty()))paint.text(320,224,ivory,"<   Page "+std::to_string(first/5+1)+" / "+std::to_string((total+4)/5)+"   >");
            if(total){
                paint.text(320,244,gold,target?"Champions of Norrath":"Return to Arms");
                if(index<0)paint.text(320,270,ivory,"Keep all existing saves");
                else{
                    auto& row=rows[index];
                    unsigned count=0;
                    for(unsigned j=0;j<4;++j){
                        const auto* hero=reinterpret_cast<const unsigned char*>(row.data()+50+27*j);
                        if(!hero[20])continue;
                        unsigned tag=0;
                        std::memcpy(&tag,hero+23,4);
                        std::string name(reinterpret_cast<const char*>(hero),20);
                        if(auto end=name.find(char(0));end!=std::string::npos)name.resize(end);
                        if(hero[21]<12 && hero[22]<7)
                            name+=" - "+heroStats(hero[20],hero[21],skills::registry().identity(hero[22],tag));
                        paint.text(320,299+16*count++,ivory,name+"   "+duration(row,j+1));
                    }
                    paint.text(112,264,ivory,"Players  "+std::to_string(count),true);
                    paint.text(234,264,ivory,"Playtime",true);
                    paint.text(328,264,ivory,":");
                    paint.text(344,264,ivory,duration(row,0),true);
                    paint.text(234,281,ivory,"Difficulty",true);
                    paint.text(328,281,ivory,":");
                    paint.text(344,281,ivory,levels[unsigned(row[158])%4],true);
                }
            }
            const char* deleteHint=keyboard?"\205  Delete":"}  Delete";
            if(canDelete && !reason.empty())paint.text(320,224,ivory,localLoad?std::string("\203  Stats      ")+deleteHint:deleteHint);
            paint.text(320,363,ivory,!notice.empty()?notice:!reason.empty()?reason:canDelete?
                 std::string(localLoad?"~  Select     \203  Stats     ":"~  Select      ")+deleteHint+"      {  Back":total?"~  Select      {  Back":
                 localLoad?"~  Refresh      {  Back":"{  Back");
            paint.invoke(rta_layout::lobbyFlush,{});
            // The guest draws foreground first, then the selection strip and inset frame.
            if(total){
                unsigned y=134+(cursor-first)*17;
                paint.invoke(rta_layout::pal?0x17c118u:0x17bd30u,{66,y,574,y+17,6,0x60366876});
            }
            st32(paint.sp,0);
            paint.invoke(rta_layout::lobbyPanel,{61,125,519,101,6,0x80616369,0,0});
            st32(paint.sp,0);
            paint.invoke(rta_layout::lobbyPanel,{36,89,569,306,6,0x80808080,0,0});
            return 0;
        }
    } worlds;

    // Keep the disc's templates in place. Only the selected rig is drawn
    // at the first camera stop, from the flight in through the editing pages.
    struct RacePicker {
        using Painter=WorldBrowser::Painter;
        static constexpr unsigned base=rta_layout::naming, visible=8;
        static constexpr unsigned camera=rta_layout::pal?0x22b9d8:0x22a6f8;
        struct Row {unsigned model[2]{};};
        Row rows[std::size(Sandbox::races)+1]{};
        unsigned count=0,index=0,first=0,gender=0,rec=0,cache=0,shown=0;
        static constexpr unsigned beamTicks=26;
        unsigned beamRemaining=0;
        unsigned actor(unsigned model)const{return ld32(cache+0x1558+4*model);}
        static unsigned body(unsigned model){return ld8(Sandbox::classByte(model)-1);}
        // Redirect both ends of the disc's camera paths, including Back and
        // player handoff. Preserve the title and import stops.
        static void cameraStops(Cpu& c){
            for(unsigned r:{4u,5u}){
                unsigned mark=c.r[r].w[0];
                if(mark && mark<=std::size(Sandbox::races))set32(c.r[r],1);
            }
        }
        void stage(){
            auto& view=scene::raceStage;
            unsigned slot=ld8(base),state=ld8(base+1),pool=ld32(rta_layout::creation-36);
            unsigned model=slot<4?ld8(Sandbox::record(slot)):0;
            if(!pool || !model || model>std::size(Sandbox::races)){view={};return;}
            unsigned anchor=ld32(pool+0x155c),target=ld32(pool+0x1558+4*model);
            if(!anchor || !target){view={};return;}
            // One fixed mark for the preview and its gate effect on every page.
            constexpr float offset[]={-18.f,-14.f,-6.f};
            for(unsigned i=0;i<3;++i)
                view.xyz[i]=std::bit_cast<float>(ld32(anchor+16+4*i))+offset[i];
            if(view.actor!=target || !view.live()){
                view.job=~0u;
                view.changed=frame_count();
                view.pending=false;
            }
            view.actor=target;
            view.model=body(model);
            view.frame=frame_count();
            view.picker=state<=1;
            if(view.picker){
                view.job=~0u;
                view.gesture=0;
            }
        }
        void populate(unsigned model){
            count=first=index=gender=0;
            for(unsigned m=1;m<=std::size(Sandbox::races);++m){
                auto race=Sandbox::ancestry(body(m));
                if(race==Sandbox::None)continue;
                unsigned i=0;
                while(i<count && Sandbox::ancestry(body(rows[i].model[0]))!=race)++i;
                if(i==count)rows[count++]={{m,0}};
                else rows[i].model[1]=m;
                if(m==model){index=i;gender=rows[i].model[1]==m;}
            }
            if(ld8(base+0x8f))rows[count++]={};
        }
        int input(Cpu& caller){
            unsigned slot=ld8(base);
            if(slot>=4)return 0;
            auto record=Sandbox::record(slot),model=unsigned(ld8(record));
            unsigned scene=ld32(rta_layout::creation-36);
            // Let the browser finish restoring the creation state before
            // restoring the template. Zero is the disc's import sentinel.
            if(partyImport.cancelled && ld32(rta_layout::browser)==~0u){
                if(!model && scene==cache && record==partyImport.creationRecord){
                    model=partyImport.creationModel;
                    st8(record,model);
                    st8(record+11,body(model));
                    set32(caller.r[19],model);
                    Painter(caller).invoke(camera,{1,1});
                }
                partyImport.cancelled=false;
                partyImport.creationModel=0;
            }
            if(!scene || !model || model>std::size(Sandbox::races) || ld32(base+7) || ld32(base+23)){
                shown=0;
                return 0;
            }
            if(!shown || cache!=scene || rec!=record || shown!=model){
                shown=0;
                scene::raceExitFrame=0;
                beamRemaining=0;
                cache=scene;rec=record;
                populate(model);
                if(!count || !actor(1))return 0;
            }
            unsigned pad=rta_layout::yes+28+88*slot;
            unsigned press=ld32(pad+12),move=ld32(pad+16)|press;
            int hover=pointer::takeHover(frames_run(),rec,first,pointer::Screen::list);
            if(hover>=0 && unsigned(hover)<count)index=unsigned(hover);
            else if(move&0x1001000)index=(index+count-1)%count;
            else if(move&0x2004000)index=(index+1)%count;
            if(index<first)first=index;
            if(index>=first+visible)first=index-visible+1;
            auto& row=rows[index];
            if(row.model[1] && (press&0xc0a000))gender^=1;
            unsigned selected=row.model[row.model[1]?gender:0];
            unsigned target=selected?selected:model;
            st32(base+19,0x3f800000);
            caller.f[2]=0;
            if(!actor(target))return 2;
            if(beamRemaining)--beamRemaining;
            const bool switched=target!=shown && model!=target;
            if(target!=shown){
                shown=target;
                st8(rec,target);st8(rec+11,body(target));
                stage();
            }
            if(selected && !beamRemaining && (switched || scene::raceStage.waiting())){
                Painter p(caller);
                // Spawn only the gate scroll's timed beam. The gameplay gate
                // object itself has no update/cleanup in the creation scene.
                p.invoke(rta_layout::pal?0x14fda8:0x14fdb8,{0x70});
                if(auto fx=p.c.r[2].w[0]){
                    for(unsigned i=0;i<3;++i)st32(p.buf+4*i,0x3f800000);
                    // Share a running beam across rapid moves to avoid additive whiteout.
                    beamRemaining=beamTicks;
                    p.c.f[12]=0x3f800000;
                    for(unsigned i=0;i<3;++i)st32(p.buf+16+4*i,std::bit_cast<unsigned>(scene::raceStage.xyz[i]));
                    p.invoke(rta_layout::pal?0x1f3a78:0x1f2cf0,{fx,p.buf+16,beamTicks,86,126,250,p.buf});
                }
            }
            if(press&(ld32(rta_layout::yes)|ld32(rta_layout::back))){
                shown=0;
                if(press&ld32(rta_layout::back))scene::raceExitFrame=frame_count();
                if(!selected && (press&ld32(rta_layout::yes))){
                    partyImport.cancelled=false;
                    partyImport.creationRecord=rec;
                    partyImport.creationModel=model;
                    st8(rec,0);
                }
                // A click can change the template and confirm in the same tick.
                set32(caller.r[19],ld8(rec));
                if(!ld8(rec))Painter(caller).invoke(camera,{0,0});
                return 1;
            }
            return 2;
        }
        std::vector<std::string> lore,effect;
        unsigned wrapped=Sandbox::None;
        bool wrappedHD=false;
        static constexpr float infoScale=.72f;
        static constexpr unsigned infoWidth=unsigned(136.f/infoScale);
        void wrap(Painter& p,std::vector<std::string>& lines,std::string s){
            lines.clear();
            while(!s.empty()){
                size_t n=std::min<size_t>(s.size(),40);
                if(n<s.size() && s.rfind(' ',n)!=s.npos)n=s.rfind(' ',n);
                while(n>1){
                    if(wrappedHD){
                        if(scene::hdBodyWidth(std::string_view(s).substr(0,n),rta_layout::pal)
                           <=infoWidth*(rta_layout::pal?1.6f:2.f))break;
                    }else{
                        Sandbox::writeText(p.buf,s.substr(0,n).c_str());
                        p.invoke(rta_layout::pal?0x180c98:0x1806f0,{ld32(rta_layout::fonts+4),p.buf,1000000});
                        if(p.c.r[2].w[0]<=(rta_layout::pal?infoWidth*4/5:infoWidth))break;
                    }
                    auto split=s.rfind(' ',n-1);
                    n=split==s.npos?n-1:split;
                }
                lines.push_back(s.substr(0,n));
                s.erase(0,n+(n<s.size() && s[n]==' '));
            }
        }
        bool draw(Cpu& caller){
            // The disc still paints the outgoing race panel during its fade.
            if(!shown)return scene::raceStage.live();
            Painter p(caller);
            constexpr unsigned gold=WorldBrowser::gold,ivory=WorldBrowser::ivory;
            p.invoke(rta_layout::lobbyFont,{ld32(rta_layout::fonts+4),7,ivory,~0u});
            pointer::begin(rec,first);
            auto& menu=pointer::drawing;
            menu.selected=int(index);
            p.text(94,40,gold,"Choose Race");
            for(unsigned i=first;i<count && i<first+visible;++i){
                unsigned y=88+(i-first)*31,m=rows[i].model[0];
                menu.rows[menu.count++]={int(i),94,int(y)+10,72};
                p.text(94,y,i==index?gold:ivory,m?Sandbox::races[body(m)]:"Import");
            }
            pointer::publish(frames_run(),room::phase()==room::playing);
            if(rows[index].model[0]){
                unsigned race=body(shown);
                auto& info=Sandbox::heritage[Sandbox::ancestry(race)];
                if(rows[index].model[1])p.text(94,352,gold,gender?"< Female >":"< Male >");
                p.text(547,40,gold,Sandbox::races[race]);
                bool hd=visual::flags()&visual::scalable;
                if(wrapped!=Sandbox::ancestry(race) || wrappedHD!=hd){
                    wrappedHD=hd;
                    wrapped=Sandbox::ancestry(race);
                    wrap(p,lore,info.lore);
                    wrap(p,effect,info.effect);
                }
                // Lay out the longer lines away from the screen edge. Scale only
                // this batch after both disc and HD fonts have been typeset.
                p.invoke(rta_layout::lobbyFlush,{});
                auto& sprites=ui::source.pending.sprites;
                auto firstGlyph=sprites.size();
                p.invoke(rta_layout::lobbyFont,{ld32(rta_layout::fonts+4),7,ivory,~0u});
                unsigned y=60;
                for(auto& line:lore){p.text(320-infoWidth/2,y,ivory,line,true);y+=21;}
                y=std::max(330u,y+12);
                p.text(320,y,gold,"Racial Passive");
                y+=28;
                for(auto& line:effect){p.text(320,y,0x8099efa0,line);y+=21;}
                p.invoke(rta_layout::lobbyFlush,{});
                // Widget coordinates are centred, with two horizontal units per pixel.
                const float dx=(547-320)*(rta_layout::pal?1.6f:2.f);
                const float dy=(68-224-(60-224)*infoScale)*(rta_layout::pal?256.f/224:1.f);
                for(auto& glyph:std::span(sprites).subspan(firstGlyph)){
                    if(!glyph.label)continue;
                    glyph.x=glyph.x*infoScale+dx;glyph.X=glyph.X*infoScale+dx;
                    glyph.y=glyph.y*infoScale+dy;glyph.Y=glyph.Y*infoScale+dy;
                }
                p.invoke(rta_layout::lobbyFont,{ld32(rta_layout::fonts+4),7,ivory,~0u});
            }else {
                p.text(547,40,gold,"Import");
                p.text(547,88,ivory,"Choose a saved");
                p.text(547,108,ivory,"hero to bring");
                p.text(547,128,ivory,"into play.");
            }
            p.text(320,411,ivory,"~  Accept       {  Back");
            p.invoke(rta_layout::lobbyFlush,{});
            unsigned y=88+(index-first)*31;
            p.invoke(rta_layout::pal?0x17c118:0x17bd30,{22,y,166,y+22,6,0x60366876});
            st32(p.sp,0);
            p.invoke(rta_layout::lobbyPanel,{9,24,170,372,6,0x80808080,0,0});
            p.invoke(rta_layout::lobbyPanel,{461,24,172,372,6,0x80808080,0,0});
            return true;
        }
    } racePicker;

    static bool adjustLocal(int id,bool accept,unsigned repeat){
        if(!accept && !(repeat&0xc0a000))return false;
        if(id==groundRow || id==beamRow){
            if(id==beamRow)room::setLootBeams(!room::lootBeams());
            else room::setGroundDetails(!room::groundDetails());
        }else if(id==attackRow || id==speedRow || id==blockRow || id==vibrationRow || id==muteRow ||
                 id==timestampRow || id==modelsRow || id==highlightRow || id==weightRow){
            if(id==modelsRow)comfort::models3D=!comfort::models3D;
            else if(id==highlightRow)comfort::highlightGear=!comfort::highlightGear;
            else if(id==weightRow)comfort::weightWarning=!comfort::weightWarning;
            else if(id==timestampRow)comfort::timestamps=!comfort::timestamps;
            else if(id==muteRow)comfort::mute=!comfort::mute;
            else if(id==attackRow)comfort::holdAttack=!comfort::holdAttack;
            else if(id==blockRow)comfort::toggleBlock=!comfort::toggleBlock;
            else {
                auto &value=id==speedRow?comfort::sensitivity:comfort::vibration;
                int low=id==speedRow?25:0, high=id==speedRow?200:100;
                int step=id==speedRow?25:10;
                int next=value.load()+((repeat&0x408000)?-step:step);
                value=accept && next>high?low:std::clamp(next,low,high);
            }
            comfort::save();
        }else return false;
        return true;
    }
    // Stay in the local pause overlay. Never dispatch the disc's options
    // command or borrow the shared options table during network play.
    struct RoomOptions {
        static constexpr unsigned entry=RtaParty::pause+5*16;
        static constexpr int rows[]={speedRow,blockRow,attackRow,vibrationRow,muteRow,timestampRow,
                                     groundRow,beamRow,highlightRow,weightRow,modelsRow};
        unsigned cursor=0,flags=0,style=0;
        bool active=false,visible=false;
        static unsigned size(){return std::size(rows)-(visual::nativeStartup?0:1);}
        void begin(unsigned pad){
            active=room::phase()==room::playing;
            if(!active){visible=false;return;}
            flags=ld32(entry+12);style=ld32(entry+4);
            st32(entry+12,0);st32(entry+4,0);
            if(!pad || !visible)return;
            const auto press=ld32(pad+12),repeat=ld32(pad+16);
            if(press&ld32(rta_layout::back)){
                visible=false;
                std::fprintf(stderr,"[room] local options closed\n");
            }
            else if(repeat&0x1001000u)cursor=(cursor+size()-1)%size();
            else if(repeat&0x2004000u)cursor=(cursor+1)%size();
            else if(adjustLocal(rows[cursor],press&ld32(rta_layout::yes),repeat) && std::getenv("RTA_MENU_LOG"))
                std::fprintf(stderr,"[room] local option changed row=%u speed=%d\n",cursor,comfort::sensitivity.load());
            st32(pad+12,0);st32(pad+16,0);
        }
        void restore(){
            if(!active)return;
            st32(entry+12,flags);st32(entry+4,style);
            active=false;
        }
        void draw(WorldBrowser::Painter& paint){
            using W=WorldBrowser;
            paint.text(320,96,W::gold,"Options - This player only");
            auto toggle=[](const char* name,bool on){return std::string(name)+(on?": On":": Off");};
            const std::string labels[]={
                "Camera sensitivity: "+std::to_string(comfort::sensitivity.load())+"%",
                toggle("Toggle block",comfort::toggleBlock),toggle("Hold to attack",comfort::holdAttack),
                "Vibration strength: "+std::to_string(comfort::vibration.load())+"%",
                toggle("Mute when unfocused",comfort::mute),toggle("Chat timestamps",comfort::timestamps),
                toggle("Ground item tooltips",room::groundDetails()),toggle("Loot beams",room::lootBeams()),
                toggle("Highlight new gear",comfort::highlightGear),toggle("Carry weight warning",comfort::weightWarning),
                toggle("3D inventory items",comfort::models3D)};
            static_assert(std::size(labels)==std::size(rows));
            for(unsigned i=0;i<size();++i)
                paint.text(320,124+21*i,i==cursor?W::gold:W::ivory,i==cursor?"> "+labels[i]+" <":labels[i]);
            paint.text(320,365,W::ivory,"Left / Right  Change       {  Back");
            paint.invoke(rta_layout::lobbyFlush,{});
            st32(paint.sp,0);
            paint.invoke(rta_layout::lobbyPanel,{36,89,569,306,6,0x80808080,0,0});
        }
    };
    struct AchievementBrowser {
        bool open=false,failed=false;
        unsigned category=0,filter=0,index=0,detail=0;
        std::vector<unsigned> items;
        std::vector<std::string> groups;
        static constexpr unsigned visible=11;
        unsigned first()const{return index/visible*visible;}
        unsigned pageId()const{return 0x7a000000+category*1024+filter*256+first();}
        void select(){
            items.clear();index=detail=0;failed=false;
            const auto& rows=achievements::profile.entries;
            for(unsigned i=0;i<rows.size();++i){
                const auto& e=rows[i];
                if(category && groups[category]!=e.category)continue;
                if(filter==1 && !e.earned())continue;
                if(filter==2 && e.earned())continue;
                items.push_back(i);
            }
        }
        void enter(){
            *this=AchievementBrowser{};
            open=true;
            groups.emplace_back("All categories");
            for(auto& e:achievements::profile.entries)
                if(!e.category.empty() && std::find(groups.begin(),groups.end(),e.category)==groups.end())
                    groups.push_back(e.category);
            select();
        }
        void input(unsigned pad){
            unsigned press=ld32(pad+12),repeat=press|ld32(pad+16);
            st32(pad+12,0);st32(pad+16,0);
            if(press&ld32(rta_layout::back)){open=false;pointer::clearHover();return;}
            if(press&4){filter=(filter+1)%3;select();return;}
            if(repeat&0xc0a000){
                category=(category+((repeat&0x802000)?1:groups.size()-1))%groups.size();
                select();return;
            }
            unsigned count=unsigned(items.size());
            if(!count)return;
            auto previous=index;
            int hover=pointer::takeHover(frames_run(),title,pageId(),pointer::Screen::list);
            if(hover>=0 && unsigned(hover)<count)index=unsigned(hover);
            if(repeat&0x1001000)index=(index+count-1)%count;
            else if(repeat&0x2004000)index=(index+1)%count;
            auto& profile=achievements::profile;
            const auto& e=profile.entries[items[index]];
            if(previous!=index){detail=0;failed=false;}
            if(press&8)++detail; // R1 also works when Confirm equips a title.
            if(press&ld32(rta_layout::yes)){
                if(e.earned() && !e.reward.empty())failed=!profile.toggle(e);
                else ++detail;
            }
        }
        void draw(const Cpu& caller){
            // The title logo and Accept hint are submitted before the list.
            // This modal owns the entire interface until Back.
            ui::source.pending.sprites.clear();
            WorldBrowser::Painter p(caller);
            constexpr unsigned gold=WorldBrowser::gold,ivory=WorldBrowser::ivory,green=0x809ae393;
            const auto& profile=achievements::profile;
            unsigned total=unsigned(profile.entries.size()),earned=0,points=0;
            for(auto& e:profile.entries)if(e.earned()){++earned;points+=e.points;}
            auto rect=[&](unsigned x,unsigned y,unsigned w,unsigned h,unsigned color){
                if(w)p.invoke(rta_layout::pal?0x17c118:0x17bd30,{x,y,x+w,y+h,6,color});
            };
            auto panel=[&](unsigned x,unsigned y,unsigned w,unsigned h){
                st32(p.sp,0);
                p.invoke(rta_layout::lobbyPanel,{x,y,w,h,6,0x80808080,0,0});
            };
            p.invoke(rta_layout::lobbyFont,{ld32(rta_layout::fonts+4),7,ivory,~0u});
            p.text(320,25,gold,"Achievements");
            p.text(320,49,ivory,std::to_string(earned)+" / "+std::to_string(total)+" unlocked     "+
                std::to_string(total?earned*100/total:0)+"%     "+std::to_string(points)+" points");
            p.text(157,94,gold,"<  "+groups[category]+"  >");
            pointer::begin(title,pageId());
            auto& menu=pointer::drawing;
            menu.selected=int(index);
            for(unsigned i=first();i<items.size() && i<first()+visible;++i){
                auto& e=profile.entries[items[i]];
                unsigned y=123+22*(i-first());
                menu.rows[menu.count++]={int(i),157,int(y)+10,124};
                p.text(49,y,e.earned()?gold:ivory,e.earned()?"*":"-");
                p.text(62,y,i==index?gold:e.earned()?green:ivory,e.name,true);
            }
            pointer::publish(frames_run());
            constexpr const char* filters[]={"All","Unlocked","Locked"};
            p.text(157,369,ivory,std::string(filters[filter])+"    "+
                std::to_string(items.empty()?0:index+1)+" / "+std::to_string(items.size()));
            const auto* row=items.empty()?nullptr:&profile.entries[items[index]];
            if(!row)p.text(464,211,ivory,!profile.loaded?"Library unavailable":"No matching achievements");
            else if(row->hidden){
                p.text(464,162,gold,"Hidden Achievement");
                p.text(464,211,ivory,"Unlock to reveal the details.");
            }else{
                auto& e=*row;
                p.text(464,99,gold,e.name);
                p.text(464,124,ivory,e.category+"    "+std::to_string(e.points)+" points");
                std::vector<std::string> lines;
                auto wrap=[&](std::string s){
                    while(!s.empty()){
                        size_t n=std::min<size_t>(40,s.size());
                        auto fits=[&]{
                            if(visual::flags()&visual::scalable)
                                return scene::hdBodyWidth(std::string_view(s).substr(0,n),rta_layout::pal)
                                       <=254.f*(rta_layout::pal?1.6f:2.f);
                            Sandbox::writeText(p.buf,s.substr(0,n).c_str());
                            p.invoke(rta_layout::pal?0x180c98:0x1806f0,{ld32(rta_layout::fonts+4),p.buf,1000000});
                            return p.c.r[2].w[0]<=(rta_layout::pal?203u:254u);
                        };
                        while(n>1 && !fits()){
                            auto split=s.rfind(' ',n-1);
                            n=split!=s.npos && split?split:n-1;
                        }
                        if(n==40 && n<s.size()){
                            auto split=s.rfind(' ',n);
                            if(split!=s.npos && split)n=split;
                        }
                        lines.push_back(s.substr(0,n));
                        s.erase(0,n);s.erase(0,s.find_first_not_of(' '));
                    }
                };
                wrap(e.description);
                if(!e.summary.empty()){
                    lines.resize((lines.size()+4)/5*5);
                    wrap(e.summary);
                }
                auto pages=std::max<size_t>(1,(lines.size()+4)/5);
                auto start=detail%pages*5;
                for(unsigned i=0;i<5 && start+i<lines.size();++i)
                    if(!lines[start+i].empty())p.text(337,149+i*20,ivory,lines[start+i],true);
                if(pages>1)p.text(464,365,ivory,std::string(e.earned() && !e.reward.empty()?
                    "Â…  Details   ":"~  Details   ")+std::to_string(1+detail%pages)+" / "+std::to_string(pages));
                std::string who=e.race;
                if(e.job>=0)who+=(who.empty()?"":" ")+std::string(Sandbox::titleOf(e.job));
                if(who.empty())who=e.scope=="character"?"One hero":"All heroes";
                else if(e.scope=="character" && who.size()<=18)who+="  (one hero)";
                if(who.size()>30)who=who.substr(0,27)+"...";
                p.text(464,253,ivory,who);
                p.text(464,277,gold,std::to_string(e.progress)+" / "+std::to_string(e.target));
                p.text(464,314,e.earned()?green:ivory,!e.earned()?"Locked":
                    e.date=="Retroactive"?"Unlocked retroactively":"Unlocked "+e.date+" UTC");
                if(!e.reward.empty()){
                    bool equipped=profile.selected==e.id;
                    std::string reward="Title - "+e.reward;
                    if(e.earned() && pages>1)reward=std::string(equipped?"~  Remove ":"~  Equip ")+e.reward;
                    p.text(464,340,gold,failed?"Could not save title":reward);
                    if(e.earned() && pages==1)p.text(464,365,ivory,equipped?"~  Remove title":"~  Equip title");
                }
            }
            p.text(320,411,ivory,"Left / Right  Category      \203  Filter      {  Back");
            p.invoke(rta_layout::lobbyFlush,{});
            if(row){
                rect(35,123+(index-first())*22,244,21,0x50366876);
                if(!row->hidden && row->target){
                    // Draw small catalogue badges in menu coordinates so
                    // both disc regions use the same silhouettes.
                    constexpr unsigned badges[][9]={
                        {7,15,30,156,120,48,104,196,128}, // sword
                        {16,124,511,273,273,146,146,68,56}, // shield
                        {16,16,56,511,254,124,108,198,130}, // star
                        {16,273,313,443,511,254,254,0,254} // crown
                    };
                    auto& badge=badges[row->icon=="sword"?0:row->icon=="shield"?1:row->icon=="star"?2:3];
                    for(unsigned y=0;y<9;++y){
                        for(unsigned x=0;x<9;){
                            if(!(badge[y]&(256>>x))){++x;continue;}
                            unsigned left=x++;
                            while(x<9 && (badge[y]&(256>>x)))++x;
                            rect(324+2*left,103+2*y,2*(x-left),2,row->earned()?gold:ivory);
                        }
                    }
                    rect(344,302,unsigned(240.*std::min(row->progress,row->target)/row->target),5,gold);
                    rect(344,302,240,5,0x8018191d);
                }
            }
            panel(17,79,280,320);panel(306,79,316,320);
            panel(17,13,605,62);
        }
    };
    struct PauseStats {
        AchievementBrowser browser;
        RoomOptions options;

        std::vector<std::string> overview,names;
        unsigned person=0;
        std::uint64_t last=0;
        bool open=false;
        void check(){
            auto now=frames_run();
            if(now<last || now-last>5 || (rta_party.active && rta_party.picker) || (room::phase()!=room::playing && options.visible))open=browser.open=options.visible=false;
            last=now;
        }
        void load(){
            const bool online=room::phase()==room::playing;
            const unsigned count=online?1:std::min(4u,ld32(RtaParty::count));
            person=online?0:std::min(count-1,ld32(RtaParty::owner));
            names.clear();
            overview.clear();
            std::string tokens;
            for(unsigned i=0;i<count;++i){
                auto h=room::statisticsHero(i);
                if(!h)return;
                std::string label(21,0);
                for(unsigned j=0;j<20 && h[j];++j)
                    label[j]=h[j]>=32 && h[j]<127 && h[j]!='%'?char(h[j]):'?';
                label[20]=char(h[88]);
                names.push_back(label);
                if(h[20]!='R' || h[21]!='B'){tokens+=" -";continue;}
                tokens+=' ';
                constexpr char hex[]="0123456789abcdef";
                for(unsigned j=22;j<32;++j){
                    tokens+=hex[h[j]>>4];
                    tokens+=hex[h[j]&15];
                }
            }
            if(!read_active_overview(campaign::kelethin.selected.load(),tokens,overview) ||
               overview.size()!=count)overview.clear();
        }
        // Insert Statistics and Achievements immediately before Quit for native draw/input only.
        // Restore the original row, terminator and adjacent data before dispatch.
        static constexpr unsigned row=8, tail=RtaParty::pause+16*row;
        unsigned backup[16]{},pad=0,extraRow=0;
        bool extended=false;
        void begin(unsigned input){
            check();
            if((rta_party.active && rta_party.picker) || ld32(tail+16)!=0)return;
            pad=input;
            options.begin(input);
            extended=true;
            for(unsigned i=0;i<16;++i)backup[i]=ld32(tail+4*i);
            for(unsigned i=0;i<8;++i)st32(tail+32+4*i,backup[i]);
            for(unsigned i=0;i<8;++i)st32(tail+4*i,i%4==0?backup[0]:0);
            if(extraRow && (backup[5]&255)==row)st32(tail+52,(row+extraRow)*257);
            if(!pad)return;
            if(browser.open){browser.input(pad);return;}
            if(!open)return;
            const unsigned press=ld32(pad+12);
            if(press&ld32(rta_layout::back))open=false;
            else if(!overview.empty()){
                if(press&0x802000)person=(person+1)%overview.size();
                else if(press&0x408000)person=(person+overview.size()-1)%overview.size();
            }
            st32(pad+12,0);st32(pad+16,0);
        }
        void restore(){
            if(!extended)return;
            options.restore();
            unsigned cursor=ld32(tail+52);
            unsigned position=cursor&255;
            extraRow=position>row && position<=row+2?position-row:0;
            backup[5]=extraRow?row*257:cursor;
            for(unsigned i=0;i<16;++i)st32(tail+4*i,backup[i]);
            extended=false;
        }
        unsigned finish(unsigned index){
            bool localOptions=options.active && index==5;
            if(options.active && pad && ld32(pad+12) && std::getenv("RTA_MENU_LOG"))
                std::fprintf(stderr,"[room] pause row=%u press=%x\n",index,ld32(pad+12));
            restore();
            if(localOptions){
                if(pad && (ld32(pad+12)&ld32(rta_layout::yes))){
                    options.visible=true;options.cursor=0;
                    st32(pad+12,0);st32(pad+16,0);
                    std::fprintf(stderr,"[room] local options opened\n");
                }
                return 0;
            }
            if(index==row+2)return row;
            if(index==row+1){
                if(pad && (ld32(pad+12)&ld32(rta_layout::yes))){
                    achievements::profile.refresh(true);
                    browser.enter();
                    st32(pad+12,0);st32(pad+16,0);
                }
                return 0;
            }
            if(index!=row)return index;
            if(ld32(pad+12)&ld32(rta_layout::yes)){
                open=true;
                load();
                st32(pad+12,0);st32(pad+16,0);
            }
            return 0;
        }
        bool draw(const Cpu& caller){
            check();
            if(browser.open){browser.draw(caller);return true;}
            if(!open && !options.visible)return false;
            WorldBrowser::Painter paint(caller);
            if(options.visible){options.draw(paint);return true;}
            if(!overview.empty())paint.stats(overview,person,names[person].data());
            else{
                paint.text(320,200,WorldBrowser::gold,"Statistics unavailable");
                paint.text(320,245,WorldBrowser::ivory,"{  Back");
                paint.invoke(rta_layout::lobbyFlush,{});
            }
            return open;
        }
    } pauseStats;
    unsigned localPicker=0, localRow=1, requestedMode=0;
    bool campaignNotice=false, localModeInput=false;
    unsigned conPausePad=0;
    const char* campaignLabel(unsigned i) const {
        if(i)return "Champions Return to Arms";
        if(!campaignNotice)return "Champions of Norrath";
        return *env("RTA_CON_PROFILE")?"Rebuild CON in launcher":"Build CON in launcher";
    }
    RtaParty heroes;
    static constexpr const char *levels[]={"Adventurous","Adventurous","Courageous","Champion"};
    unsigned difficultyCount=0;
    static constexpr const char* lobbyModes[]={"New Campaign","Load Campaign","Arena Co-op","Arena Competitive"};
    static bool enhanced(){return room::supportsCampaign();}
    static std::string heroName(const std::string &row){
        std::string name;
        for(unsigned char c:row){
            if(!c || name.size()==14)break;
            name+=c>=32 && c<127 && c!='%'?char(c):'?';
        }
        return name;
    }
    bool badHero=false;
    void importHero(){
        badHero=!room::lobbyState.select(std::string(reinterpret_cast<char*>(g_ram+RtaParty::image),0x4c30));
        selection=0;
    }
    bool pickingCampaign=false;
    bool lobbyCon=false;
    unsigned hostWorld=0;
    std::string hostVersion;
    void openWorldPicker(bool con){
        lobbyCon=con;
        screen=modePicker;selection=1;
        worlds.opened=false;
        pickingCampaign=room::openCampaignBrowser();
        if(!pickingCampaign){screen=invalidWorld;selection=0;}
    }
    bool pickCampaign(unsigned result){
        if(!pickingCampaign || screen!=modePicker || !room::lobbyState.active || ld32(rta_layout::browser)!=4)return false;
        if(result==0xffffffffu){
            pickingCampaign=false;
            selection=1;
            return false;
        }
        if(result!=1)return false;
        pickingCampaign=false;
        // Resolve the filename from the card directory entry (offset 32),
        // never assume a displayed row number is the physical save slot.
        unsigned row=ld32(rta_layout::slots);
        screen=invalidWorld;selection=0;
        if(row>=5)return true;
        char file[33]{};
        for(unsigned i=0;i<32;++i)file[i]=char(ld8(rta_layout::slotFiles+64*row+i));
        std::string name(file);
        auto mark=name.rfind("_slot");
        if(mark==std::string::npos || mark+6!=name.size() || name.back()<'0' || name.back()>'4')return true;
        RtaParty saved;
        unsigned slot=name.back()-'0';
        std::fprintf(stderr,"[room] campaign browser row %u slot %u\n",row,slot);
        saved.scan(slot);
        if(saved.choices.empty())return true;
        room::worldDefeats.clear();
        chooseWorld(std::move(saved.choices.front().record),0);
        return true; // have the disc close the browser through its Back path
    }
    void chooseWorld(std::string world,unsigned edition){
        auto &s=room::lobbyState;
        s.con=edition;
        room::campaign=std::move(world);
        s.mode=1;s.character.clear();
        heroes.choices.clear();
        unsigned n=(unsigned char)room::campaign[0x6a];
        for(unsigned j=0;j<n && j<4;++j){
            auto record=room::campaign.substr(RtaParty::first+14+j*RtaParty::stride,0x4c30);
            heroes.choices.push_back({"P"+std::to_string(j+1)+"  "+heroName(record),std::move(record)});
        }
        screen=n==1?waitingRoom:heroPicker;
        badHero=n==1 && !s.select(heroes.choices.front().record);
    }
    unsigned invite=0;
    std::string typed;
    bool editing=false, submitCode=false;
    void readCode(){
        while(auto key=room::codeKeys.take()){
            selection=0;
            if(key==13){submitCode=room::validCode(invite) && (!editing || typed.size()==4);break;}
            if(room::validCode(key)){invite=key;editing=false;continue;}
            if(key==8){
                if(!editing)typed=invite && invite<=9999?digits():"";
                if(!typed.empty())typed.pop_back();
            }else{
                if(!editing)typed.clear();
                if(typed.size()<4 && (!typed.empty() || key!='0'))typed+=char(key);
            }
            editing=true;
            invite=0;
            for(char c:typed)invite=invite*10+c-'0';
            for(size_t j=typed.size();j<4;++j)invite*=10;
        }
    }
    std::string digits(){
        if(editing)return typed+std::string(4-typed.size(),'_');
        if(invite>=10000000)return std::to_string(invite);
        return std::to_string(10000+invite).substr(1);
    }
    Screen screen=normal;
    // Every lobby subpage borrows the same disc table. Keep pending clicks
    // scoped to the actual page and its current set of actions.
    unsigned pointerPage(unsigned addr) const {
        if(localPicker && addr==localPicker)return 0x10000;
        if(addr!=gameType)return page;
        return unsigned(screen)*256+count;
    }
    unsigned selection=0;
    int ip[4]={127,0,0,1};
    std::string addressText(){
        return std::to_string(ip[0])+"."+std::to_string(ip[1])+"."+std::to_string(ip[2])+"."+std::to_string(ip[3]);
    }
    std::vector<std::string> saveDetails[5];
    bool detailsLoaded=false;
    static unsigned saveExtension(bool choosing){
        const unsigned mode=ld32(rta_layout::browser);
        return (mode==4 || (mode==3 && choosing)) && !room::saveAccess.watching()?48u:0u;
    }
    void resetSaveDetails(){
        detailsLoaded=false;
        for(auto& rows:saveDetails)rows.clear();
    }
    static std::string heroStats(unsigned level,unsigned race,unsigned job){
        return "L"+std::to_string(level)+" "+Sandbox::races[race]+" "+Sandbox::titleOf(job);
    }
    void drawSaveDetails(const Cpu& caller){
        const unsigned mode=ld32(rta_layout::browser), row=ld32(rta_layout::slots);
        if((mode!=3 && mode!=4) || row>=5)return;
        auto line=[&](unsigned y,const char* value){
            // Submit in the current font batch so the browser controls the fade.
            Cpu c=caller;
            const unsigned sp=caller.r[29].w[0]-512,buf=sp+64;
            sandbox.writeText(buf,value);
            set32(c.r[4],320);set32(c.r[5],y);
            set32(c.r[6],buf);set32(c.r[7],1000000);
            set32(c.r[29],sp);set32(c.r[31],0x100000);
            c.budget=1000000;
            call(c,rta_layout::centerText,0);
        };
        if(campaign::kelethin.selected.load()){
            // Copied slots can differ from the persistent library.
            line(287,campaign::kelethin.permanent?"Champions of Norrath":campaign::kelethin.checkpoints?"Kelethin - Test checkpoints":"Kelethin - Temporary saves only");
            return;
        }
        // Card directory order can differ from physical slot order.
        char file[33]{};
        for(unsigned i=0;i<32;++i)file[i]=char(ld8(rta_layout::slotFiles+64*row+i));
        std::string_view path(file);
        if(path.size()<6 || path.substr(path.size()-6,5)!="_slot" ||
           path.back()<'0' || path.back()>'4')return;
        const unsigned slot=path.back()-'0';
        if(!detailsLoaded){
            RtaParty saved;
            saved.scan();
            for(const auto& choice:saved.choices){
                const auto& r=choice.record;
                if(choice.slot>=5 || r.size()!=RtaParty::stride-14)continue;
                const unsigned job=(unsigned char)r[0x50],race=(unsigned char)r[0x54],level=(unsigned char)r[0x58];
                if(job>=7 || race>=12 || !level)continue;
                const auto name=RtaParty::characterName(r);
                unsigned tag=0;
                std::memcpy(&tag,r.data()+skills::classOffset,4);
                saveDetails[choice.slot].push_back(name+" - "+heroStats(level,race,skills::registry().identity(job,tag)));
            }
            detailsLoaded=true;
        }
        const auto& rows=saveDetails[slot];
        if(rows.empty() || rows.size()>4 || rows.size()!=ld16(rta_layout::slotHeaders+112*row+0x6a))return;
        for(unsigned i=0;i<rows.size();++i)line(287+18*i,rows[i].c_str());
    }
    bool pauseImportDraw=false;
    static void paintImportType(const Cpu& caller){
        for(unsigned i=0;i<sizeof ImportList::typeLabel;++i)
            st8(caller.r[17].w[0]+i,ImportList::typeLabel[i]);
        WorldBrowser::Painter paint(caller);
        paint.invoke(rta_layout::lobbyColor,{WorldBrowser::gold,~0u,0});
    }
    // Use the creation browser's actual list, text, stats and portrait frame.
    // Supply a temporary preview table below the caller's stack. The running
    // campaign keeps its own browser state and never enters creation input.
    void paintImportRows(const Cpu& caller,unsigned first,unsigned n,unsigned current){
        constexpr auto table=PartyImport::tablePtr,count=PartyImport::count,cursor=PartyImport::cursor;
        constexpr auto alpha=rta_layout::importOpacity;
        const unsigned oldTable=ld32(table),oldCount=ld8(count),oldCursor=ld8(cursor),oldAlpha=ld32(alpha);
        const unsigned sp=caller.r[29].w[0]-4096,rows=sp+896;
        static_assert(896+ImportList::visible*PartyImport::stride<=4096);
        for(unsigned i=0;i<n;++i)
            PartyImport::previewRow(rows+i*PartyImport::stride,rta_party.choices[first+i].record);
        st32(table,rows);st8(count,n);st8(cursor,current-first);st32(alpha,128);
        Cpu draw=caller;
        set32(draw.r[29],sp);
        set32(draw.r[19],sp+784);
        draw.budget=1000000;
        pauseImportDraw=true;
        call(draw,rta_layout::importDraw,0);
        pauseImportDraw=false;
        st32(table,oldTable);st8(count,oldCount);st8(cursor,oldCursor);st32(alpha,oldAlpha);
    }
    AchievementBrowser awards;
    bool paintLobby(Cpu &caller){
        if(caller.r[6].w[0]==title && awards.open){awards.draw(caller);return true;}
        const bool importing=caller.r[6].w[0]==RtaParty::pause && rta_party.picker && !rta_party.player &&
            rta_party.allowed() && frames_run()-rta_party.last<=5;
        if(!importing && caller.r[6].w[0]==RtaParty::pause){
            if(room::phase()==room::playing)room::drewPause=true;
            return pauseStats.draw(caller);
        }
        auto &s=room::lobbyState;
        auto phase=room::phase();
        if(caller.r[6].w[0]==campaignLevels && s.committed && s.mode<=1 && phase==room::playing)return true;
        const bool preview=caller.r[6].w[0]==title && worlds.resumeRow.size()==192 && ld8(title+68)==3;
        if(!importing && !preview && (caller.r[6].w[0]!=gameType || screen!=waitingRoom || !s.active ||
           (phase!=room::waiting && phase!=room::approve && phase!=room::staging)))return false;
        if(!importing && !preview){
            if(ld32(rta_layout::browser)!=0xffffffffu)return true;
            roomMenu(0);
            restore();
        }
        // Use the import screen's framed windows and the title font. Keep
        // temporary strings below the live menu stack, off the card image.
        Cpu c=caller;
        unsigned sp=caller.r[29].w[0]-512,buf=sp+64;
        auto invoke=[&](unsigned pc,std::initializer_list<unsigned> args){
            unsigned i=4;
            for(auto v:args)set32(c.r[i++],v);
            set32(c.r[29],sp);set32(c.r[31],0x100000);
            c.budget=1000000;call(c,pc,0);
            return c.r[2].w[0];
        };
        auto panel=[&](unsigned x,unsigned y,unsigned w,unsigned h){
            st32(sp,0);
            invoke(rta_layout::lobbyPanel,{x,y,w,h,6,0x80808080,0,0});
        };
        // US import browser 0x221338: headpic.lmp, indexed by appearance,
        // not class. Draw sprites before entering the font batch.
        const unsigned available=s.maxPlayers?s.maxPlayers:s.relayCapacity;
        const unsigned capacity=s.mode<=1 && available>=2 && available<=8 && (!s.con || *env("RTA_NATIVE_PARTY"))?available:4u;
        const unsigned players=std::min(capacity,unsigned(room::joined()));
        const unsigned rowTop=capacity>=5?216:224,rowPitch=capacity>5?184/capacity:capacity==5?36:35;
        auto selected=[&](unsigned j){
            const auto &card=s.cards[j];
            return j<players && card[0]>=1 && card[0]<=7 && card[2]<12;
        };
        // The import browser (0x221330) draws a hollow tile frame with
        // fixed-size corners. Scale its eight interfac.lmp pieces for a
        // 34px row so the corners don't overlap and obscure the face.
        struct Trim { const char* name; unsigned dx,dy,w,h; };
        constexpr Trim trim[]={
            {"tiletopleft.tex",0,0,8,8}, {"tiletopright.tex",26,0,8,8},
            {"tilebotleft.tex",0,26,8,8}, {"tilebotright.tex",26,26,8,8},
            {"tileleft.tex",0,8,8,18}, {"tileright.tex",26,8,8,18},
            {"tiletop.tex",8,0,18,8}, {"tilebot.tex",8,26,18,8}
        };
        unsigned tiles[std::size(trim)]{};
        bool checked=false,framed=false;
        // lobbyIcon converts the origin from menu units, but its scales
        // multiply raw texture pixels in the edition's framebuffer.
        constexpr float scaleX=rta_layout::pal ? 512.f/640.f : 1.f;
        constexpr float scaleY=rta_layout::pal ? 512.f/448.f : 1.f;
        auto sprite=[&](unsigned tex,unsigned x,unsigned y,unsigned w,unsigned h,unsigned layer){
            c.f[12]=std::bit_cast<unsigned>(float(x));
            c.f[13]=std::bit_cast<unsigned>(float(y));
            c.f[14]=std::bit_cast<unsigned>(float(w)*scaleX/ld16(tex));
            c.f[15]=std::bit_cast<unsigned>(float(h)*scaleY/ld16(tex+2));
            invoke(rta_layout::lobbyIcon,{tex,layer,0x80808080});
        };
        if(importing){
            const auto& rows=rta_party.choices;
            unsigned first=rta_party.start,current=rta_party.importIndex;
            unsigned n=std::min(ImportList::visible,unsigned(rows.size())-first);
            WorldBrowser::Painter paint(caller);
            auto& sprites=ui::source.pending.sprites;
            // Health bars and names have already been submitted in front
            // of the menu. Hide them only while this full panel is open.
            sprites.erase(std::remove_if(sprites.begin(),sprites.end(),[&](const auto& q){
                return q.y < -112.f*scaleY;
            }),sprites.end());
            unsigned race=~0u;
            const auto* hero=current<rows.size()?&rows[current].record:nullptr;
            auto word=[&](unsigned at){
                unsigned value=0;
                if(hero && hero->size()>=at+4)std::memcpy(&value,hero->data()+at,4);
                return value;
            };
            if(hero){
                ImportList::publish(RtaParty::pause,first,n,current);
                paintImportRows(caller,first,n,current);
                // Same-depth widgets are submitted front to back. Insert
                // the portrait between its frame and the outer backdrop.
                race=word(84);
                if(race<12){
                    unsigned name=ld32(rta_layout::portraitNames+4*race);
                    // Headpic is unloaded after creation. Asking the guest to
                    // resolve it from a paint callback can block on disc I/O.
                    // Decode once from the mounted disc in host memory instead.
                    static const lmp::Archive portraits("headpic");
                    static std::shared_ptr<ui::Texture> images[12];
                    auto& image=images[race];
                    if(!image && name && name<0x2000000-16){
                        std::string key;
                        for(unsigned k=0;k<16 && ld8(name+k);++k)key+=char(ld8(name+k));
                        auto bytes=portraits.get(key);
                        if(!bytes.empty()){
                            auto page=std::make_shared<ui::Texture>();
                            try{page->load(bytes);image=std::move(page);}
                            catch(const std::runtime_error&){ /* Keep the text preview available. */ }
                        }
                    }
                    if(image){
                        ui::source.pending.sprites.push_back({image,0x80808080,
                            150*scaleX,-117*scaleY,0,0,370*scaleX,-7*scaleY,
                            float(image->width),float(image->height),0,0,1280,512,6,false,false,true});
                    }
                }
                unsigned y=101+17*(current-first);
                paint.invoke(rta_layout::pal?0x17c118u:0x17bd30u,{108,y,298,y+17,6,0x40366876});
            }
            Sandbox::writeText(paint.buf,"Import Character");
            Sandbox::writeText(paint.buf+128,hero?"":"No saved characters");
            // The empty footer reserves the original panel height. Pause
            // keeps its own Select/Back controls below the browser.
            st16(paint.buf+256,0);
            st32(paint.sp,0);st32(paint.sp+8,0);
            paint.invoke(rta_layout::pal?0x1dfff0u:0x1df248u,
                         {paint.buf,hero?0u:paint.buf+128,paint.buf+256,128,rta_layout::pal?562u:500u,278,0,~0u});
            return true;
        }
        // Compact rows share the same frame artwork. Round tile boundaries
        // together so adjacent corners and edges meet at every party size.
        const unsigned side=capacity>5?rowPitch-2:34;
        auto edge=[side](unsigned v){return (v*side+17)/34;};
        const unsigned portraitX=50, textX=portraitX+side+8, rowWidth=362-textX;
        bool portrait[8]{};
        std::string titles[8],details[8];
        const unsigned body=ld32(rta_layout::fonts+4);
        auto width=[&](const std::string& line){
            sandbox.writeText(buf,line.c_str());
            return invoke(rta_layout::lobbyMeasure,{body,buf,1000000});
        };
        if(preview){
            const auto &row=worlds.resumeRow;
            auto hero=reinterpret_cast<const unsigned char*>(row.data()+50);
            panel(412,204,216,184);
            if(hero[20] && hero[21]<12){
                unsigned name=ld32(rta_layout::portraitNames+4*hero[21]);
                unsigned tex=name?invoke(rta_layout::portraitLookup,{rta_layout::portraitArchive,name}):0;
                if(tex && tex<=0x1fffffc && ld16(tex)==(rta_layout::pal?80:100) &&
                   ld16(tex+2)==(rta_layout::pal?114:100))sprite(tex,498,216,44,44,7);
            }
            constexpr unsigned gold=0x804ba3d6,ivory=0x80cde1ee;
            invoke(rta_layout::lobbyFont,{body,7,ivory,~0u});
            auto line=[&](unsigned y,unsigned color,std::string str){
                if(width(str)>192){
                    while(!str.empty() && width(str+"...")>192)str.pop_back();
                    str+="...";
                }
                sandbox.writeText(buf,str.c_str());
                invoke(rta_layout::lobbyColor,{color,~0u,0});
                invoke(rta_layout::centerText,{520,y,buf,1000000});
            };
            std::string name(row.data()+50,20);
            if(auto end=name.find(char(0));end!=std::string::npos)name.resize(end);
            line(264,gold,"Lv "+std::to_string(hero[20])+"  "+name);
            line(284,ivory,row[0]?"Champions of Norrath":"Return to Arms");
            line(302,ivory,row.c_str()+2);
            line(326,gold,"Playtime  "+WorldBrowser::duration(row,0));
            line(348,ivory,row[159]?row.c_str()+159:"Date unavailable");
            invoke(rta_layout::lobbyFlush,{});
            return false; // still draw the native title menu
        }
        for(unsigned j=0;j<players;++j){
            if(!selected(j))continue;
            const auto& card=s.cards[j];
            const std::string suffix=s.con && card[6]!=s.con?" - Waiting for CON":" - Ready";
            titles[j]=(room::lobbyNames[j].empty()?"P"+std::to_string(j+1):room::lobbyNames[j])+suffix;
            unsigned tag=card[5]?skills::classTag|card[5]:0;
            const auto stats=heroStats(card[1],card[2],skills::registry().identity(card[0]-1,tag));
            std::string hero;
            for(unsigned k=0;k<15;++k){
                unsigned char ch=room::seat()==j+1 && k<s.character.size()?s.character[k]:s.heroNames[j][k];
                if(!ch)break;
                hero+=ch>=32 && ch<127 && ch!='%'?char(ch):'?';
            }
            details[j]=hero.empty()?stats:hero+" - "+stats;
            // Reserve the portrait gutter and keep the class visible on long rows.
            if(width(titles[j])>rowWidth){
                auto name=room::lobbyNames[j];
                while(!name.empty() && width(name+"..."+suffix)>rowWidth)name.pop_back();
                titles[j]=name+"..."+suffix;
            }
            if(width(details[j])>rowWidth){
                while(!hero.empty() && width(hero+"... - "+stats)>rowWidth)hero.pop_back();
                details[j]=hero.empty()?stats:hero+"... - "+stats;
            }
            unsigned name=ld32(rta_layout::portraitNames+4*s.cards[j][2]);
            if(!name)continue;
            unsigned tex=invoke(rta_layout::portraitLookup,{rta_layout::portraitArchive,name});
            if(!tex || tex>0x1fffffc || ld16(tex)!=(rta_layout::pal?80:100) ||
               ld16(tex+2)!=(rta_layout::pal?114:100))continue;
            const unsigned x=portraitX;
            const unsigned y=rowTop+rowPitch*j+(capacity>5?1:0);
            if(!checked){
                checked=true;
                const unsigned archive=invoke(rta_layout::frameArchive,{rta_layout::frameName});
                framed=archive!=0;
                for(unsigned k=0;framed && k<std::size(trim);++k){
                    // Archive names are narrow strings, unlike menu text.
                    const char* name=trim[k].name;
                    unsigned dest=buf;
                    do { st8(dest++,*name); } while(*name++);
                    const unsigned entry=invoke(rta_layout::frameLookup,{archive,buf});
                    const unsigned t=tiles[k]=entry && entry<=0x1fffff8?ld32(entry+4):0;
                    framed=t && t<=0x1fffffc && ld16(t) && ld16(t+2);
                }
            }
            if(framed){
                // The top and bottom tiles contain a second strip halfway
                // down. Cover it with the inset portrait on the next layer.
                for(unsigned k=0;k<std::size(trim);++k){
                    const auto& part=trim[k];
                    const unsigned left=edge(part.dx),top=edge(part.dy);
                    sprite(tiles[k],x+left,y+top,edge(part.dx+part.w)-left,edge(part.dy+part.h)-top,6);
                }
                const unsigned inset=edge(2);
                sprite(tex,x+inset,y+inset,side-2*inset,side-2*inset,7);
            }else if(capacity>5){
                sprite(tex,x,y,side,side,7);
            }else{
                panel(x+1,y+4,32,26);
                sprite(tex,x+4,y+4,26,26,7);
            }
            portrait[j]=true;
        }
        // Seat one hosts even before choosing a hero. Reserve a separate
        // gutter so the crown never covers the portrait or character name.
        if(players){
            const unsigned top=rowTop+side/2-5;
            auto bar=[&](unsigned x,unsigned y,unsigned w,unsigned h,unsigned color){
                invoke(rta_layout::pal?0x17c118u:0x17bd30u,{31+x,top+y,31+x+w,top+y+h,6,color});
            };
            bar(2,10,12,1,0x80418fc4);
            bar(2,7,12,2,0x805cd9ff);
            for(unsigned i=0;i<6;++i){
                bar(i/3,i+1,2+i/2,1,0x804ebdec);
                bar(14-i/3-i/2,i+1,2+i/2,1,0x804ebdec);
                bar(7-i/2,i,2+i,1,0x805cd9ff);
            }
            bar(1,6,14,1,0x804ebdec);
        }
        // The game walks each ordering bucket in reverse submission order.
        const unsigned panelHeight=capacity>=5?282:252;
        panel(19,128,356,panelHeight);panel(387,128,234,panelHeight);
        unsigned font=caller.r[9].w[0];
        constexpr unsigned gold=0x804ba3d6, ivory=0x80cde1ee, muted=0x808f9b9c, green=0x8077d794;
        invoke(rta_layout::lobbyFont,{font,7,ivory,~0u});
        auto text=[&](unsigned x,unsigned y,unsigned color,const std::string &str,bool left=false){
            sandbox.writeText(buf,str.substr(0,90).c_str());
            invoke(rta_layout::lobbyColor,{color,~0u,0});
            if(!left)invoke(rta_layout::centerText,{x,y,buf,1000000});
            else{
                if(rta_layout::pal){x=x*512/640;y=y*256/224;}
                const bool previous=scene::run.leftAligned;
                scene::run.leftAligned=true;
                invoke(rta_layout::pal?0x181528u:0x180f80u,{x,y,buf,1000000});
                scene::run.leftAligned=previous;
            }
        };
        text(197,142,gold,"Lobby Info");
        text(504,142,gold,"Lobby Options");
        invoke(rta_layout::lobbyFlush,{});
        font=ld32(rta_layout::fonts+4); // Import browser body font.
        invoke(rta_layout::lobbyFont,{font,7,ivory,~0u});
        if(s.soloStart==2){
            text(504,164,gold,"No server reply");
            text(504,181,ivory,"Solo closes room");
        }
        // The original bitmap font needs 198 menu units for Adventurous.
        constexpr unsigned infoLeft=34,infoRight=162;
        const bool hd=visual::flags()&visual::scalable;
        text(infoLeft,169,ivory,(hd?"Room Code: ":"Code: ")+std::to_string(room::code()),true);
        text(infoLeft,189,ivory,"Players: "+std::to_string(players)+"/"+std::to_string(capacity),true);
        text(infoRight,169,ivory,std::string("Mode: ")+lobbyModes[s.mode],true);
        unsigned difficulty=s.mode==0 && room::seat()==1?1+s.newDifficulty:s.cards[0][4];
        if(s.con && !campaign::kelethin.checkpoints)
            text(infoRight,189,gold,"CON - No Saves",true);
        else if(s.mode<=1 && difficulty && difficulty<=4)
            text(infoRight,189,ivory,std::string("Difficulty: ")+levels[difficulty-1],true);
        else if(s.mode==3 && players<2)
            text(infoRight,189,gold,"Waiting for P2",true);
        for(unsigned j=0;j<capacity;++j){
            // Body text is positioned by its top, portraits by the row centre.
            const unsigned y=rowTop+rowPitch*j+(capacity>5?rowPitch/2:side/2)-13;
            if(j>=players){text(197,y,muted,"Open");continue;}
            const auto &card=s.cards[j];
            std::string name=room::lobbyNames[j].empty()?"P"+std::to_string(j+1):room::lobbyNames[j];
            if(selected(j)){
                auto seatLine=[&](unsigned row,unsigned color,const std::string& line){
                    text(portrait[j]?textX:197,row,color,line,portrait[j]);
                };
                if(capacity>5){seatLine(y,green,details[j]);continue;}
                seatLine(y-8,green,titles[j]);
                seatLine(y+8,ivory,details[j]);
                continue;
            }
            std::string state=card[3]?"Creating Character":"Waiting";
            auto line=name+" - "+state;
            sandbox.writeText(buf,line.c_str());
            if(invoke(rta_layout::lobbyMeasure,{font,buf,1000000})>328){
                text(197,y-8,ivory,name);
                text(197,y+8,ivory,state);
            }else text(197,y,ivory,line);
        }
        invoke(rta_layout::lobbyFlush,{});
        invoke(rta_layout::lobbyFont,{caller.r[9].w[0],7,ivory,~0u});
        pointer::begin(gameType,pointerPage(gameType));
        pointer::drawing.selected=int(selection);
        for(unsigned j=0;j<count;++j){
            unsigned y=s.soloStart==2 && count>=6 ? 202+22*j :
                261+(panelHeight-252)/2+26*j-13*(count-1);
            bool disabled=j==0 && room::seat()==1 && !s.ready();
            if(!disabled && !s.locked && !s.committed)
                pointer::drawing.lobbyRow(j,y);
            text(504,y,disabled?muted:j==selection?gold:ivory,
                 j==selection?"> "+labels[j]+" <":labels[j]);
        }
        invoke(rta_layout::lobbyFlush,{});
        pointer::publish(frames_run());
        return true;
    }
    void roomMenu(unsigned input){
        table=gameType;pad=input;count=0;
        if(screen==lobby){
            // Keep the original Internet Game records, order and localized labels.
            row(-1);row(-1);
            row(-1,"Direct LAN");
            row(-1,"Back");
        }else if(screen==difficultyPicker){
            for(unsigned j=1;j<=difficultyCount;++j)row(-1,levels[j]);
            row(-1,"Back");
        }else if(screen==campaignPicker){
            row(-1,room::joined()>4 && !*env("RTA_NATIVE_PARTY")?"Norrath (4 players max)":
                room::lobbyState.conProtocol()?campaign::kelethin.checkpointLabel():campaignLabel(0));
            row(-1,campaignLabel(1));row(-1,"Back");
        }else if(screen==modePicker){
            for(unsigned j=0;j<4;++j)row(-1,std::string(lobbyModes[j])+
                (j>=2 && room::joined()>4?" (4 players max)":""));
            row(-1,"Back");
        }else if(screen==heroPicker){
            for(const auto &hero:heroes.choices)row(-1,hero.label);
            row(-1,"Back");
        }else if(screen==invalidWorld){
            row(-1,"Campaign unavailable");
            row(-1,"Back");
        }else if(screen==trustHost){
            row(-1,"Receive host save and scripts?");
            row(-1,"Trust Host and Join");
            row(-1,"Cancel");
        }else if(screen==lan){
            row(-1,"Host LAN Game");row(-1,"Join LAN Game");row(-1,"Back");
        }else if(screen==configure){
            row(-1,"Room service not set");
            row(-1,"Set rooms.url.txt and restart");
            row(-1,"Back");
        }else if(screen==codeEntry){
            readCode();
            row(-1,"Join "+digits());
            for(unsigned i=0;i<2;++i)row(-1,"Digits "+std::to_string(i*2+1)+"-"+std::to_string(i*2+2)+"   < "+digits().substr(i*2,2)+" >");
            row(-1,"Type code or Ctrl V");
            row(-1,"Back");
        }else if(screen==waitingRoom){
            auto phase=room::phase();
            if(phase==room::transferring)row(-1,room::campaignProgress()
                ? "Campaign "+std::to_string(room::campaignProgress())+"%" : "Transferring campaign...");
            else if(phase==room::checkingStart)row(-1,"Checking campaign...");
            else if(phase==room::failed)row(-1,room::lobbyState.conStatus==11?"CON session ended":
                room::lobbyState.conStatus==12?"Check CON disc, save or room":
                room::gameplayMismatch?"Gameplay or content mismatch":room::editionMismatch?"Different game edition":"Room unavailable");
            else if(phase==room::connecting)row(-1,"Connecting...");
            else if(room::lobbyState.active){
                auto &s=room::lobbyState;
                if(room::seat()==1)row(-1,s.locked || s.committed?"Starting...":
                    s.soloStart==2?"Start Solo (Offline)":s.soloStart==1?"Starting online...":"Start Game");
                row(-1,badHero?"Retry Import":"Import Character");
                row(-1,"Create Character");
                if(room::seat()==1)row(-1,"Select Mode");
                if(room::seat()==1 && s.mode==0)row(-1,"Select Difficulty");
                if(room::seat()==1 && s.mode<=1 && s.maxPlayers)
                    row(limitRow,"Max Players: "+std::to_string(s.maxPlayers));
                if(room::seat()!=1 && s.con && s.con!=s.conProtocol())
                    row(-1,s.conProtocol()?"Incompatible CON build":
                        *env("RTA_CON_PROFILE")?"Rebuild CON in launcher":"Build CON in launcher");
                if(room::code())row(copyRow,"Copy Room Code");
                row(-1,"Leave Room");
                return prepareRoomMenu();
            }else{
                row(-1,phase==room::approve?"Start Game":"Waiting for players");
                row(-1,"Room "+std::to_string(room::code()));
                for(unsigned i=1;i<=room::size();++i)
                    row(-1,"P"+std::to_string(i)+"  "+(i>room::joined()?"Open":
                        (room::lobbyNames[i-1].empty()?"Player":room::lobbyNames[i-1])+
                        (i==room::seat()?" (You)":i==1?" (Host)":"")));
            }
            row(-1,"Cancel");
        }else if(screen==addressEntry){
            if(unsigned value=room::pastedIP.exchange(0)){
                for(int j=0;j<4;++j)ip[j]=(value>>(24-8*j))&255;
                selection=0;
            }
            row(-1,"Connect to "+addressText());
            for(int i=0;i<4;++i)row(-1,"Address part "+std::to_string(i+1)+"   < "+std::to_string(ip[i])+" >");
            row(-1,"Ctrl V to paste IP");
            row(-1,"Back");
        }else{
            switch(room::phase()){
            case room::waiting:
                row(-1,"Waiting for Player 2");
                row(-1,room::address().empty()?"Share your LAN IP":room::address());break;
            case room::approve:row(-1,"Accept "+room::address()+"?");break;
            case room::failed:row(-1,"Connection failed");break;
            default:row(-1,"Connecting to host");break;
            }
            row(-1,"Cancel");
        }
        prepareRoomMenu();
    }
    void prepareRoomMenu(){
        if(selection>=count)selection=0;
        for(unsigned i=0;i<4*(count+1);++i)backup[i]=ld32(table+4*i);
        for(unsigned i=0;i<count;++i)
            for(unsigned j=0;j<4;++j)st32(table+16*i+4*j,backup[j]);
        if(screen==lobby){
            for(unsigned i=0;i<8;++i)st32(table+4*i,ld32(rta_layout::difficulty+4*i));
        }
        st32(table+16*count,0);
        st32(table+16*count+4,selection*257);
    }
    unsigned roomInput(unsigned i){
        const unsigned buttons=ld32(pad+12), repeat=ld32(pad+16);
        const bool yes=buttons&ld32(rta_layout::yes), back=buttons&ld32(rta_layout::back);
        st32(pad+12,0);st32(pad+16,0);
        selection=i<count?i:0;
        auto show=[&](Screen next){
            if(editing && typed.size()<4)invite=0;
            pickingCampaign=false;
            screen=next;selection=next==trustHost?2:0;
            room::enteringAddress=next==addressEntry;
            room::codeKeys.clear();
            editing=submitCode=false;
            room::enteringCode=next==codeEntry;
        };
        auto &s=room::lobbyState;
        bool cancel=back || (yes && i+1==count);
        if(*env("RTA_TEST_WORLD_PROBE") && s.active && buttons)
            std::fprintf(stderr,"[room] world probe screen=%u row=%u frame=%u yes=%d mode=%u\n",
                         unsigned(screen),unsigned(i),unsigned(frames_run()),int(yes),requestedMode);
        if(s.active && !s.locked && !s.committed && room::phase()!=room::failed){
            if(screen==modePicker || screen==campaignPicker || screen==difficultyPicker || screen==heroPicker || screen==invalidWorld){
                if(!pickingCampaign){
                    room::poll();
                    if(room::phase()==room::failed){show(waitingRoom);return 0;}
                }
                if(screen==campaignPicker){
                    if(cancel){show(modePicker);selection=requestedMode;}
                    else if(yes && i==0 && (room::joined()<=4 || *env("RTA_NATIVE_PARTY"))){
                        if(requestedMode==1 && s.conProtocol() &&
                           ((campaign::kelethin.checkpoints && std::string_view(env("RTA_READONLY"))!="1") ||
                            (*env("RTA_NATIVE_PARTY") && *env("RTA_LOBBY_LIBRARY")))){
                            openWorldPicker(true);
                        }else if(!requestedMode && s.conProtocol() && (*env("RTA_NATIVE_PARTY") || std::string_view(env("RTA_READONLY"))!="1")){
                            s.mode=0;s.con=s.conProtocol();
                            room::campaign.clear();show(waitingRoom);
                        }else campaignNotice=true;
                    }
                    else if(yes && i==1){
                        if(requestedMode==1){
                            openWorldPicker(false);
                        }else{
                            s.con=0;s.mode=0;room::campaign.clear();show(waitingRoom);
                        }
                    }
                }
                else if(cancel)show(waitingRoom);
                else if(yes && screen==difficultyPicker && i<difficultyCount){
                    s.newDifficulty=i+1;show(waitingRoom);
                }
                else if(yes && screen==modePicker && i<4 && (i<2 || room::joined()<=4)){
                    if(i<2){
                        requestedMode=i;campaignNotice=false;show(campaignPicker);selection=1;
                    }else{
                        // A host can advertise competitive play before anyone joins.
                        // Lobby::ready and the relay enforce the minimum at start.
                        s.con=0;s.mode=i;room::campaign.clear();show(waitingRoom);
                        std::fprintf(stderr,"[room] lobby selected mode %u players %u\n",s.mode,room::joined());
                    }
                }else if(yes && screen==heroPicker){
                    if(i<heroes.choices.size()){
                        badHero=!s.select(heroes.choices[i].record);
                        show(waitingRoom);
                    }
                }
                return 0;
            }
            if(screen==waitingRoom && yes && !cancel && i<count && ids[i]==copyRow){
                room::copyRoomCode=room::code();
                return 0;
            }
            if(screen==waitingRoom && room::seat()==1 && s.mode<=1 && s.maxPlayers &&
               i<count && ids[i]==limitRow && !cancel && (yes || (repeat&0xc0a000))){
                const unsigned low=std::max(2u,unsigned(room::joined()));
                const unsigned limit=s.requestLimit?s.requestLimit:s.maxPlayers;
                s.requestLimit=(repeat&0x408000)?(limit<=low?8:limit-1):(limit>=8?low:limit+1);
            }
            if(screen==waitingRoom && yes && !cancel && count>=3){
                unsigned action=i+(room::seat()==1?0:1);
                if(action==3 && room::seat()==1){show(modePicker);return 0;}
                if(action==4 && room::seat()==1 && s.mode==0){
                    difficultyCount=s.unlocked();
                    show(difficultyPicker);selection=s.newDifficulty-1;return 0;
                }
                if(action==1 || action==2){
                    selection=0;
                    s.character.clear();
                    if(action==1){
                        room::stage(false);
                        badHero=room::phase()==room::failed || !s.openImport();
                    }else badHero=!s.create();
                    return 0;
                }
            }
        }
        if(room::phase()!=room::playing && room::phase()!=room::aligning && cancel &&
           (!s.locked || screen==trustHost || room::phase()==room::failed)){
            const bool leave=screen==lobby;
            heroes.choices.clear();badHero=false;
            room::close();show(leave?normal:lobby);
            // The disc owns the transition from game type back to the title.
            if(leave)st32(pad+12,ld32(rta_layout::back));
        }else if(screen==lobby && yes){
            if(i==2)show(lan);
            else if(!std::getenv("RTA_ROOM_CONFIGURED"))show(configure);
            else {
                if(!i && !invite){
                    if(const char* initial=std::getenv("RTA_ROOM_CODE")){
                        unsigned num=0;char extra;
                        if(std::sscanf(initial,"%8u %c",&num,&extra)==1 && room::validCode(num))invite=num;
                    }
                }
                if(i==0)show(codeEntry);
                else{room::openRoom(4,0,enhanced());show(waitingRoom);}
            }
        }else if(screen==trustHost && yes && i==1 && room::phase()==room::needTrust){
            room::campaign.assign(RtaParty::size,0);
            show(waitingRoom);
        }else if(screen==codeEntry){
            const bool enter=submitCode;submitCode=false;
            if((enter || (i==0 && yes)) && room::validCode(invite) && (!editing || typed.size()==4)){
                room::openRoom(enhanced()?4:0,invite,enhanced());show(waitingRoom);
            }
            else if(i>=1 && i<=2){
                if(invite>9999)invite=0;
                unsigned factor[]={100,1};
                unsigned f=factor[i-1],old=(invite/f)%100;
                unsigned step=(repeat&0x802000)?1:(repeat&0x408000)?99:0;
                if(step)editing=false;
                invite=invite-old*f+((old+step)%100)*f;
                if(yes)selection=i%2;
            }
        }else if(screen==lan && yes){
            if(i==0){room::host();show(session);}
            else show(addressEntry);
        }else if(screen==addressEntry){
            if(i==0 && yes){room::join(addressText());show(session);}
            else if(i>=1 && i<=4){
                int step=(repeat&0x802000)?1:(repeat&0x408000)?-1:0;
                ip[i-1]=(ip[i-1]+step+256)%256;
                if(yes)selection=i%2;
            }
        }else if(screen==session || screen==waitingRoom){
            auto before=room::phase();

            if(before!=room::failed && before!=room::staging)room::poll();
            if(s.active)room::stage(yes && i==0 && before==room::approve && room::phase()==before && s.ready());
            if(room::phase()==room::needTrust && room::campaign.empty()){
                if(confirmCampaign)show(trustHost);
                else room::campaign.assign(RtaParty::size,0);
            }
            if(!s.active && before==room::approve && yes && i==0)room::acceptGuest();
            if(room::phase()==room::playing){
                // Host writes must target the selected Universal run even if
                // the card previously showed another world or an import preview.
                // The transfer strips the host party from the world. Check the
                // immutable generation and index, not the sanitized wire data.
                std::string generation;
                std::vector<std::string> listing;
                if(s.active && room::seat()==1 && s.mode==1 && !hostVersion.empty() &&
                   (*env("RTA_NATIVE_PARTY") && std::string_view(env("RTA_READONLY"))=="1"
                      ? !read_worlds(listing,generation) || generation!=hostVersion || hostWorld>=listing.size()
                      : !mount_world(hostWorld,s.con!=0,false,hostVersion))){
                    std::fprintf(stderr,"[room] host world changed before launch\n");
                    room::close();show(invalidWorld);return 0;
                }
                hostVersion.clear();
                if(s.active && s.con){
                    selectCampaign(true,true);
                    std::fprintf(stderr,"[room] native CON selected P%u edition %s protocol %u\n",room::seat(),env("RTA_CON_PROFILE"),s.con);
                }
                st32(rta_layout::count,room::size());st32(rta_layout::state,4);
                st32(rta_layout::menu,rta_layout::nextMenu);st32(rta_layout::cursor,0);
                heroes.choices.clear();badHero=false;show(normal);
            }
        }
        return 0;
    }
    static void selectCampaign(bool con,bool online=false){
        if(campaign::kelethin.onlineSimulation.exchange(con && online)!=(con && online))
            campaign::kelethin.clearDefeats();
        if(campaign::kelethin.selected.load()==con)return;
        // Native CON rooms and isolated quest trips borrow the host's reserved quest rows.
        // Unknown item names otherwise resolve to row zero (shortbow).
        // shell, bloodvine and cellkey already have their own host rows.
        auto& trips=campaign::kelethin.trips;
        if(!campaign::kelethin.rooms.empty() || (!trips.empty() && trips.front().name.starts_with("quest_"))){
            constexpr unsigned defs=rta_layout::pal?0x3f8f50:0x3f7650;
            constexpr const char* stock[]={"bloodstonewar","bloodstoneinn","bloodstoneisl",
                "bloodstonewat","bloodstonetor","bloodstonedis","bloodstoneval",
                "bloodstonefir","bloodstonesto","bloodstonenit","bloodstonefay"};
            constexpr const char* keys[]={"kitten","raftpart","trinketpart","elfdraught",
                "mistruby","exchanger","battleplans","horn","heart","godpart","godpart2"};
            static_assert(sizeof(stock)==sizeof(keys));
            bool valid=true;
            for(unsigned i=0;i<sizeof(keys)/sizeof(*keys);++i){
                unsigned row=defs+(593+i)*64,p=ld32(row);
                if(p<0x500000 || p>0x550000 || ld8(row+29)!=2){valid=false;break;}
                auto from=con?stock[i]:keys[i];
                for(unsigned j=0;j<=std::strlen(from);++j)
                    if(ld8(p+j)!=unsigned(from[j]))valid=false;
            }
            if(valid){
                for(unsigned i=0;i<sizeof(keys)/sizeof(*keys);++i){
                    unsigned p=ld32(defs+(593+i)*64);
                    auto to=con?keys[i]:stock[i];
                    for(unsigned j=0;j<=std::strlen(to);++j)st8(p+j,to[j]);
                }
                std::fprintf(stderr,"[campaign] quest inventory=%s\n",con?"con":"rta");
            }else std::fprintf(stderr,"[campaign] unexpected quest definitions\n");
        }
        // The fay1 archive slot normally belongs to a late RTA zone.
        // Use the opening campaign difficulty in Lesser Faydark only.
        constexpr unsigned tier=rta_layout::pal?0x4f9924:0x4f8024;
        constexpr unsigned name=rta_layout::pal?0x53fec8:0x53d9b8;
        if(ld32(tier-4)==name && ld32(name)==0x31796166 &&
           ld32(tier)==(con?0x21fu:0x202u)){
            st32(tier,con?0x202u:0x21fu);
            std::fprintf(stderr,"[campaign] fay1 tier=%u\n",ld32(tier)&255);
        }
        // Goblin caves use three independent Reborn area slots. Check the
        // native name and stock difficulty before touching either region.
        for(unsigned i=0;i<3;++i){
            auto& cave=campaign::kelethin.caves[i];
            if(!cave.key)continue;
            constexpr int delta[]={-0xc00,-0xbd0,0x120};
            constexpr unsigned stock[]={0x205,0x206,0x222};
            unsigned at=tier+delta[i], p=ld32(at-4);
            const unsigned level=campaign::kelethin.rooms.empty()?0x203u+i:0x203u;
            if(p>0x530000 && p<0x550000 && ld32(p)==unsigned(cave.key) &&
               ld32(p+4)==unsigned(cave.key>>32) && ld32(at)==(con?stock[i]:level)){
                st32(at,con?level:stock[i]);
                std::fprintf(stderr,"[campaign] %s tier=%u\n",cave.slot.c_str(),ld32(at)&255);
            }
        }
        // Match each host slot and its original tier before applying the
        // CON difficulty. Presentation rooms and generated lower floors
        // inherit their destination or parent tier where no donor row exists.
        if(!campaign::kelethin.rooms.empty()){
            struct Zone { int row; unsigned stock, level; const char* slot; };
            static constexpr Zone zones[]={
                {1,31,4,"fay2"},{-65,4,5,"innovat1"},{-62,6,6,"innovat2"},
                {-66,3,6,"boar1"},{-16,24,6,"fire4"},{2,31,6,"fay3"},
                {-19,21,7,"fire1"},{-18,22,7,"fire2"},{-15,24,7,"fire5"},
                {-17,23,7,"fire3"},{-70,2,7,"drundar"},{-11,25,8,"storm1"},
                {-7,28,8,"storm2"},{-49,11,8,"wat1"},{-25,20,9,"valor"},
                {-32,17,9,"swamp1"},{-31,17,9,"swamp2"},{-6,28,10,"storm3"},
                {-4,27,10,"storm5"},{-30,18,10,"dis2"},{-38,14,11,"tormentb"},
                {-37,15,11,"torment2"},{-50,11,11,"islgoth"},{-56,9,12,"islsm1"},
                {-58,7,12,"islc1"},{-57,8,12,"islc2"},{-53,10,12,"islsm3a"},
                {-51,10,13,"islgnome"},{-48,12,16,"watg2a"},{-47,12,16,"watg2b"},
                {-46,12,16,"watg2c"},{-35,16,13,"tormedal"},{-45,12,13,"wate2a"},
                {-44,12,12,"wate2b"},{-43,12,12,"wate2c"},{-39,13,14,"tormenta"},
                {-36,16,15,"torment3"},{-10,26,15,"storm1a"},{7,34,16,"nit2"},
                {-72,2,16,"strife"},{-73,1,16,"blood1"},{-69,3,17,"drunare"},
                {-9,26,17,"storm1b"},{-34,16,18,"pvptor"},{-33,16,18,"torbonus"},
                {4,32,18,"nit1"},{8,33,18,"nitdung4"},{13,34,18,"bossevil"},
                {-71,3,18,"drunarm"},{11,34,18,"nitbonus"},{14,34,19,"bossgood"},
                {-8,26,20,"storm1c"},{-55,9,18,"islsm2a"},{-23,30,2,"honor"},
                {-20,30,2,"honor2"},{-59,2,3,"innpit"},{-40,12,4,"watbonus"},
                {-3,1,4,"stomedal"},{-22,30,4,"valmedal"},{-1,29,4,"stobonus"}};
            for(const auto& z:zones){
                unsigned at=tier+z.row*48,p=ld32(at-4);
                if(p<0x500000 || p>0x550000 || ld32(at)!=(0x200u+(con?z.stock:z.level)))continue;
                unsigned j=0;
                while(z.slot[j] && ld8(p+j)==unsigned(z.slot[j]))++j;
                if(!z.slot[j] && !ld8(p+j))st32(at,0x200u+(con?z.level:z.stock));
            }
        }
        campaign::kelethin.select(con);
    }
    void begin(unsigned addr,unsigned input){
        localModeInput=false;
        conPausePad=addr==RtaParty::pause && campaign::kelethin.selected.load()?input:0;
        if(addr==title || addr==players || addr==gameType){
            localPicker=0;
            selectCampaign(false);
            campaign::kelethin.clearDefeats();
        }
        int newFull=room::changedFull.exchange(-1), newScale=room::changedScale.exchange(-1);
        if(newFull>=0 || newScale>0){
            if(newFull>=0)full=savedFull=newFull;
            if(newScale>0)scale=savedScale=newScale;
            std::fprintf(stderr,"[rta-display] %d %d %d %d\n",savedMode,savedAspect,savedScale,savedFull);
        }
        room::destinationAddress=rta_layout::destination;
        if((addr==title || (addr==gameType && screen==normal)) && room::saveAccess.network)
            room::saveAccess.leave();
        if(addr==title || addr==players || addr==gameType)sandbox.reset();
        if(addr==gameType){
            if(screen==normal){
                room::close();
                screen=lobby;selection=0;
                std::fprintf(stderr,"[room] Internet Game lobby\n");
            }
            roomMenu(input);
            return;
        }
        if(addr==campaignLevels && input && room::lobbyState.campaignReady()){
            table=addr;pad=input;
            return;
        }
        if(addr==partyModes && (room::lobbyState.committed || !room::campaign.empty())){
            table=addr;pad=input;count=1;
            for(unsigned i=0;i<8;++i)backup[i]=ld32(table+4*i);
            st32(table+16,0);st32(table+20,0);
            auto &s=room::lobbyState;
            labels[0]=!s.committed?"Resume Campaign":s.mode<=1?"Starting...":lobbyModes[s.mode];
            return;
        }
        if(addr==soloModes || addr==partyModes){
            if(localPicker==addr){
                table=addr;pad=input;count=0;
                {
                    row(-1,campaign::kelethin.ready()
                        ?campaign::kelethin.checkpointLabel():campaignLabel(0));
                    row(-1,campaignLabel(1));
                }
                for(unsigned i=0;i<4*(count+1);++i)backup[i]=ld32(addr+4*i);
                for(unsigned i=1;i<count;++i)
                    for(unsigned j=0;j<4;++j)st32(addr+16*i+4*j,backup[j]);
                st32(addr+16*count,0);st32(addr+16*count+4,localRow*257);
            }else if(input){
                localModeInput=true;pad=input;table=addr;
            }
            return;
        }
        if(addr==players){
            // Skip the retired Normal Game / Internet Game page on Back.
            if(input && (ld32(input+12)&ld32(rta_layout::back)))st32(rta_layout::state,1);
            return;
        }
        if(addr==title && (screen!=normal || room::phase()!=room::idle)){
            room::close();pickingCampaign=false;hostVersion.clear();screen=normal;
        }
        if(addr==RtaParty::pause){
            if(room::phase()==room::playing)room::drewPause=true;
            else rta_party.begin(input);
            pauseStats.begin(input);
            return;
        }
        if(addr==title){
            const auto stamp=frames_run()+1;
            room::titleFrame.store(stamp);
            if(!lastTitle || stamp<lastTitle || stamp-lastTitle>5){
                reset_active_world();
                worlds.saveAs=false;
                comfort::playClock.reset();
                worlds.scanTitle();
                awards.open=false;
                achievements::profile.refresh(true);
            }
            lastTitle=stamp;
            if(awards.open && input)awards.input(input);
            // Borrow the alternate title table until draw/input returns.
            // Preserve the disc keys for Load, Options and Credits.
            table=addr;pad=input;count=worlds.resumeVersion.empty()?7:8;
            // Extra rows borrow the first two gameType records. Restore
            // both before the disc dispatches the selected action.
            static_assert(title+7*16==gameType);
            for(unsigned i=0;i<4*(count+1);++i)backup[i]=ld32(table+4*i);
            constexpr unsigned source[]={0,0,1,1,2,3,3,3,4};
            for(unsigned i=0;i<=count;++i){
                unsigned src=source[i+(count==7 && i>=3)];
                for(unsigned j=0;j<4;++j)st32(table+16*i+4*j,backup[4*src+j]);
            }
            return;
        }
        if(addr!=rta_layout::options && addr!=rta_layout::pauseOptions)return;
        auto now=frames_run();
        if(owner!=addr || now<last || now-last>5){page=cursor=0;resetDone=false;rtaAssignment=0;room::editingProfile=false;room::captureChat=false;}
        const char* hint=nullptr;
        last=now;owner=table=addr;pad=input;count=0;
        switch(page){
        case 0:
            for(auto name:{"Audio","Display","Controls","Gameplay","Online","Visual"})row(-1,name);
            if(addr==rta_layout::pauseOptions && localLibrary() && !room::saveAccess.network &&
               room::phase()!=room::playing && !ld8(rta_layout::online))
                row(branchRow,worlds.saveAs?"Next save: New slot":"Next save: Current slot");
            break;
        case 1:
            row(1);row(2);row(7);
            row(muteRow,comfort::mute?"Mute when unfocused: On":"Mute when unfocused: Off");
            break;
        case 2:{
            auto [w,h]=modes[mode];
            row(0);
            row(-1,std::string("Aspect Ratio: ")+ratios[aspect]);
            row(-1,"Resolution: "+std::to_string(w)+" x "+std::to_string(h));
            row(-1,"Internal Resolution: "+std::to_string(scale)+"x"+(int(ps2::video_scale())!=scale?(applied?" (next launch)":" (pending)"):""));
            row(-1,std::string("Display Mode: ")+window_mode::labels[full]);
            if(visual::nativeStartup)
                row(rateRow,std::string("Frame rate: ")+(rates[rateIndex]==-1?"Uncapped":rateIndex?std::to_string(rates[rateIndex])+" FPS":"Original timing")+" (next launch)");
            row(fpsRow,showFps?"FPS Counter: On":"FPS Counter: Off");
            row(-1,applied?"Display Applied":"Apply Display");
            break;
        }
        case 3:
            row(3);
            if(addr==rta_layout::pauseOptions && room::phase()!=room::playing && !ld8(rta_layout::online) && ld32(RtaParty::count)>=1 && ld32(RtaParty::count)<=4){
                unsigned status=rtaAssignment.load();
                row(assignRow,status==assignmentDone?"Controllers assigned":status==assignmentCancelled?"Assignment cancelled":"Assign controllers");
            }
            row(5);row(6);
            row(vibrationRow,"Vibration strength: "+std::to_string(comfort::vibration.load())+"%");
            break;
        case 5:{
            static constexpr const char* combos[]={"Off","Select + A","Select + B","Select + X","Select + Y",
                "Select + LB","Select + RB","Select + LS","Select + RS"};
            row(profileRow,room::editingProfile?"Name: "+draft+"_":"Profile: "+room::profileName);
            row(chatButtonRow,std::string("Chat: ")+combos[room::chatButton.load()]);
            std::lock_guard guard(room::chatLabelLock);
            row(downloadRow,confirmCampaign?"Confirm campaign downloads: On":"Confirm campaign downloads: Off");
            row(chatKeyRow,room::captureChat?"Press key or Esc":"Chat key: "+room::chatLabel.substr(0,16));
            row(timestampRow,comfort::timestamps?"Chat timestamps: On":"Chat timestamps: Off");
            break;
        }
        case 7: case 8: case 9: case 10: case 12: case 13: case 14:{
            const unsigned bits=visual::requested();
            const bool native=visual::nativeStartup;
            auto option=[&](int id,std::string title,const char* help){
                if(cursor==count)hint=help;
                row(id,title);
            };
            auto toggle=[&](unsigned bit,const char* label,const char* help){
                if(count<maxRows)visualFeature[count]=bit;
                option(featureRow,std::string(label)+(bits&bit?": On":": Off"),help);
            };
            if(page==7){
                option(groupRow,"Image and color","Smooth edges and adjust saturation and contrast.");
                option(groupRow,"Lighting and shadows","Adjust lights, shadows, glow and reflections.");
                option(groupRow,"Characters","Change how characters move and look up close.");
                option(groupRow,"Textures and surfaces","Choose texture packs and surface detail.");
                option(groupRow,"Loot and inventory","Choose how to mark dropped items, new equipment and carry weight.");
                if(native)option(groupRow,"Menus and HUD","Adjust interface size, sharpness and artwork.");
                option(qualityRow,bits&visual::economy?"Effects quality: Low":"Effects quality: High",
                       "Low reduces the cost of effects such as reflections and shadows.");
                option(apiRow,visual::apiLabel(),"Choose how the game uses your graphics card. Restart to apply.");
                option(resetRow,resetDone?"Defaults Restored":"Reset all Visual settings",
                       "Restore defaults for all groups in Visual.");
            }else if(page==8){
                toggle(visual::smooth,"Anti-aliasing","Smooth jagged edges on characters and scenery.");
                constexpr const char* levels[]={"Off","+10%","+20%","+30%","+40%","+50%"};
                option(saturationRow,std::string("Color saturation: ")+levels[visual::tone()&7],
                       "Make colors more vivid without changing the HUD.");
                option(contrastRow,std::string("Contrast: ")+levels[visual::tone()>>3],
                       "Increase the difference between light and dark areas.");
                toggle(visual::haze,"Distance haze","Soften distant scenery with a layer of mist.");
            }else if(page==9){
                option(lightRow,bits&visual::dynamic?"Lighting: Dynamic":bits&visual::lighting?"Lighting: Enhanced":"Lighting: Original",
                       "Enhanced changes world lighting. Dynamic adds nearby light sources.");
                option(shadowRow,!(bits&(visual::castShadows|visual::gpuShadows))?"Shadows: Original":
                       !native?"Shadows: Enhanced":visual::shadowQuality.load()==3?"Shadows: High":
                       visual::shadowQuality.load()==1?"Shadows: Low":"Shadows: Medium",
                       "Higher settings show detailed shadows farther from the camera.");
                toggle(visual::occlusion,"Contact shadows","Darken corners and places where objects meet (ambient occlusion).");
                toggle(visual::bloom,"Soft glow","Spread a soft glow around bright lights (bloom).");
                toggle(visual::reflections,"Reflections","Reflect nearby scenery on supported surfaces.");
            }else if(page==10){
                toggle(visual::animation,"Foot and tail movement",
                       "Adjust feet to uneven ground and animate tails on supported characters.");
                if(native)option(geometryRow,std::string("Model smoothing: ")+std::array{"Off","Low","Medium","High"}[visual::geometry.load()],
                       "Round out character outlines in close-ups and dialogue.");
            }else if(page==12){
                option(groundRow,room::groundDetails()?"Ground Item Tooltips: On":"Ground Item Tooltips: Off",
                       "Show item details and equipment comparisons before picking up loot.");
                option(beamRow,room::lootBeams()?"Loot Beams: On":"Loot Beams: Off",
                       "Mark dropped items with beams colored by rarity.");
                option(highlightRow,comfort::highlightGear?"Highlight new gear: On":"Highlight new gear: Off",
                       "Make new gear flash gold until you inspect it in your inventory.");
                option(weightRow,comfort::weightWarning?"Carry weight warning: On":"Carry weight warning: Off",
                       "Show carry weight at 90% capacity. The warning turns red when full.");
                if(native)option(modelsRow,comfort::models3D?"3D inventory items: On":"3D inventory items: Off",
                       "Show item models in your inventory. Select an item to turn it slowly.");
            }else if(page==13){
                toggle(visual::textures,"HD texture packs (restart)","Use installed texture packs for the game world. Restart to apply.");
                if(native){
                    toggle(visual::anisotropic,"Terrain filtering","Keep ground textures sharp at an angle (anisotropic filtering).");
                    toggle(visual::detail,"Surface detail","Use light and shadow to reveal small bumps (normal mapping).");
                    toggle(visual::surfaces,"Material highlights","Give rough and metallic surfaces different highlights (PBR).");
                    toggle(visual::water,"Enhanced water","Add ripples and refraction to supported water surfaces.");
                }
            }else{
                option(interfaceRow,std::string("UI quality: ")+std::array{"Original","Enhanced","HD"}[visual::uiQuality(bits)],
                       "Sharpen text, icons and panels at your display resolution.");
                option(sizeRow,"UI size: "+std::to_string(visual::zoom(bits))+"%",
                       "Resize supported menus and HUD elements.");
                toggle(visual::uiPack,"HD interface textures","Use installed artwork for menus and the HUD.");
            }
            break;
        }
        case 6:{
            assignmentFrame=now;
            unsigned status=rtaAssignment.load();
            if(!status || status==assignmentDone || status==assignmentCancelled){
                page=3;cursor=1;begin(addr,input);return;
            }
            cursor=0;
            row(-1,"Player "+std::to_string(1+((status>>4)&7))+" of "+std::to_string(status&7));
            row(-1,status&assignmentDuplicate?"Device already assigned":"Choose your device");
            row(-1,"A / Cross - Gamepad");
            row(-1,"Enter - Keyboard and mouse");
            row(-1,"B / Circle or Backspace - Cancel");
            break;
        }
        case 4:
            for(int i:{8,9,10,11,12})row(i);
            row(cameraPageRow,"Camera and blocking");
            row(attackRow,comfort::holdAttack?"Hold to attack: On":"Hold to attack: Off");
            break;
        case 11:
            row(speedRow,"Camera sensitivity: "+std::to_string(comfort::sensitivity.load())+"%");
            row(blockRow,comfort::toggleBlock?"Toggle block: On":"Toggle block: Off");
            row(4); // menu_combatCam
            break;
        }
        if(!input){
            visual::menuHint.store(hint);
            visual::menuHintFrame.store(hint?now+1:0);
        }
        if(page && page<6)row(resetRow,resetDone?"Defaults Restored":"Reset to Default");
        // Temporarily project the selected rows into the game's own menu.
        // Restore before the caller processes the original menu index.
        for(unsigned i=0;i<4*(count+1);++i)backup[i]=ld32(table+4*i);
        for(unsigned i=0;i<count;i++){
            unsigned src=ids[i]<0?3:ids[i];
            for(unsigned j=0;j<4;j++){
                unsigned k=4*src+j;
                st32(table+16*i+4*j,k<4*(count+1)?backup[k]:ld32(table+4*k));
            }
        }
        st32(table+16*count,0);
        st32(table+16*count+4,cursor*257);
    }
    void label(unsigned entry,unsigned dest){
        // The local import picker temporarily reuses the pause table.
        if(entry==RtaParty::pause+2*16 && campaign::kelethin.selected.load() && !campaign::kelethin.checkpoints &&
           !(rta_party.active && rta_party.picker)){
            sandbox.writeText(dest,"Load via Main Menu");
            return;
        }
        if(pauseStats.extended && entry==PauseStats::tail){
            sandbox.writeText(dest,"Character Statistics");
            return;
        }
        if(pauseStats.extended && entry==PauseStats::tail+16){
            sandbox.writeText(dest,"Achievements");
            return;
        }
        if(entry==PauseStats::tail+(pauseStats.extended?32:0) && !(rta_party.active && rta_party.picker)){
            sandbox.writeText(dest,"Quit to Main Menu");
            return;
        }
        if(rta_party.active){rta_party.label(entry,dest);return;}
        unsigned i=(entry-table)/16;
        std::string_view text;
        if(table==title){
            if(i==0)text="Modes";
            if(i==1)text="Online Multiplayer";
            if(i==3 && count==8)text="Continue";
            if(i+2==count)text="Achievements";
            if(i+1==count)text="Quit";
        }else if(table && i<count)text=labels[i];
        else if(entry==soloModes || entry==partyModes)text="Campaign";
        else if(entry==soloModes+16 || entry==partyModes+16)text="The Arena - Co-op";
        else if(entry==partyModes+32)text="The Arena - Competitive";
        if(text.empty())return;
        unsigned j=0;
        for(char ch:text)st16(dest+2*j++,ch);
        st16(dest+2*j,0);
    }
    void restore(){
        pauseStats.restore();
        if(rta_party.active){rta_party.restore();return;}
        if(!table)return;
        if(table==title)backup[17]=ld32(title+16*count+4);
        for(unsigned i=0;i<4*(count+1);++i)st32(table+4*i,backup[i]);
        table=0;
    }
    unsigned finish(unsigned index){
        // Pause Load would treat an RTA slot as a Kelethin checkpoint.
        // The import sub-menu borrows this table and must remain selectable.
        if(conPausePad && !campaign::kelethin.checkpoints && index==2 && !(rta_party.active && rta_party.picker)){
            const auto yes=ld32(rta_layout::yes);
            for(auto offset:{12u,16u})st32(conPausePad+offset,ld32(conPausePad+offset)&~yes);
        }
        if(pauseStats.extended)index=pauseStats.finish(index);
        if(rta_party.active)return rta_party.finish(index);
        if(!table)return index;
        if(localModeInput){
            localModeInput=false;
            selectCampaign(false);
            if(index==0 && (ld32(pad+12)&ld32(rta_layout::yes))){
                if(campaign::kelethin.ready())std::fprintf(stderr,"[campaign] picker frame=%llu\n",(unsigned long long)frame_count());
                localPicker=table;localRow=1;campaignNotice=false;
                st32(pad+12,0);st32(pad+16,0);
            }
            table=0;
            return index;
        }
        if(table==localPicker){
            restore();
            localRow=index<count?index:0;
            unsigned press=ld32(pad+12);
            if(press&ld32(rta_layout::back))localPicker=0;
            else if(press&ld32(rta_layout::yes)){
                if(localRow==1 || (localRow==0 && campaign::kelethin.ready())){
                    selectCampaign(localRow==0);
                    if(campaign::kelethin.ready())std::fprintf(stderr,"[campaign] selected=%s\n",localRow?"rta":"con");
                    localPicker=0;
                    return 0;
                }
                campaignNotice=true;
            }
            st32(pad+12,0);st32(pad+16,0);
            return 0;
        }
        if(table==campaignLevels){
            // Let the title complete its normal confirmation and menu cleanup.
            // Choose a valid local row. Lobby::launch installs the agreed value.
            table=0;
            auto &s=room::lobbyState;
            unsigned d=s.mode==1?(unsigned char)room::campaign[0x6c]:s.newDifficulty;
            st32(pad+12,ld32(rta_layout::yes));st32(pad+16,0);
            return d && d<=s.unlocked()?d-1:0;
        }
        if(table==partyModes){
            restore();
            auto &s=room::lobbyState;
            if(pad && s.committed && s.mode<=1){
                st32(pad+12,s.campaignReady()?ld32(rta_layout::yes):0);st32(pad+16,0);
            }
            return s.committed && s.mode>=2?s.mode-1:0;
        }
        if(table==gameType){restore();return roomInput(index);}
        if(table==title){
            restore();
            if(index+2==count){
                if(pad && (ld32(pad+12)&ld32(rta_layout::yes))){
                    st32(pad+12,0);st32(pad+16,0);
                    awards.enter();
                }
                return 0;
            }
            if(index+1==count)--index;
            const bool continuing=count==8 && index==3;
            if(pad && (ld32(pad+12)&ld32(rta_layout::yes))){
                worlds.resume=continuing;
                worlds.opened=false;
            }
            if(count==8 && index>=3)--index;
            if(index==0){
                if(pad && (ld32(pad+12)&ld32(rta_layout::yes))){
                    // Run the normal-game handler with the original confirm.
                    // It resets network state and opens the player-count menu.
                    st32(rta_layout::state,1);
                    st32(rta_layout::menu,gameType);
                }
                return 0;
            }
            if(index<5)return index-1; // Online runs the original New Game transition.

            if(pad && (ld32(pad+12)&ld32(rta_layout::yes))){
                st32(pad+12,ld32(pad+12)&~ld32(rta_layout::yes));
                flush_memory_card();
                halt("window closed");
            }
            return 0;
        }
        restore();
        if(index>=count)index=0;
        cursor=index;
        int id=ids[index];
        if(id!=resetRow)resetDone=false;
        if(!pad)return id<0?0:id;
        unsigned press=ld32(pad+12), repeat=ld32(pad+16);
        unsigned yes=ld32(rta_layout::yes), back=ld32(rta_layout::back);
        unsigned consume=0;
        if(std::getenv("RTA_MENU_LOG") && (press||repeat))
            std::fprintf(stderr,"[options] %x page %u row %u press %x repeat %x yes %x back %x\n",owner,page,index,press,repeat,yes,back);
        if(page==5 && (room::editingProfile || room::captureChat)){
            if(room::editingProfile){cursor=0;editProfile(press,yes,back);}
            else {cursor=2;if(press&back)room::captureChat=false;}
            st32(pad+12,0);st32(pad+16,0);
            return 0;
        }
        if(page==6){
            cursor=0;
            st32(pad+12,0);st32(pad+16,0);
            return 0;
        } else if(id==branchRow && (press&yes)){
            worlds.saveAs=!worlds.saveAs;
            consume=yes;
        } else if(id==assignRow && (press&yes)){
            unsigned players=ld32(RtaParty::count);
            if(players>=1 && players<=4){
                assignmentFrame=frames_run();
                rtaAssignment=players;
                page=6;cursor=0;
            }
            consume=yes;
        } else if(page && (press&back)){
            rtaAssignment=0;
            if(auto group=std::find(std::begin(visualGroups),std::end(visualGroups),page);
               group!=std::end(visualGroups)){
                cursor=unsigned(group-visualGroups);page=7;
            }
            else if(page==11){cursor=5;page=4;}
            else {cursor=page==7?5:page-1;page=0;}
            consume=back;
        } else if(!page && (press&yes)){
            page=index==5?7:index+1;cursor=0;consume=yes;
            if(page==2){
                showFps=fps::enabled().load();rateIndex=savedRate;mode=savedMode;aspect=savedAspect;scale=savedScale;full=savedFull;
                applied=false;
            }
        } else if(page==5 && id==profileRow && (press&yes)){
            draft=room::profileName;room::profileKeys.clear();room::editingProfile=true;consume=yes;
        } else if(id==chatButtonRow && ((press&yes) || (repeat&0xc0a000))){
            room::chatButton=(room::chatButton.load()+((repeat&0x408000)?8:1))%9;
            saveOnline();consume=yes|0xc0a000;
        } else if(id==downloadRow && ((press&yes) || (repeat&0xc0a000))){
            confirmCampaign=!confirmCampaign;saveOnline();consume=yes|0xc0a000;
        } else if(id==chatKeyRow && (press&yes)){
            room::captureChat=true;consume=yes;
        } else if(id==resetRow){
            if(press&yes){resetCategory();consume=yes;}
        } else if(id==groupRow){
            if(press&yes){page=visualGroups[index];cursor=0;consume=yes;}
        } else if(id==apiRow && ((press&yes) || (repeat&0xc0a000))){
            const auto count=visual::apiCount;
            visual::setApi((visual::requestedApi.load()+((repeat&0x408000)?count-1:1))%count);
            consume=yes|0xc0a000;
        } else if(id>=qualityRow && id<=featureRow && ((press&yes) || (repeat&0xc0a000))){
            auto bits=visual::requested();
            if(id==saturationRow || id==contrastRow){
                unsigned shift=id==saturationRow?0:3;
                unsigned levels=visual::tone();
                unsigned next=(((levels>>shift)&7u)+((repeat&0x408000)?5u:1u))%6u;
                levels=(levels&~(7u<<shift))|(next<<shift);
                visual::setTone(levels);
                bits=(bits&~visual::grade)|((levels&7)?unsigned(visual::grade):0u);
            }else if(id==interfaceRow || id==sizeRow){
                const unsigned count=id==sizeRow?6:3;
                const auto level=id==interfaceRow?visual::uiQuality(bits):(bits>>23)&7;
                auto next=(level+((repeat&0x408000)?count-1:1))%count;
                if(id==sizeRow)bits=(bits&~visual::zoomMask)|(next<<23);
                else bits=(bits&~(visual::displayUI|visual::filterMask))|
                    (next?visual::displayUI|(next==2?visual::filterMask:2u<<21):0);
            }else if(id==geometryRow){
                visual::setGeometry((visual::geometry.load()+((repeat&0x408000)?3:1))%4);
            }else if(id==lightRow){
                const unsigned level=bits&visual::dynamic?2:bits&visual::lighting?1:0;
                const unsigned next=(level+((repeat&0x408000)?2:1))%3;
                bits&=~(visual::dynamic|visual::lighting);
                if(next)bits|=next==2?visual::dynamic:visual::lighting;
            }else if(id==shadowRow){
                const auto mask=visual::castShadows|visual::gpuShadows;
                if(visual::nativeStartup){
                    unsigned level=(bits&mask)?visual::shadowQuality.load():0;
                    unsigned next=(level+((repeat&0x408000)?3:1))%4;
                    if(next)visual::setShadowQuality(next);
                    bits=(bits&~mask)|(next?visual::castShadows:0u);
                }else bits=bits&mask?bits&~mask:bits|visual::castShadows;
            }else{
                bits^=id==qualityRow?unsigned(visual::economy):visualFeature[index];
            }
            visual::set(bits);
            consume=yes|0xc0a000;
        } else if(id==cameraPageRow && (press&yes)){
            page=11;cursor=0;consume=yes;
        } else if(adjustLocal(id,press&yes,repeat)){
            consume=yes|0xc0a000;
        } else if(page==2 && id<0){
            int delta=(repeat&0x802000)?1:(repeat&0x408000)?-1:0;
            if(press&yes){consume=yes;delta=1;}
            if(delta){
                applied=false;
                int n=int(modes.size());
                if(index==1)aspect=(aspect+delta+5)%5;
                if(index==2)mode=(mode+delta+n)%n;
                if(index==3)scale=1+(scale-1+delta+4)%4;
                if(index==4)full=window_mode::cycle(full,delta);
                if(id==rateRow)rateIndex=(int(rateIndex)+delta+int(std::size(rates)))%std::size(rates);
                else if(id==fpsRow)showFps=!showFps;
                else if(index>=5 && consume)apply();
            }
        }
        if(consume){
            st32(pad+12,press&~consume);st32(pad+16,repeat&~consume);
        }
        return id<0?0:id;
    }
};
inline thread_local RtaOptions rta_options;
inline const auto registerButtonIcons = syncButtonIcons = +[]{
    rta_options.syncGlyphs();
};
inline const auto registerSceneSnapshot = snapshotScene = +[]{
    if(scene::target && frame_count()==std::uint64_t(scene::target)+1)
        scene::scene.save(rta_layout::playerRecords,rta_layout::edition);
    if(bridge::enabled() || scene::target)scene::snapshot(rta_layout::playerRecords,rta_layout::edition);
};
}
