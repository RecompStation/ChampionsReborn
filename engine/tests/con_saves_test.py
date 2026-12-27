"""Pass US/EU CON roots and both RTA ISO paths, in either host order."""
from contextlib import closing
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parent))
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_scene as scene
import con_story
import con_saves
import rta_library as lib
import rta_saves as saves
from rta_library_test import sample, items, DIGEST


def story(donor,session):
    archive=donor.index["worlds"]["kelethin"][0][0]
    rows=list(scene.objects(donor.read(*donor.entries(archive)["objects.ob"])))
    return con_story.Story(donor,rows,session.progress)


def verify(folder,travel,donor,game):
    root=folder/"Reborn/Universal"
    region=donor.index["profile"]
    code=lib.REGIONS[game]
    source=next(p for c,p,original in lib.sources(root) if c==code and not original)
    raw=bytearray(sample())
    struct.pack_into("<H",raw,0x6c,2)
    raw[0x13418:0x1341c]=b"flag"
    struct.pack_into("<I",raw,lib.FIRST+0x1330,1)
    struct.pack_into("<I",raw,lib.FIRST+0x130,564)
    original=saves.publish(source,items(code,[bytes(raw)]))
    version=lib.prepare(root)
    book=lib.read(root,version)
    rta=book["visible"][0]
    hero=book["runs"][rta]["party"][0]
    assert [r["id"] for r in con_saves.choices(book)]==[hero+"-1",hero+"-2"]
    key=hero+"-2"
    session=con_saves.Session(root,version,key,region)
    session.seed=0
    npc=story(donor,session)
    npc.handle("we_guard")
    npc.handle("0")
    assert npc.active()
    npc.handle("defeat")
    npc.handle("stage 2")
    npc.market.buy("con.dagger")
    npc.market.equip("con.dagger")
    session.progress.items.update(horn=1)
    assert session.progress.gold==485
    subprocess.run([travel,"--checkpoint"],check=True,cwd=folder,timeout=90)
    result=(folder/"result.txt").read_bytes()
    version=session.finish(result)
    try:session.finish(result)
    except ValueError:pass
    else:raise AssertionError("Stale session overwrote the current generation")
    book=lib.read(root,version)
    card=bytearray(lib.resume(book,rta))
    assert card[0x13418:0x1341c]==b"flag"
    assert struct.unpack_from("<I",card,lib.FIRST+0x130)[0]==564
    assert struct.unpack_from("<I",card,lib.FIRST+228)[0]==485
    card[lib.FIRST+88]=27
    card[lib.FIRST+0x4b0a]=5
    struct.pack_into("<I",card,lib.FIRST+0x1330,2)
    struct.pack_into("<I",card,lib.FIRST+0x130+72,96)
    struct.pack_into("<I",card,lib.FIRST+0x43f0,1)
    struct.pack_into("<I",card,lib.FIRST+228,311)
    os.environ.update(RTA_LIBRARY_BASE=version,RTA_LIBRARY_SESSION=lib.identifier(),RTA_LIBRARY_GAME=game)
    version=lib.save(root,items(code,[bytes(card)]))
    back=con_saves.Session(root,version,key,region)
    assert back.difficulty==2 and back.level==27 and back.progress.gold==311
    assert back.progress.items=={"horn":1} and back.progress.flags["ke_goblinQuestDone"]
    npc=story(donor,back)
    back.bind(npc.market)
    assert npc.market.host_gear=={"weapon":"con.shorthammer"}
    assert npc.market.level_bonus==8 and npc.market.bonuses()[0]==6
    npc.market.equip("con.dagger")
    assert npc.market.bonuses()[0]==10
    npc.market.equip("con.dagger")
    assert not npc.active() and npc.market.gear["weapon"]=="con.dagger"
    assert len(npc.market.claimed)==3
    (folder/"resume.txt").write_text(back.resume,encoding="ascii")
    subprocess.run([travel,"--resume"],check=True,cwd=folder)
    assert (folder/"result.txt").read_bytes()==result
    npc.market.buy("con.leshealingpotion")
    npc.market.drink()
    version=back.finish(result)
    card2=lib.resume(lib.read(root,version),rta)
    struct.pack_into("<I",card,lib.FIRST+228,301)
    assert card2==bytes(card)
    # Start a separate unfinished RTA run through the regular Import projection.
    version=lib.manage(root,"new",rta+"/"+hero,version)["version"]
    staged=lib.read(root,version)
    imported=bytearray(lib.split(lib.projection(staged,code),code)[1][0])
    assert lib.area(imported)=="gameComplete" and imported[lib.FIRST+88]==27
    assert struct.unpack_from("<I",imported,lib.FIRST+0x1330)[0]==1
    assert struct.unpack_from("<I",imported,lib.FIRST+0x130)[0]==96
    imported[:20]=b"battle".ljust(20,b"\0")
    os.environ.update(RTA_LIBRARY_BASE=version,RTA_LIBRARY_SESSION=lib.identifier())
    version=lib.save(root,items(code,[bytes(imported)]))
    staged=lib.read(root,version)
    second=staged["visible"][0]
    assert second!=rta and staged["runs"][second]["party"]==[hero]
    assert lib.resume(staged,rta)==card2
    # A different difficulty gets a fresh world but the character's current inventory.
    first=con_saves.Session(root,version,hero+"-1",region)
    assert not first.progress.items and not first.progress.market["claimed"]
    assert first.progress.market["gear"]["weapon"]=="con.dagger"
    first.seed=0
    try:first.finish(b"0\n")
    except ValueError:pass
    else:raise AssertionError("Accepted a truncated world")
    assert lib.pointer(root)==version
    version=first.finish((folder/"pending.txt").read_bytes())
    assert lib.resume(lib.read(root,version),second)==imported
    assert con_saves.Session(root,version,key,region).progress.items=={"horn":1}
    assert lib.pointer(source)==original and (source/original/"002.sav").read_bytes()==raw
    print(region,game,"migrated RTA -> CON -> RTA -> CON -> RTA passed",flush=True)
    return root,key


