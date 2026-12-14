"""Exercise native import completion without touching a live save library."""
import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
header = (root/"runtime/include/ps2/rta_party.hpp").read_text()
test = r"""
#include "ps2/rta_room.hpp"
#include <cassert>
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
    subprocess.run([exe],check=True)
    print("Native owner, spectator waiting, wrong sender, confirm and cancel passed for all seats")
