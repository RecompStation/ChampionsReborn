"""Run with both locally supplied RTA ISOs. No profile reads or writes."""
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory

sys.path[:0]=[str(Path(__file__).resolve().parent),str(Path(__file__).resolve().parents[1]/"scripts")]
from rta_library_test import sample
import con_hero as bridge
from con_hero import lib, Hero, word, eq

def character(job,race):
    h=bytearray(sample(80)[lib.FIRST:lib.FIRST+lib.HERO])
    struct.pack_into("<II",h,80,job,race)
    struct.pack_into("<I",h,232,60)
    struct.pack_into("<I",h,0x4b08,0xffffffff)
    return Hero(dict(record=lib.encode(h)))

def check_tree():
    total=0
    for job in range(7):
        a=character(job,job)
        for i,node in enumerate(a.nodes):
            if node[4] and node[4]!="either":
                before=bytes(a.h)
                a.learn(i)
                assert a.h==before
        for i,node in enumerate(a.nodes):
            a.learn(i)
            assert a.rank(i)==1,(job,i,node)
            total+=1
        assert word(a.h,232)==60-len(a.nodes)
        assert Hero(dict(record=lib.encode(a.h))).active()==a.active()
    print(total,"native placements verified")
    with TemporaryDirectory() as tmp:
        file=Path(tmp)/"trees.txt"
        file.write_text("class 8 0 Knight\nnode 8 230 0\nnode 8 102 232\nskill 102 2 3 0 Ice Wave\n")
        a=character(0,1)
        a.tag=0x434c5308
        a.configure(file)
        a.learn(1)
        assert not a.rank(1)
        a.learn(0)
        for _ in range(4):a.learn(1)
        assert a.rank(1)==3 and a.selected==1 and word(a.h,232)==56
        assert a.title(1)=="Ice Wave"
        restored=Hero(dict(record=lib.encode(a.h),con_skill=a.sources[a.selected]))
        restored.tag=a.tag
        file.write_text("class 8 0 Knight\nnode 8 102 232\nnode 8 230 0\nskill 102 2 3 0 Ice Wave\n")
        restored.configure(file)
        assert restored.selected==0 and restored.rank(0)==3

def check_art(library):
    a=character(0,0)
    base=eq.content.BASES.index("shortsword")
    gear={"weapon":base}
    struct.pack_into("<I",a.h,0x43f0,0)
    struct.pack_into("<I",a.h,0x1330,1)
    struct.pack_into("<I",a.h,0x130,base)
    # A real advanced record includes four effects and identity words.
    row=[base,2,1,1,0,123,0,0,0,0,0,0,0,6,4,29,9,65535,0,65535,0,21,2,5]
    payload="1||test.sword,"+",".join(map(str,row))
    struct.pack_into("<16H",a.h,0x130+36,6,4,123,0x5243,29,9,0,0,21,2,5,0,65535,0,0,0)
    header=struct.pack("<B3s9f",3,b"\xff"*3,1,*([0]*8))
    mesh=header+b"".join(struct.pack("<5fI",x,y,0,x,y,0) for x,y in [(0,0),(1,0),(0,1)])
    image=bytes([1])+header[1:]+struct.pack("<II4B",1,1,254,10,30,255)
    def record(name,data):
        return struct.pack("<II",len(name),len(data))+name+data
    with TemporaryDirectory() as tmp:
        path=Path(tmp)/"Reborn.assets"
        path.write_bytes(b"RBA1"+record(b"test.sword/model",mesh)+record(b"test.sword/texture",image))
        bindings=bridge.art.bindings(path)
        path.write_bytes(path.read_bytes()[:-1])
        try:bridge.art.bindings(path)
        except ValueError:pass
        else:raise AssertionError("Truncated artwork accepted")
    library.skins=eq.item_art(payload,bindings)
    marker=b"RGBA"+image[40:]
    assert marker in bridge.outfit(library,a.h,gear)
    assert marker not in bridge.outfit(library,a.h,gear,overrides={"weapon"})
    a.h[0x130+38]+=1
    assert marker not in bridge.outfit(library,a.h,gear)
    assert marker in bridge.creature(library.disc,11,{"texture":image})
    library.skins={}


def check_modifiers(library):
    a=character(0,0)
    weapon=eq.content.BASES.index("shortsword")
    a.gear={"weapon":weapon}
    struct.pack_into("<I",a.h,0x43f0,0)
    struct.pack_into("<I",a.h,0x1330,1)
    struct.pack_into("<I",a.h,0x130,weapon)
    struct.pack_into("<16H",a.h,0x130+36,35,10,12,0x5243,21,6,10,0,29,7,0,0,6,4,0,0)
    struct.pack_into("<H",a.h,0x130+8,3<<11)
    variations={}
    bridge.equipment(a.h,library,appearances=variations)
    assert variations["weapon"]==3
    before=bytes(a.h)
    worn=a.build(library,a.gear)[0]
    replaced=a.build(library,a.gear,{"weapon"})[0]
    assert worn[0]>=replaced[0]+8 and worn[4]==replaced[4]+7 and worn[2]==replaced[2]+4
    assert worn==a.build(library,a.gear)[0] and before==a.h
    struct.pack_into("<h",a.h,0x130+38,-35)
    assert bridge.affixes(a.h,a.gear)["weapon"][35]==-35
    with TemporaryDirectory() as tmp:
        profile=Path(tmp)/"trees.txt"
        profile.write_text("traits 0 2 10 15\nmotion 102 4\n")
        a.configure(profile)
        assert a.extra_points==2 and a.animations[102]=="block" and a.critical==15


def check_host(host):
    library=eq.Library(host)
    with library.disc.file:
        library.spells=eq.spell_columns(library.tables["game"])
        assert library.tables["xp"][2]==3200
        xp=library.tables["xp"]
        hero=character(0,11)
        hero.h[88]=hero.h[89]=len(xp)-1
        struct.pack_into("<I",hero.h,92,xp[-1]-1)
        points=hero.unspent
        hero.reward(1,xp)
        assert hero.h[88]==hero.h[89]==len(xp) and hero.unspent==points+3
        assert word(hero.h,232)==61 and word(hero.h,92)==xp[-1]
        before=bytes(hero.h)
        hero.reward(10000,xp)
        assert bytes(hero.h)==before and hero.unspent==points+3
        print(library.edition,"level limit",len(xp),"passed")
        check_modifiers(library)
        check_art(library)
        for index in (11,90,*range(101,137)):
            assert bridge.creature(library.disc,index).startswith(b"CAR1")
        for race in range(12):
            gear={k:eq.content.BASES.index(name) for k,name in (
                ("weapon","shortsword" if race%2 else "shortbow"),("boots","leatherboots1"),
                ("chest","leatherarmor1"),("leggings","leatherleggings1"),("gloves","leathergloves1"))}
            for job in range(7):
                a=character(job,race)
                blob=bridge.outfit(library,a.h,gear)
                assert blob.startswith(b"CAR1") and len(blob)>100000
                for i in range(len(a.nodes)):a.learn(i)
                for i in a.active():
                    a.selected=i
                    fields,_=a.build(library,gear)
                    assert fields[5] and fields[6] and fields[7]<=90,(race,job,i)
        print(library.edition,"84 equipped race/class builds passed",flush=True)

if __name__=="__main__":
    assert len(sys.argv)==3
    check_tree()
    for arg in sys.argv[1:]:check_host(Path(arg))
