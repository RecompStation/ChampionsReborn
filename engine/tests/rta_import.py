"""Exercise native import completion without touching a live save library."""
import os
import pathlib
import subprocess
import tempfile
import re
import sys

root = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/"scripts"))
import rta_content as content
import rta_saves as saves

header = (root/"runtime/include/ps2/rta_party.hpp").read_text()
# Compile the production serializer and validators together. Only the disc
# level catalogue is unavailable in this isolated native test.
source = (root/"runtime/src/rta_room.cpp").read_text()
campaign = source[source.index("static constexpr unsigned firstPlayer="):
                  source.index("// Resolve only complete local level names.")]
# Keep the native fallback tables in lockstep with the authoring catalogue.
trees = content.trees
rows = [trees.TREES[key] for key in trees.CLASS_IDS]
for name, expected in (
    ("initial", content.BASE_STATS),
    ("native", [[n[0] if n[1] else 0 for n in row] for row in rows]),
    ("unlock", [trees.LEVELS[key] for key in trees.CLASS_IDS]),
    ("passive", [[0 if n[1] else saves.MASKS.index(n[0])+1 for n in row] for row in rows]),
    ("offsets", saves.PASSIVES),
):
    table = campaign.split("unsigned "+name+"[7]",1)[1].split("};",1)[0]
    actual = [list(map(int, row.split(","))) for row in re.findall(r"\{([0-9,]+)\}",table)]
    assert actual == list(map(list,expected)), name

