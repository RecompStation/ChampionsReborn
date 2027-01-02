#pragma once
#include "ps2/system.hpp"
#include "ps2/rta_pointer.hpp"
#include "ps2/rta_keys.hpp"
#include "ps2/rta_room.hpp"
#include <algorithm>
#include "ps2/rta_seats.hpp"
#include <utility>
#include "ps2/generated.hpp"
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>

namespace ps2 {
bool read_import_roster(std::vector<std::string>& rows);
bool read_import_browser(std::vector<std::string>& rows,std::string& version);
bool delete_character(const std::string& version,const std::string& hero);
bool read_lobby_world(std::string& world,unsigned index,bool con,const std::string& version);

struct ImportList {
    static constexpr char typeLabel[]="CR";
    static constexpr unsigned visible=13;
    static void publish(unsigned table,unsigned first,unsigned n,unsigned current){
        pointer::begin(table,first);
        pointer::drawing.importRows(first,n,current);
        pointer::publish(frames_run());
    }
    static int hover(unsigned table,unsigned first){
        return pointer::takeHover(frames_run(),table,first,pointer::Screen::imports);
    }
};

// Work on a transient serialized level, never on live actor pointers.
struct RtaParty {
    static constexpr unsigned pause = rta_layout::pause, count = rta_layout::count, owner = rta_layout::owner;
    static constexpr unsigned image = rta_layout::image, first = 0x320, stride = 0x4c3e, size = 0x4bc78;
    struct Choice {
        std::string label, record;
        unsigned slot=~0u;
    };
    std::vector<Choice> choices;
    unsigned original[40]{}, pad = 0, player = 0, members = 0, cursor = 0, start = 0;
    unsigned long long last = 0;
    bool active = false, picker = false, pending = false, serializing = false;
    std::string record;
    static std::string characterName(const std::string& r) {
        std::string name;
        for (unsigned k = 0; k < 15 && k < r.size() && r[k]; ++k)
            name += r[k] >= 32 && r[k] < 127 && r[k] != '%' ? r[k] : '?';
        return name;
    }
    void scan(int campaignSlot=-1) {
        choices.clear();
        if (player) {
            choices.push_back({"Drop out P" + std::to_string(player + 1) + " without saving?", {}});
            return;
        }
        const char *root = std::getenv("RTA_SAVES");
        if (!root || !*root)
            return;
        auto path = std::filesystem::u8path(root);
        // Read only the current generation published by scripts/rta_saves.py.
        std::string version;
        if (!(std::ifstream(path / "current") >> version) || version.size() != 19 ||
            version.find_first_not_of("0123456789") != std::string::npos)
            return;
        path /= version;
        // Match rta_saves.py for the import browser and save detail panel.
        std::error_code ec;
        if(std::filesystem::exists(path / "format",ec)){
            std::ifstream marker(path / "format",std::ios::binary);
            if(marker.get()!='1' || marker.get()!=std::char_traits<char>::eof() || marker.bad())return;
        }else if(ec)return;
        std::ifstream manifest(path / "index.json");
        std::string line;
        unsigned index = 0;
        while (std::getline(manifest, line) && index < 1000) {
            if (line.find("\"folder\"") != std::string::npos || line.find("\"file\"") != std::string::npos)
                ++index;
            unsigned slot;
            // Universal generations use one canonical manifest for both discs.
            if (!index || (std::sscanf(line.c_str(), rta_layout::slotPattern, &slot) != 1 &&
                !(std::getenv("RTA_LIBRARY_GAME") &&
                  std::sscanf(line.c_str(), " \"/BASLUS-20973/BASLUS-20973_slot%u", &slot)==1)) ||
                slot >= 5 || (campaignSlot>=0 && slot!=unsigned(campaignSlot)))
                continue;
            char file[16];
            std::snprintf(file, sizeof(file), "%03u.sav", index - 1);
            std::ifstream in(path / file, std::ios::binary);
            std::string data(size, 0);
            if (!in.read(data.data(), size) || in.peek() != EOF)
                continue;
            auto word = [&](unsigned i) {
                return unsigned((unsigned char)data[i]) + 256u * (unsigned char)data[i + 1];
            };
            unsigned n = word(0x6a);
            if (word(0x68) != stride - 14 || n < 1 || n > 4 || word(first - 4) != n || word(first - 2))
                continue;
            if (campaignSlot>=0) {
                if (room::validCampaign(data)) choices.push_back({{},std::move(data)});
                return;
            }
            for (unsigned j = 0; j < n; ++j) {
                auto r = data.substr(first + stride * j + 14, stride - 14);
                const auto name = characterName(r);
                if (!name.empty())
                    choices.push_back(
                        {"Slot " + std::to_string(slot + 1) + "  P" + std::to_string(j + 1) + "  " + name,
                         std::move(r),slot});
            }
        }
    }
    void scanImports(){
        std::vector<std::string> roster;
        if(player || !read_import_roster(roster)){
            scan();
            return;
        }
        choices.clear();
        for(auto& hero:roster){
            auto level=(unsigned char)hero[89];
            choices.push_back({characterName(hero)+" L"+std::to_string(level ? level : (unsigned char)hero[88]),std::move(hero)});
        }
    }
    bool allowed() {
        return !ld8(rta_layout::online) && members >= 1 && members <= 4 && player < members &&
               (player || members < 4) && ld32(count) == members && ld32(owner) == player &&
               ld32(rta_layout::browser) == 0xffffffff && !ld32(rta_layout::busy) && !ld32(rta_layout::saving);
    }
    unsigned importIndex=0;
    unsigned rows() { return unsigned(std::min<size_t>(6, choices.size() - start)); }
    void begin(unsigned input) {
        auto now = frames_run();
        if (now < last || now - last > 5 || player != ld32(owner) || members != ld32(count))
            picker = false;
        last = now;
        player = ld32(owner);
        members = ld32(count);
        if (!allowed() || ld32(pause + 108) != 1) {
            picker = false;
            return;
        }
        active = true;
        pad = input;
        for (unsigned i = 0; i < 40; ++i)
            original[i] = ld32(pause + 4 * i);
        // Borrow the hidden network kick row only in local play.
        if (!picker) {
            st32(pause + 96, original[20]);
            st32(pause + 100, 0);
            st32(pause + 108, 0);
        } else {
            if(!player && input && !choices.empty()){
                int hit=ImportList::hover(pause,start);
                unsigned move=ld32(input+12)|ld32(input+16),n=unsigned(choices.size());
                if(hit>=0 && unsigned(hit)<n)importIndex=unsigned(hit);
                else if(move&0x1001000)importIndex=(importIndex+n-1)%n;
                else if(move&0x2004000)importIndex=(importIndex+1)%n;
                if(importIndex<start)start=importIndex;
                if(importIndex>=start+ImportList::visible)start=importIndex+1-ImportList::visible;
            }
            unsigned n = player?rows() + 1 + (choices.size() > 6):1;
            for (unsigned i = 0; i < n; ++i) {
                st32(pause + 16 * i, original[0]);
                for (unsigned j = 1; j < 4; ++j)
                    st32(pause + 16 * i + 4 * j, 0);
            }
            st32(pause + 16 * n, 0);
            st32(pause + 16 * n + 4, cursor * 257);
        }
    }
    void label(unsigned entry, unsigned dest) {
        unsigned i = (entry - pause) / 16;
        std::string text;
        if (!picker) {
            if (i != 6)
                return;
            text = player ? "Drop out" : "Import character";
        } else if (!i)
            text = choices.empty() ? "No saved characters - Back" : "Back";
        else if (i <= rows())
            text = choices[start + i - 1].label;
        else
            text = "More characters";
        for (char ch : text) {
            st16(dest, ch);
            dest += 2;
        }
        st16(dest, 0);
    }
    void restore() {
        if (!active)
            return;
        if (!picker)
            original[37] = ld32(pause + 148);
        for (unsigned i = 0; i < 40; ++i)
            st32(pause + 4 * i, original[i]);
        active = false;
    }
    unsigned finish(unsigned i) {
        restore();
        unsigned press = ld32(pad + 12), yes = ld32(rta_layout::yes), back = ld32(rta_layout::back);
        if (!picker && (i != 6 || !(press & yes)))
            return i;
        if(picker && !player){
            if(press&back)picker=false;
            else if((press&yes) && importIndex<choices.size() && allowed()){
                record=choices[importIndex].record;
                picker=false;
                pending=true;
                return 2;
            }
            for(auto off:{12,16})st32(pad+off,ld32(pad+off)&~(yes|back));
            return 0;
        }
        if (picker && i > rows() + (choices.size() > 6))
            i = 0;
        if (picker)
            cursor = i;
        if (picker && ((press & back) || (!i && (press & yes))))
            picker = false;
        else if (press & yes) {
            if (!picker) {
                scanImports();
                start = cursor = importIndex = 0;
                picker = true;
            } else if (i > rows()) {
                start += rows();
                if (start >= choices.size())
                    start = 0;
                cursor = 0;
            } else if (i && allowed()) {
                record = choices[start + i - 1].record;
                picker = false;
                pending = true;
                return 2; // normal pause Load Game transition
            }
        }
        for (auto off : {12, 16})
            st32(pad + off, ld32(pad + off) & ~(yes | back));
        return 0;
    }
    void prepareLoad() {
        if (!pending)
            return;
        if (ld32(rta_layout::browser) != 4) {
            pending = false;
            return;
        }
        // Skip the slot browser and disk read, keeping the normal reload fade.
        st32(rta_layout::loaded, 1);
        st32(rta_layout::reload, 1);
        st32(rta_layout::loadState, 16);
    }
    bool change() {
        pending = serializing = false;
        if (ld8(rta_layout::online) || !members || members > 4 || ld32(image + first - 4) != members ||
            ld16(image + 0x68) != stride - 14 || ld16(image + 0x6a) != members || members != ld32(count) ||
            player >= members || (!player && (members >= 4 || record.size() != stride - 14)))
            return false;
        auto base = image + first;
        if (player) {
            for (unsigned j = player; j + 1 < members; ++j)
                for (unsigned k = 0; k < stride; ++k)
                    st8(base + j * stride + k, ld8(base + (j + 1) * stride + k));
            --members;
            if (player < members)
                rtaVacatedSeat.store((members << 8) | player);
            for (unsigned k = 0; k < stride; ++k)
                st8(base + members * stride + k, 0);
        } else {
            // The first 14 bytes hold the area and position, not character data.
            unsigned dst = base + members * stride;
            for (unsigned k = 0; k < 14; ++k)
                st8(dst + k, ld8(base + k));
            for (unsigned k = 0; k < record.size(); ++k)
                st8(dst + 14 + k, record[k]);
            ++members;
        }
        st16(image + 0x6a, members);
        st32(image + first - 4, members);
        std::fprintf(stderr, "[party] P%u requested party size %u\n", player + 1, members);
        return true;
    }
};
inline thread_local RtaParty rta_party;

// Keep the disc's complete mode-9 browser on the owner. The other games
// remain in its initial state until the owner finishes the native card read.
struct PartyImport {
    enum Action { closed, browsing, show, accept, cancel };
    Action action=closed;
    // The two supported translations share this mode-9 preview layout.
    // Keep only a moving window in the guest's fixed 50 x 244 byte buffer.
    static constexpr unsigned tablePtr=rta_layout::browserPad-856, count=rta_layout::browserPad-12;
    static constexpr unsigned cursor=rta_layout::image+0x4c5c3, capacity=50, stride=244;
    std::vector<std::string> roster;
    std::size_t start=0;
    struct Identity { std::string key; bool used; };
    std::vector<Identity> identities;
    std::string version;
    enum Dialog { none, confirm, protectedHero, failed } dialog=none;
    bool erase=false;
    std::size_t target=0;
    bool localBrowser() const {
        const char* readonly=std::getenv("RTA_READONLY");
        return action==closed && room::phase()==room::idle && !room::lobbyState.importing &&
               !ld8(rta_layout::online) && !replay_active() && (!readonly || std::strcmp(readonly,"1"));
    }
    static void previewRow(unsigned row,const std::string& hero){
        for(unsigned k=0;k<76;++k)st8(row+k,k==2);
        for(unsigned k=0;k<168;++k)st8(row+76+k,(unsigned char)hero[k]);
    }
    void previews(unsigned index){
        unsigned table=ld32(tablePtr);
        if(!table || table>0x02000000-capacity*stride){
            roster.clear();
            return;
        }
        unsigned n=unsigned(std::min<std::size_t>(capacity,roster.size()-start));
        for(unsigned i=0;i<n;++i)previewRow(table+i*stride,roster[start+i]);
        st8(count,n);
        st8(cursor,index);
        st32(rta_layout::command,1);
    }
    void loadRoster(std::size_t selection=0){
        start=0;
        roster.clear();
        identities.clear();
        if(localBrowser() && read_import_browser(roster,version)){
            for(auto& row:roster){
                identities.push_back({row.substr(0x4c30,32),row.back()!=0});
                row.resize(0x4c30);
            }
        }else if(!read_import_roster(roster))return;
        if(roster.empty())return;
        selection=std::min(selection,roster.size()-1);
        if(selection>=capacity)start=selection-capacity+1;
        previews(unsigned(selection-start));
    }
    bool canManage() const {
        return !roster.empty() && identities.size()==roster.size() && localBrowser() &&
               ld32(rta_layout::command)==1 && start+ld8(cursor)<roster.size();
    }
    unsigned creationRecord=0,creationModel=0;
    bool cancelled=false;
    void cancelCreation(){cancelled=creationModel!=0;}
    unsigned firstVisible() const {
        constexpr auto last=ImportList::visible-1;
        return unsigned(start)+std::max(last,unsigned(ld8(cursor)))-last;
    }
    bool deleteStep(unsigned press){
        if(dialog==none && ld32(rta_layout::command)==1 && !roster.empty()){
            int hit=ImportList::hover(tablePtr,firstVisible());
            if(hit>=0 && unsigned(hit)-start<ld8(count))st8(cursor,unsigned(hit)-start);
        }
        if(dialog==none){
            if(!(press&(prompts::keyboard.load()?0x08u:0x80u)) || !canManage())return false;
            target=start+ld8(cursor);
            dialog=identities[target].used?protectedHero:confirm;
            erase=false;
        }else if(dialog==failed){
            if(press&(ld32(rta_layout::yes)|ld32(rta_layout::back))){
                dialog=none;
                action=cancel;
            }
        }else if(press&ld32(rta_layout::back)){
            dialog=none;
        }else if(press&ld32(rta_layout::yes)){
            const bool remove=dialog==confirm && erase;
            dialog=none;
            if(remove){
                if(!canManage() || target!=start+ld8(cursor) ||
                   !delete_character(version,identities[target].key))dialog=failed;
                else{
                    loadRoster(target);
                    if(roster.empty())action=cancel;
                }
            }
        }else if(dialog==confirm && (press&(0x1001000u|0x2004000u)))erase=!erase;
        return true;
    }
    bool drawDelete(const Cpu& caller){
        if(dialog==none && ld32(rta_layout::command)==1 && !roster.empty() && ld8(cursor)<ld8(count))
            ImportList::publish(tablePtr,firstVisible(),unsigned(start)+ld8(count)-firstVisible(),unsigned(start)+ld8(cursor));
        if(dialog==none && !canManage())return false;
        Cpu c=caller;
        const unsigned sp=caller.r[29].w[0]-512,buf=sp+64;
        auto invoke=[&](unsigned pc,std::initializer_list<unsigned> args){
            unsigned i=4;
            for(auto v:args)set32(c.r[i++],v);
            set32(c.r[29],sp);set32(c.r[31],0x100000);
            c.budget=1000000;call(c,pc,0);
        };
        constexpr unsigned gold=0x8055cfff, ivory=0x80cde1ee;
        // The disc sets up its font later, after the Import route hook.
        invoke(rta_layout::lobbyFont,{ld32(rta_layout::fonts+4),7,ivory,~0u});
        auto text=[&](unsigned y,unsigned color,const std::string& label){
            for(unsigned i=0;i<=label.size();++i)st16(buf+i*2,(unsigned char)label[i]);
            invoke(rta_layout::lobbyColor,{color,~0u,0});
            invoke(rta_layout::centerText,{320,y,buf,1000000});
        };
        if(dialog==none){
            text(403,ivory,prompts::keyboard.load()?"\205  Delete Character":"}  Delete Character");
            invoke(rta_layout::lobbyFlush,{});
            return false;
        }
        if(dialog==confirm){
            text(138,gold,"Delete Character?");
            text(170,ivory,RtaParty::characterName(roster[target]));
            text(198,ivory,"This cannot be undone.");
            text(237,erase?ivory:0x80ffffff,"Cancel");
            text(265,erase?0x80ffffff:ivory,"Delete Character");
            text(310,gold,"~  Confirm      {  Cancel");
        }else{
            text(175,gold,dialog==failed?"Check saves and reopen Import":"Character is used by a saved game");
            text(258,ivory,"{  Back");
        }
        invoke(rta_layout::lobbyFlush,{});
        if(dialog==confirm){
            unsigned y=erase?270:242;
            invoke(rta_layout::pal?0x17c118u:0x17bd30u,{120,y,520,y+19,6,0x60366876});
        }
        st32(sp,0);
        invoke(rta_layout::lobbyPanel,{64,120,512,226,6,0x80808080,0,0});
        return true;
    }
    void routeRoster(){
        if(roster.empty() || (action!=closed && action!=browsing))return;
        unsigned cmd=ld32(rta_layout::command), index=ld8(cursor);
        if(cmd==2)loadRoster();
        else if(cmd==13 && start+index<roster.size()){
            creationModel=0;
            const auto& hero=roster[start+index];
            for(unsigned k=0;k<hero.size();++k)st8(rta_layout::image+k,(unsigned char)hero[k]);
            if(action==browsing)queue(true);
            else action=accept;
        }else if(cmd==1){
            if(index==capacity-1 && start+capacity<roster.size()){
                ++start;
                previews(index-1);
            }else if(!index && start){
                --start;
                previews(1);
            }
        }
    }
    void open(unsigned slot){
        room::saveAccess.resetBrowser();
        room::importSignal={slot};
        action=slot>=room::size() ? cancel : slot+1==room::seat() ? browsing : show;
    }
    void queue(bool selected){
        room::importSignal.pending=selected ? 1 : 2;
        action=show;
        st32(rta_layout::command,1);
    }
    void update(unsigned slot){
        auto& signal=room::importSignal;
        if(slot!=signal.owner || slot>=room::size() || room::phase()!=room::playing || signal.result==2){
            action=cancel;
            return;
        }
        if(signal.result!=1)return;
        std::string data(0x4c30,0);
        if(slot+1==room::seat())
            for(unsigned k=0;k<data.size();++k)data[k]=ld8(rta_layout::image+k);
        action=cancel;
        if(!room::exchangeCharacter(slot,data))return;
        auto end=data.find(char(0));
        if(!end || end>=32 || data.find('%')<end)return;
        for(unsigned k=0;k<data.size();++k)st8(rta_layout::image+k,(unsigned char)data[k]);
        action=accept;
    }
    void draw(unsigned address){
        const char* message=room::importSignal.owner+1==room::seat()
            ? "Synchronizing..." : "Waiting for player to import";
        for(unsigned i=0;i<=std::strlen(message);++i)st16(address+2*i,message[i]);
    }
    void finish(){
        dialog=none;
        identities.clear();
        roster.clear();
        start=0;
        action=closed;
        room::importSignal={};
    }
};
inline thread_local PartyImport partyImport;
} // namespace ps2