def main(roots,hosts):
    engine=scene.assets.ENGINE
    with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ,
            RTA_CONTENT_HASH=DIGEST,RTA_CONTENT_V1="1|",RTA_READONLY="0"):
        base=Path(tmp)
        travel=base/("travel.exe" if os.name=="nt" else "travel")
        compiler=engine/"tools/portable/llvm-mingw/bin/clang++.exe" if os.name=="nt" else os.environ.get("CXX","c++")
        subprocess.run([compiler,"-std=c++20","-O2","-I",engine/"runtime/include",
                       engine/"tests/con_travel.cpp","-o",travel]+(["-static"] if os.name=="nt" else []),check=True)
        runs={}
        for i,root in enumerate(roots):
            for j,host in enumerate(hosts):
                folder=base/f"route{i}{j}"
                folder.mkdir()
                game=scene.prepare_walk(root,host,folder,0)
                with closing(scene.Donor(root)) as donor:
                    runs[donor.index["profile"],game]=(*verify(folder,travel,donor,game),folder)
        assert len(runs)==4
        for (region,game),(library,key,folder) in runs.items():
            other="con-eu" if region=="con-us" else "con-us"
            target=runs[other,game][2]
            pending=con_saves.Session(library,lib.pointer(library),key[:-1]+"1",other)
            assert " local" in pending.resume
            (target/"resume.txt").write_text(pending.resume,encoding="ascii")
            subprocess.run([travel,"--resume"],check=True,cwd=target)
            result=(target/"result.txt").read_bytes()
            assert b"patrol1 0 1 " in result and b"local" not in result
            pending.finish(result)
            linked=con_saves.Session(library,lib.pointer(library),key,other)
            assert "arrival" in linked.resume
            (target/"resume.txt").write_text(linked.resume,encoding="ascii")
            subprocess.run([travel,"--resume"],check=True,cwd=target)
            version=linked.finish((target/"result.txt").read_bytes())
            restored=con_saves.Session(library,version,key,region)
            assert "arrival" not in restored.resume and restored.progress.gold==301
            (folder/"resume.txt").write_text(restored.resume,encoding="ascii")
            subprocess.run([travel,"--resume"],check=True,cwd=folder)
        print("Regional arrival and return passed")


if __name__=="__main__":
    assert len(sys.argv)==5
    main(list(map(Path,sys.argv[1:3])),list(map(Path,sys.argv[3:])))