test = r"""
#include "ps2/rta_room.hpp"
#include "ps2/rta_items.hpp"
#include "ps2/rta_skills.hpp"
#include <cassert>
#include <cmath>
#include <cstdlib>
namespace ps2::room {
static unsigned catalogLevel(const unsigned char *name,unsigned size){
    return size==4 && !std::memcmp(name,"hub",4);
}
""" + campaign + r"""
static void checkCampaignTransfer(){
    for(unsigned count=1;count<=4;++count){
        std::string world(0x4bc78,0);
        std::memcpy(world.data(),"hub",3);
        world[0x68]=0x30;world[0x69]=0x4c;
        world[0x6a]=world[0x31c]=char(count);
        world[0x6c]=1;
        world.back()=42;
        for(unsigned i=0;i<4;++i){
            auto row=world.data()+0x320+i*0x4c3e;
            row[0]=char(1+i);
            float x=10.0f+i;
            std::memcpy(row+2,&x,4);
            auto hero=row+14;
            std::memset(hero,0,0x4c30);
            hero[0]='A';hero[88]=hero[89]=1;
            hero[120]=55;hero[124]=20;hero[128]=25;hero[132]=35;
            for(unsigned bag=0;bag<3;++bag)std::memset(hero+0x1330+bag*0x1208,0,4);
            std::memset(hero+0x43f0,0xff,17*4);
            std::memset(hero+0x4b08,0xff,2);
            for(unsigned slot=0;slot<8;slot++)std::memset(hero+0x4460+104*slot,0xff,2);
        }
        assert(validCampaign(world));
        // The disc reads the halfword at +0x6e separately from difficulty.
        world[0x6e]=9;
        assert(validCampaign(world));
        world[0x6c]=4;
        assert(!validCampaign(world));
        world[0x6c]=1;
        auto hero=world.data()+0x32e;
        auto reject=[&](unsigned at,unsigned char bad){
            char old=hero[at];hero[at]=char(bad);assert(!validCampaign(world));hero[at]=old;
        };
        reject(0,0);reject(0,'%');reject(80,7);reject(82,1);reject(84,12);
        reject(88,61);reject(89,3);reject(120,56);reject(236,1);reject(123,255);
        hero[80]=6;hero[236]=10;
        assert(validCampaign(world));reject(236,11);reject(84,1);
        hero[80]=hero[236]=0;
        unsigned tag=skills::classTag|217;
        std::memcpy(hero+skills::classOffset,&tag,4);
        hero[236]=5;
        assert(validCampaign(world));reject(236,6);reject(80,1);reject(skills::classOffset,218);
        hero[0x4b08]=61;hero[0x4b09]=0;hero[0x4b0a]=1;
        std::memset(hero+0x4b0c,0xff,2);
        assert(!validCampaign(world)); // This tree only retained node zero.
        // A borrowed native spell belongs only to Warden specialization 5.
        auto choose=[&](unsigned slot){
            unsigned selected=slot?skills::specializationWord(217,slot):tag;
            std::memcpy(hero+skills::classOffset,&selected,4);
        };
        choose(5);
        assert(!validCampaign(world)); // Below the shared unlock level.
        hero[88]=hero[89]=30;
        assert(validCampaign(world));
        choose(6);
        assert(!validCampaign(world));
        hero[0x4b08]=102;
        assert(validCampaign(world)); // Custom skill in specialization 6.
        choose(5);assert(!validCampaign(world));
        choose(0);assert(!validCampaign(world));
        hero[0x4b08]=60;
        choose(6);assert(validCampaign(world)); // Original tree stays accessible.
        choose(255);assert(!validCampaign(world));
        choose(0);hero[88]=hero[89]=1;
        assert(validCampaign(world));
        std::memset(hero+0x4b08,0xff,2);
        std::memset(hero+skills::classOffset,0,4);
        hero[236]=0;
        hero[88]=hero[89]=30;
        auto wrong=skills::specializationWord(0,5);
        std::memcpy(hero+skills::classOffset,&wrong,4);
        assert(!validCampaign(world)); // Different class, same native base.
        std::memset(hero+skills::classOffset,0,4);
        hero[88]=hero[89]=1;
        auto equipped=world;
        auto fighter=equipped.data()+0x32e;
        fighter[0x1330]=1;fighter[0x130]=15;
        std::memset(fighter+0x43f0,0,4);
        assert(itemCollection().applyStartingItem(1,15,reinterpret_cast<unsigned char*>(fighter+0x130)));
        assert(validCampaign(equipped));
        fighter[80]=1;
        assert(!validCampaign(equipped));
        std::memset(fighter+0x43f0,255,4);
        assert(validCampaign(equipped)); // Other classes may carry it.
        fighter[0x130+38]^=1;
        assert(!validCampaign(equipped));
        hero[144]=char(220);assert(validCampaign(world));hero[144]=0;
        hero[0x4b08]=60;hero[0x4b09]=0;hero[0x4b0a]=1;
        std::memset(hero+0x4b0c,0xff,2);
        assert(validCampaign(world));reject(0x4b08,23);reject(0x4b0a,2);
        hero[0x1330]=1;
        int named=-436;
        std::memcpy(hero+0x130,&named,4);assert(validCampaign(world));
        reject(0x130+36,37);
        std::memset(hero+0x130,0,4);hero[0x1330]=0;
        hero[0x4b08]=102;hero[0x4b09]=0;
        assert(!validCampaign(world));
        std::memset(hero+0x4b08,0xff,2);
        hero[0x4460]=102;hero[0x4461]=0;
        assert(!validCampaign(world));
        std::memset(hero+0x4460,0xff,2);
        // A registered rank must match the class, level and shortcut.
        auto skillTest=world;
        auto wizard=skillTest.data()+0x32e;
        std::memset(wizard+80,0,4);
        wizard[80]=4;
        wizard[88]=1;wizard[120]=43;wizard[124]=39;wizard[128]=25;wizard[132]=28;
        auto put=[&](unsigned at,unsigned value){
            wizard[at]=char(value);wizard[at+1]=char(value>>8);
        };
        put(0x4b08,102);put(0x4b0a,1);put(0x4b0c,65535);put(0x4460,102);
        assert(validCampaign(skillTest));
        put(0x4b0a,2);
        assert(!validCampaign(skillTest));
        wizard[88]=10;
        assert(validCampaign(skillTest));
        wizard[80]=6;
        assert(!validCampaign(skillTest));
        wizard[80]=4;wizard[88]=20;
        put(0x4b0a,11);
        assert(!validCampaign(skillTest));
        auto expected=world;
        for(unsigned i=0;i<4;++i){
            auto row=expected.data()+0x320+i*0x4c3e;
            if(i>=count)std::memcpy(row,world.data()+0x320,14);
            std::memset(row+14,0,0x4c30);
            std::memset(row+14+0x43f0,0xff,68);
        }
        clearCampaignParty(world);
        assert(world==expected && validCampaign(world));
        for(unsigned i=0;i<count;++i){
            auto hero=world.data()+0x32e + i*0x4c3e;
            for(unsigned slot=0;slot<17;++slot){
                auto index=hero+0x43f0+slot*4;
                std::memset(index,0,4);
                assert(!validCampaign(world)); // Index zero cannot point into an empty bag.
                hero[0x1330]=1;
                assert(!validCampaign(world)); // Empty placeholders must remain byte-exact.
                hero[0]='A';hero[88]=hero[89]=1;
                hero[120]=55;hero[124]=20;hero[128]=25;hero[132]=35;
                std::memset(hero+0x4b08,0xff,2);
                assert(validCampaign(world));  // A real character can equip index zero.
                std::memset(hero+0x4b08,0,2);
                hero[0]=hero[88]=hero[89]=hero[120]=hero[124]=hero[128]=hero[132]=0;
                hero[0x1330]=0;
                std::memset(index,0xff,4);
            }
        }
    }
}
}
namespace room = ps2::room;
namespace rta_layout { constexpr unsigned image=0,command=1,browserPad=1024; }
unsigned ld32(unsigned){return 0;}
bool read_import_roster(std::vector<std::string>&){return false;}
unsigned local;
std::string wire, memory(0x4c30,0), text;
void st32(unsigned address,unsigned value){assert(address==1 && value==1);}
unsigned ld8(unsigned p){return (unsigned char)memory.at(p);}
void st8(unsigned p,unsigned char x){memory.at(p)=x;}
void st16(unsigned,unsigned x){if(x)text+=char(x);}
unsigned ps2::room::seat(){return local+1;}
unsigned ps2::room::size(){return 4;}
ps2::room::Phase ps2::room::phase(){return playing;}
bool ps2::room::exchangeCharacter(unsigned owner,std::string& data){
    if(owner==local)wire=data;
    else { assert(data==std::string(0x4c30,0)); data=wire; }
    return true;
}
""" + header[header.index("struct PartyImport"):header.index("    bool localBrowser() const")] + header[header.index("    void open(unsigned slot){",header.index("struct PartyImport")):header.index("inline thread_local PartyImport")] + r"""
int main(){
    room::checkCampaignTransfer();
    for(unsigned owner=0;owner<4;owner++)for(bool accept : {true,false}){
        unsigned char marker[8]{};
        for(unsigned j=0;j<4;j++){
            local=(owner+j)%4;
            PartyImport menu;
            menu.open(owner);
            memory.assign(0x4c30,char(65+local));
            memory[4]=0;
            unsigned selected=ps2::skills::specializationWord(217,5+(local%2));
            std::memcpy(memory.data()+ps2::skills::classOffset,&selected,4);
            auto before=memory;
            if(local==owner){
                assert(menu.action==PartyImport::browsing);
                menu.queue(accept);
                room::importSignal.send(marker,local);
            }else{
                assert(menu.action==PartyImport::show);
                text.clear();
                menu.draw(0);
                assert(text=="Waiting for player to import");
            }
            unsigned char copy[8];
            std::memcpy(copy,marker,8);
            room::importSignal.receive(copy,(owner+1)%4);
            menu.update(owner);
            assert(menu.action==PartyImport::show && memory==before);
            std::memcpy(copy,marker,8);
            room::importSignal.receive(copy,owner);
            menu.update(owner);
            assert(menu.action==(accept ? PartyImport::accept : PartyImport::cancel));
            assert(memory==(accept ? wire : before));
            if(accept)assert(memory[0]==65+owner && memory[ps2::skills::classOffset+1]==5+(owner%2));
            menu.finish();
            assert(room::importSignal.owner==4);
        }
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    src=pathlib.Path(tmp)/"native_import.cpp"
    src.write_text(test)
    exe=src.with_suffix(".exe")
    compiler=root/"tools/portable/llvm-mingw/bin/clang++.exe"
    subprocess.run([compiler if compiler.exists() else "c++",*(["-static"] if compiler.exists() else []),
                    "-std=c++20","-I",root/"runtime/include",src,"-o",exe],check=True)
    blade=content.advanced(dict(id="demo.blade",type="weapon",base="shortsword",rarity="rare",
                                effects={"strength":1},classMask=1,lootBP=0,shopBP=0),{})
    warden=content.class_row(dict(id="demo.warden",slot=217,base="warrior",displayName="Warden",points=25))
    shaman=content.class_row(dict(id="shaman",slot=6,base="shaman",displayName="Shaman",points=30,races=1))
    subprocess.run([exe],check=True,env=dict(os.environ,RTA_ITEM_NAMES='',
        RTA_CONTENT_V1='1|'+content.weapon_rows({"demo.blade":blade}).decode()+
                       '~nova.flame_nova,,0,102,1,10,12,90,35,7,8;'+shaman.decode()+';'+warden.decode()+
                       ';z,5,217,30,,,demo.brawler;z,6,217,30,,,demo.fire'+
                       ';t,4,102,40,40,0;t,217,0,40,40,0;t,261,231,40,40,0;t,262,102,40,40,0'))
    print("Campaign privacy, spawn points, empty slots, invalid indices and native import passed for all seats")
