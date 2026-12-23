"""Exercise native import completion without touching a live save library."""
import os
import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
header = (root/"runtime/include/ps2/rta_party.hpp").read_text()
# Compile the production serializer and validators together. Only the disc
# level catalogue is unavailable in this isolated native test.
source = (root/"runtime/src/rta_room.cpp").read_text()
campaign = source[source.index("static constexpr unsigned firstPlayer="):
                  source.index("// Resolve only complete local level names.")]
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
            std::memset(hero,0x55,0x4c30);
            for(unsigned bag=0;bag<3;++bag)std::memset(hero+0x1330+bag*0x1208,0,4);
            std::memset(hero+0x43f0,0xff,17*4);
            std::memset(hero+0x4b08,0xff,2);
            for(unsigned slot=0;slot<8;slot++)std::memset(hero+0x4460+104*slot,0xff,2);
        }
        assert(validCampaign(world));
        auto hero=world.data()+0x32e;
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
        wizard[88]=1;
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
                assert(validCampaign(world));  // It remains valid with a real first entry.
                hero[0x1330]=0;
                std::memset(index,0xff,4);
            }
        }
    }
}
}
namespace room = ps2::room;
namespace rta_layout { constexpr unsigned image=0,command=1; }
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
""" + header[header.index("struct PartyImport"):header.index("inline thread_local PartyImport")] + r"""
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
            if(accept)assert(memory[0]==65+owner);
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
    subprocess.run([exe],check=True,env=dict(os.environ,RTA_ITEM_NAMES='',
        RTA_CONTENT_V1='1|~nova.flame_nova,,0,102,1,10,12,90,35,7,8'))
    print("Campaign privacy, spawn points, empty slots, invalid indices and native import passed for all seats")
