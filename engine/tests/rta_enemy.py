"""Exercise native actor masks, equipment and gold drops. Optional arguments are local RTA ISOs."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "scripts"))
src = (root / "runtime/include/ps2/rta_scene.hpp").read_text(encoding="utf8")


def function(name):
    start = src.index("inline " + name + "(")
    return src[start:src.index("\n}", start) + 2] + "\n"


test = r"""
#include "champions/entities.hpp"
#include "champions/content.hpp"
#include <cassert>
#include <cstring>
#include <fstream>
#include <string_view>
std::uint8_t g_ram[0x2000000];
unsigned ld8(unsigned p){return g_ram[p];}
unsigned ld16(unsigned p){return ld8(p)|(ld8(p+1)<<8);}
unsigned ld32(unsigned p){return ld16(p)|(ld16(p+2)<<16);}
void put(unsigned p,unsigned v){std::memcpy(g_ram+p,&v,4);}
namespace os { std::string_view env(const char*){return {};} }
namespace sandbox_motion {
constexpr bool rotations=false;
bool missingBow(std::span<const std::uint8_t>,std::span<const std::uint8_t>,unsigned,unsigned,unsigned&,float*){return false;}
}
unsigned frame_count(){return 1;}
champions::ModelFrame models{};
unsigned currentPose=1;
""" + "".join(map(function, [
    "bool valid", "unsigned signature", "void selectParts", "bool residentPair",
])) + src[src.index("struct PropPool {"):src.index("// The animated ring object")] + src[src.index("inline void attach(unsigned model,"):src.index("inline unsigned packetReads")].replace("unsigned race,bool appearance","unsigned race=~0u,bool appearance=false") + function("void enemyGear") + r"""
int main(int argc,char** argv){
    constexpr unsigned body=0x110000,p=0x120000,bank=0x130000,gear=p+968;
    g_ram[body+18]=64;
    g_ram[body+38]=1;
    for(unsigned i=0;i<=64;i++){
        put(body+40+4*i,body+512+64*i);
        g_ram[body+512+64*i]=i;
    }
    selectParts(body,(1ull<<31)|(1ull<<32)|(1ull<<63),1);
    assert(models.parts==2 && models.part[0].bytes==128 && models.part[0].prefix[0]==31);
    assert(models.part[1].bytes==64 && models.part[1].prefix[0]==63);
    if(argc==1)return 0;
    std::ifstream in(argv[1],std::ios::binary);
    constexpr unsigned pile=0x160000,tex=0x170000,slot=0x180000;
    in.read(reinterpret_cast<char*>(g_ram+pile),65536);
    in.read(reinterpret_cast<char*>(g_ram+tex),1024);
    assert(in);
    put(slot+8,slot+16);
    put(slot+20,slot+8);
    for(bool pal:{false,true}){
        PropPool pool{slot,slot+384,pal?0x2240u:0u};
        unsigned ref=pal?0x6e2bc0:0x6e01c0;
        put(slot+72,0x511a88+pool.delta);
        put(pal?0x41d878:0x41bf78,7);
        put(ref,7);put(ref+12,pile);
        put(ref+16,7);put(ref+28,tex);
        put(slot+128,0);
        assert(!pool.lookup(slot).mesh);
        for(unsigned amount:{1u,2u,31u,32u,62u,63u,1000u}){
            put(slot+128,amount);
            auto item=pool.lookup(slot);
            assert(item.mesh==pile && item.pickup && item.action==slot+88);
            models.parts=0;
            selectParts(item.mesh,item.mask,1);
            unsigned count=amount>=62?63:amount+1;
            assert(models.parts==1 && models.part[0].bytes==ld32(pile+40+count*4)-ld32(pile+40));
        }
        pool.slots.vacant[0]=true;
        assert(!pool.lookup(slot).mesh);
        pool.slots.vacant[0]=false;
        put(ref,6);
        assert(!pool.lookup(slot).mesh);
    }
    in.read(reinterpret_cast<char*>(g_ram+body),4096);
    put(p+80,gear);
    models.pose[0].count=models.joints=56;
    for(unsigned i:{12u,14u}){
        unsigned mesh=0x140000+i*4096,tex=mesh+3072,row=bank+8*i;
        in.read(reinterpret_cast<char*>(g_ram+mesh),4096);
        assert(in);
        put(row,bank+512);put(row+4,mesh);put(row+8,bank+544);put(row+12,tex);
        std::memcpy(g_ram+bank+512,"hammer.vif",11);
        std::memcpy(g_ram+bank+544,"hammer.tex",11);
        for(bool pal:{false,true}){
            put(gear,0x50cf40+(pal?0x2240:0));
            g_ram[gear+8]=i;
            models.poses=1;models.parts=0;
            g_ram[gear+4]=0;
            enemyGear(p,body,bank,pal);
            assert(!models.parts);
            g_ram[gear+4]=1;
            enemyGear(p,body,bank,pal);
            assert(models.poses==2 && models.parts==1 && models.part[0].pose==1);
            assert(models.entity[1].socket.joint==52 && models.entity[1].gripSlot==0);
        }
    }
}
"""

with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    cpp, exe = folder / "actor.cpp", folder / "actor.exe"
    cpp.write_text(test, encoding="utf8")
    subprocess.run(["clang++", "-std=c++20", "-I", root / "runtime/include", cpp, "-o", exe], check=True)
    subprocess.run([exe], check=True)
    for path in sys.argv[1:]:
        from rta_assets import Disc
        disc = Disc(Path(path))
        entries = disc.entries("ogre.lmp")
        data = folder / "equipment.bin"
        with data.open("wb") as out:
            fx = disc.entries("fx.lmp")
            pile = bytearray(disc.read(*fx["goldpile.vif"]))
            assert len(pile) <= 65536 and pile[18] == 64
            for offset in range(40, 40+65*4, 4):
                addr, = struct.unpack_from("<I", pile, offset)
                struct.pack_into("<I", pile, offset, addr+0x160000)
            out.write(pile.ljust(65536, b"\0"))
            out.write(disc.read(*fx["goldpile.tex"])[:1024])
            out.write(disc.read(*entries["ogre.vif"])[:4096])
            for attack in ("attack1", "attack2", "attack3"):
                assert struct.unpack_from("<I", disc.read(*entries[attack+".anm"]))[0] == 56
            for index, name in ((12, "hammer"), (14, "hammer2")):
                mesh = bytearray(disc.read(*entries[name+".vif"]))
                assert len(mesh) <= 3072 and mesh[18] == 1
                for offset in (40, 44):
                    addr, = struct.unpack_from("<I", mesh, offset)
                    struct.pack_into("<I", mesh, offset, addr+0x140000+index*4096)
                out.write(mesh.ljust(3072, b"\0"))
                out.write(disc.read(*entries[name+".tex"])[:1024])
        subprocess.run([exe, data], check=True)
        print("Gold drops and ogre equipment passed", Path(path).name)
