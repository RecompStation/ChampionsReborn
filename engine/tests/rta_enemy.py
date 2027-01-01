"""Exercise native actor masks, equipment, breakables and gold drops. Optional arguments are local RTA ISOs."""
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
#include "ps2/rta_fifth_hero.hpp"
#include <atomic>
#include <cassert>
#include <cstring>
#include <fstream>
#include <string_view>
std::uint8_t g_ram[0x2000000];
unsigned ld8(unsigned p){return g_ram[p];}
unsigned ld16(unsigned p){return ld8(p)|(ld8(p+1)<<8);}
unsigned ld32(unsigned p){return ld16(p)|(ld16(p+2)<<16);}
std::uint64_t ld64(unsigned p){return ld32(p)|(std::uint64_t(ld32(p+4))<<32);}
void put(unsigned p,unsigned v){std::memcpy(g_ram+p,&v,4);}
namespace os { std::string_view env(const char*){return {};} }
// The isolated RTA scene has no CON actors installed in low memory.
namespace campaign {
constexpr unsigned orcResources=0xe3000,orcVtable=0xe3400,cthuluResources=0xe7000;
constexpr bool orcInstalled=false,cthuluInstalled=false;
struct { std::atomic<bool> selected{false}; } kelethin;
}
#include "ps2/rta_tracks.hpp"
namespace sandbox_motion=ps2::sandbox_motion;
namespace room=ps2::room;
namespace bridge {using Models=champions::ModelFrame;}
namespace fifth {struct Gear {static constexpr unsigned capacity=8;};}
unsigned frame_count(){return 1;}
champions::ModelFrame models{};
unsigned currentPose=1;
""" + "".join(map(function, [
    "bool valid", "unsigned signature", "void selectParts", "bool residentPair",
])) + src[src.index("struct PropPool {"):src.index("// The animated ring object")] + src[src.index("struct FifthAsset {"):src.index("// Character creation keeps")] + src[src.index("inline void attach(unsigned model,"):src.index("inline unsigned packetReads")] + function("void enemyGear") + r"""
struct ActorPool {
    unsigned start,end;
    champions::PoolOccupancy slots{};
    unsigned model(unsigned)const{return 0;}
};
struct Pickup {static unsigned type(unsigned,unsigned,unsigned){return champions::none;}};
""" + function("PropPool::Item largeProp") + r"""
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
    for(bool pal:{false,true}){
        constexpr unsigned obj=0x180000,skin=0x170000;
        PropPool pool{obj,obj+384,pal?0x2240u:0u};
        ActorPool actors{obj,obj+1280};
        put(obj+8,obj+16);put(obj+20,obj+8);
        put(obj+144,body);put(obj+148,skin);
        put(skin,0x100010);put(skin+4,0x10000);
        put(body+512,0x04000003);put(body+516,0x69038000);
        put(obj+204,0x80000000);
        for(unsigned type:{0x513168u,0x513468u}){
            put(obj+72,type+pool.delta);
            auto prop=pool.lookup(obj);
            assert(prop.mesh==body && prop.mask==(1ull<<63));
            assert(largeProp(actors,obj,pal?0x450ac0:0x44f1c0).mask==prop.mask);
            models.parts=0;
            selectParts(prop.mesh,prop.mask,1);
            assert(models.parts==1 && models.part[0].prefix[0]==63);
        }
        std::memset(g_ram+obj,0,384);
    }
    // An empty strip list must roll back the extra grip before retrying.
    // Both shared-resident and projected clients can borrow a selector,
    // but a different hero mapped to physical row four cannot.
    constexpr unsigned item=0x180000,def=0x181000,name=0x182000,mesh=0x183000;
    put(def,name);std::memcpy(g_ram+name,"staff",6);
    for(unsigned local=0;local<8;++local)for(unsigned slot:{0u,1u,2u,3u}){
        room::five::local=local;
        HandVisual hand{};
        g_ram[item+12]=0;
        hand.match(p,3,item,def,slot);
        auto& donated=room::five::outfit::shared[0][std::min(slot,2u)];
        donated.key=hand.key;donated.socket=0;donated.count=1;
        donated.part[0].variant=12;donated.part[0].castSeat=5;
        room::five::outfit::shared[0][9+std::min(slot,2u)]=donated;
        HandVisual other=hand;
        room::five::active=false;
        assert(!other.recover(0,slot));
        other.asset.parts.push_back(donated.part[0]);
        assert(other.recover(0,slot));
        other=hand;
        room::five::active=true;
        assert(other.recover(3,slot)==(local<3));
        models.poses=models.joints=models.pose[0].count=1;models.parts=0;
        g_ram[body+34]=4;put(body+64,0);
        assert(!attachHand(mesh,0,body,~0u,~0u,3,hand,0,slot));
        assert(models.poses==2 && models.parts==1 && models.part[0].pose==1);
        assert(models.part[0].variant==12 && models.part[0].castSeat==5);
        put(item+4,777);
        hand.match(p,3,item,def,slot);
        assert(!hand.asset.parts.empty());
        g_ram[item+12]=16;g_ram[item+9]=8;
        hand.match(p,3,item,def,slot);
        assert(hand.asset.parts.empty() && !hand.recover(0,slot));
    }
    models.parts=models.poses=models.joints=0;
    room::five::active=false;
    std::memset(g_ram+body,0,128);
    std::memset(g_ram+item,0,0x4000);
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
        put(slot+72,0x513330+pool.delta);
        put(slot+144,pile);put(slot+148,tex);
        // A scripted crate stays in the linked list after the hit.
        for(unsigned state:{0u,3u,4u,0u}){
            put(slot+316,state);
            assert(PropPool::broken(slot,ld32(slot+72)-pool.delta)==(state==4));
            assert(!PropPool::broken(slot,0x513468));
        }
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
    constexpr unsigned chest=0x190000,resources=0x181000;
    in.read(reinterpret_cast<char*>(g_ram+chest),65536);
    in.read(reinterpret_cast<char*>(g_ram+tex),1024);
    assert(in);
    for(bool pal:{false,true}){
        PropPool pool{slot,slot+384,pal?0x2240u:0u};
        put(slot+72,0x5118d8+pool.delta);
        put(slot+36,resources);
        put(resources+12,chest);put(resources+20,tex);
        put(slot+84,9);put(slot+96,0);
        auto closed=pool.lookup(slot);
        assert(closed.mesh==chest && closed.mask==9 && closed.quarterTurn && !closed.action);
        models.parts=0;
        selectParts(closed.mesh,closed.mask,1);
        assert(models.parts==2);
        put(slot+132,1);put(slot+96,1);put(slot+84,5);
        auto opening=pool.lookup(slot);
        assert(opening.mesh==chest && opening.mask==5 && opening.action==slot+92);
        put(resources+20,0);
        assert(!pool.lookup(slot).mesh);
        put(slot+36,0xffffffff);
        assert(!pool.lookup(slot).mesh);
    }
    unsigned count;
    in.read(reinterpret_cast<char*>(&count),4);
    assert(in && count>=62);
    for(unsigned i=0;i<count;i++){
        char name[32];
        in.read(name,sizeof name);
        constexpr unsigned mesh=0x190000;
        in.read(reinterpret_cast<char*>(g_ram+mesh),131072);
        in.read(reinterpret_cast<char*>(g_ram+tex),1024);
        assert(in);
        put(slot+144,mesh);put(slot+148,tex);
        for(bool pal:{false,true}){
            ActorPool actors{slot,slot+1280};
            unsigned matrix=pal?0x450ac0:0x44f1c0;
            PropPool pool{slot,slot+384,pal?0x2240u:0u};
            put(slot+72,0x513330+pool.delta);
            for(unsigned state:{0u,3u,4u,0u}){
                put(slot+316,state);
                unsigned expected=state==4?0:mesh;
                assert(pool.lookup(slot).mesh==expected);
                assert(largeProp(actors,slot,matrix).mesh==expected);
            }
        }
        in.read(reinterpret_cast<char*>(g_ram+mesh),131072);
        in.read(reinterpret_cast<char*>(g_ram+tex),1024);
        assert(in);
        unsigned sections=ld8(mesh+18);
        assert(sections && sections<=64);
        put(slot+76,mesh);put(slot+80,tex);
        std::memcpy(g_ram+slot+100,name,std::strlen(name)+1);
        put(slot+320,4);assert(PropPool::debris(slot));
        put(slot+320,5);assert(PropPool::debris(slot));
        for(bool pal:{false,true}){
            PropPool pool{slot,slot+384,pal?0x2240u:0u};
            ActorPool actors{slot,slot+1280};
            for(unsigned j=0;j<sections;j++){
                auto bit=1ull<<j;
                put(slot+232,unsigned(bit));put(slot+236,unsigned(bit>>32));
                put(slot+72,0x511ba8+pool.delta);put(slot+320,4);
                auto flying=largeProp(actors,slot,pal?0x450ac0:0x44f1c0);
                assert(flying.mesh==mesh && flying.mask==bit && flying.physics && !flying.pickup);
                put(slot+72,0x511d58+pool.delta);put(slot+320,5);
                auto settled=pool.lookup(slot);
                assert(settled.mesh==mesh && settled.mask==bit && settled.physics);
                models.parts=0;
                selectParts(mesh,settled.mask,1);
                unsigned start=ld32(mesh+40+j*4),end=ld32(mesh+44+j*4);
                assert(models.parts==1 && models.part[0].bytes==end-start);
            }
        }
        put(slot+320,1);assert(!PropPool::debris(slot));
        put(slot+320,4);put(slot+76,0);assert(!PropPool::debris(slot));
        put(slot+76,mesh);std::memset(g_ram+slot+100,'x',32);
        assert(!PropPool::debris(slot));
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
    clang = root / "tools/portable/llvm-mingw/bin/clang++.exe"
    compiler = [clang, "-static"] if sys.platform == "win32" and clang.exists() else ["clang++"]
    subprocess.run([*compiler, "-std=c++20", "-I", root / "runtime/include", cpp, "-o", exe], check=True)
    subprocess.run([exe], check=True)
    for path in sys.argv[1:]:
        from rta_assets import Disc, packets, scene
        disc = Disc(Path(path))
        entries = disc.entries("ogre.lmp")
        data = folder / "equipment.bin"
        with data.open("wb") as out:
            fx = disc.entries("fx.lmp")
            # Check submitGate's fixed strip layout against the general VIF
            # decoder, including the closing triangle at the texture seam.
            cylinder = disc.read(*fx["cylinder.vif"])
            assert len(cylinder) == 4992
            assert struct.unpack_from("<HH", disc.read(*fx["cylinder.tex"])) == (80, 50)
            for start in range(384, len(cylinder), 768):
                strip, = packets(cylinder, start, start + 768)
                assert strip["indices"] == [0, 1, *range(3, 32), 2, 0, 2, 1]
                assert strip["uv"][31] == strip["uv"][33]
                assert len(strip["triangles"]) == 32
            pile = bytearray(disc.read(*fx["goldpile.vif"]))
            assert len(pile) <= 65536 and pile[18] == 64
            for offset in range(40, 40+65*4, 4):
                addr, = struct.unpack_from("<I", pile, offset)
                struct.pack_into("<I", pile, offset, addr+0x160000)
            out.write(pile.ljust(65536, b"\0"))
            out.write(disc.read(*fx["goldpile.tex"])[:1024])
            chest = disc.entries("chest.lmp")
            mesh = bytearray(disc.read(*chest["chest_large.vif"]))
            assert len(mesh) <= 65536 and mesh[18] == 5
            for offset in range(40, 40+6*4, 4):
                addr, = struct.unpack_from("<I", mesh, offset)
                struct.pack_into("<I", mesh, offset, addr+0x190000)
            out.write(mesh.ljust(65536, b"\0"))
            out.write(disc.read(*chest["chest_large.tex"])[:1024])
            debris = []
            for extent in disc.archives.values():
                pieces = {name:(at,size) for name,size,at,_ in scene.entries(disc.file,*extent)}
                for name in pieces:
                    if name.endswith("_explode.vif"):
                        base = name.removesuffix("_explode.vif")
                        if base == "powderkeg" and "snow_powderkeg.vif" in pieces:
                            base = "snow_powderkeg"
                        debris.append((name, pieces[base+".vif"], pieces[base+".tex"],
                                       pieces[name], pieces[name[:-4]+".tex"]))
            out.write(struct.pack("<I",len(debris)))
            for name, intact, skin, fragments, fragment_skin in debris:
                assert len(name)<32
                out.write(name.encode("ascii").ljust(32,b"\0"))
                for model, texture in ((intact, skin), (fragments, fragment_skin)):
                    mesh = bytearray(disc.read(*model))
                    assert len(mesh)<=131072
                    for offset in range(40,40+4*(mesh[18]+1),4):
                        addr, = struct.unpack_from("<I",mesh,offset)
                        struct.pack_into("<I",mesh,offset,addr+0x190000)
                    out.write(mesh.ljust(131072,b"\0"))
                    out.write(disc.read(*texture)[:1024].ljust(1024,b"\0"))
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
        print(f"Chests, crates, {len(debris)} debris models, gold drops and ogre equipment passed", Path(path).name)
