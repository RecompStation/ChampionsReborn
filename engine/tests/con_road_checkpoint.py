"""Exercise normal US campaign checkpoints with isolated Universal libraries."""
import argparse
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parent))
from trial_artifacts import trial_directory
from con_entry import ENGINE, campaign_inputs, faydark_inputs, rta_profile
from con_checkpoint import checkpoint_environment, lib


def verify_resume(walk, reload):
    assert "[campaign] Faydark meshes=" in reload
    saved=re.search(r"\[campaign\] frame=129550 player=([-\d.,]+)",walk)
    pos=re.search(r"\[campaign\] frame=\d+ player=([-\d.,]+)",reload.split("[campaign] Faydark meshes=")[-1])
    assert saved and pos and saved[1]==pos[1]
    assert math.dist(tuple(map(float,pos[1].split(","))),(3174,2045,-134))<110
    return pos[1]


def imported_clear(rows,output):
    # Recorded controller corrections for the two eastern bridges. The
    # imported weapon changes how far the hero moves during a swing.
    campaign,_,_=campaign_inputs(output,"rta")
    for line in campaign.read_text().splitlines():
        parts=line.split()
        if parts[0]!="p1":
            continue
        tick=int(parts[1])
        if tick>6801:
            tick+=36
        if 3356<=tick<28000:
            parts[1]=str(tick)
            rows.append(" ".join(parts))
    for tick,x,y in ((12230,0,0),(12249,255,0),(12280,128,128),(28000,128,128),
                     (29400,0,255),(29565,255,255),(29850,0,255)):
        rows.append(f"p1 {tick} 0000 128 128 {x} {y} 255 255 1")
    return 30024


def matches_import(hero):
    # Race, class and level of the recorded Dark Elf Shadow Knight.
    return struct.unpack_from("<IIB",lib.tagged(hero),80)==(2,8,24)


def import_checkpoint(source,root,output,run,clear):
    """Copy one hero only. Use Import and the first empty CON slot in a fresh library."""
    version=lib.pointer(source)
    if not version or not lib.intact_generation(source/version):
        raise ValueError("A verified Universal generation is required")
    original=lib.read(source,version)
    matches=[k for k,h in original["heroes"].items() if matches_import(h)]
    if len(matches)!=1 or not original["settings"]:
        raise ValueError("Expected one level 24 Dark Elf Shadow Knight and initialized settings")
    hero,=matches
    book=lib.empty()
    book["settings"]=original["settings"]
    book["heroes"][hero]=original["heroes"][hero]
    lib.commit(root,book,"")

    village=Path(__file__).with_name("kelethin-rta.pad").read_text().splitlines()
    rows=village[:7]
    def press(t,key="4000",duration=6):
        rows.extend([f"p1 {t} {key} 128 128 128 128 255 255 1",
                     f"p1 {t+duration} 0000 128 128 128 128 255 255 1"])
    press(300,"0008")
    for tick in (600,700,800,900,1000):
        press(tick)
    press(850,"0010",5)
    press(1200,"1000")
    for tick in range(2350,2700,100):
        press(tick)
    rows.extend(["p1 3332 0000 128 128 255 0 255 255 1",
                 "p1 3350 0000 128 128 255 255 255 255 1"])
    if clear:
        stop=imported_clear(rows,output)
        for tick in range(28150,29100,300):
            press(tick)
        save,end=stop,32400
    else:
        stop,save,end=5855,7455,9800
        rows.extend(line for line in village if line.startswith("p1 ") and 3356<=int(line.split()[1])<stop)
    rows.append(f"p1 {stop} 0000 128 128 128 128 255 255 1")
    press(save+100,"8000")
    for delta in (550,950,1400,1850):
        press(save+delta)
    rows[7:]=sorted(rows[7:],key=lambda line:int(line.split()[1]))
    pad=output/"import.pad"
    pad.write_text("\n".join(rows+[f"e {end}"])+"\n")
    trace=run("import",end+1,["--replay",pad])
    assert "[import-preview]" in trace and "[mc] folder save committed" in trace
    saved=lib.read(root,lib.pointer(root))
    campaign,=saved["runs"].values()
    assert campaign["campaign"]=="con" and campaign["checkpoint"]=="kelethin"
    assert campaign["party"]==[hero] and list(saved["heroes"])==[hero]
    assert lib.tagged(saved["heroes"][hero])[80:89]==lib.tagged(original["heroes"][hero])[80:89]
    return trace


def cleared_return(output):
    """Load the completed village and walk back to Thareil, the lift and the wood elves."""
    campaign=output/"campaign.pad"
    rows=campaign.read_text().splitlines()[:7]
    taps=[(300,"0008",6),(850,"0010",5),(1200,"1000",6),(4100,"0008",6),
          (4300,"0040",6),(4350,"0040",6)]
    for tick in [*range(600,1050,100),*range(2350,3850,100),4450,4870,5200,5600]:
        taps.append((tick,"4000",6))
    for tick,key,duration in sorted(taps):
        rows.extend([f"p1 {tick} {key} 128 128 128 128 255 255 1",
                     f"p1 {tick+duration} 0000 128 128 128 128 255 255 1"])
    rows.append("p1 5974 0000 128 128 1 255 255 255 1")
    for line in campaign.read_text().splitlines():
        a=line.split()
        if a[0]=="p1" and int(a[1])>26200:
            a[1]=str(int(a[1])-26200+6000)
            rows.append(" ".join(a))
    pad=output/"return.pad"
    pad.write_text("\n".join(rows+["e 12100"])+"\n")
    return pad


def verify_greater_route(trace):
    """The wood-elf road must open after the dungeon, without a travel override."""
    stages = ("speech iurd01_001", "inmine1 meshes=", "inmine2 meshes=",
              "nitdung2 meshes=", "village read cleared=1", "Faydark meshes=", "fay2 meshes=")
    cursor = 0
    for stage in stages:
        cursor = trace.index("[campaign] "+stage, cursor)+len(stage)
    assert trace.count("[campaign] fay2 meshes=")==1
    assert trace.count("[mc] folder save committed")==4
    assert "fall recovery" not in trace
    # The entrance has two badgers. Check distinct actors rather than two
    # samples of the same death animation.
    forest, caves = trace.split("[campaign] inmine1 meshes=",1)
    dead = r"\[campaign-actor\] frame=\d+ actor=(\w+) serial=\d+ hp=-[\d.]+ max=[\d.]+ mesh="
    assert len(set(re.findall(dead+r"gobdog\.vif state=20 ",forest)))==2
    chamber = caves.split("[campaign] nitdung2 meshes=",1)[1].split("[campaign] village read",1)[0]
    leader = re.search(r"actor=(\w+) .*mesh=goblin\.vif state=0 xyz=-721\.0,3716\.4,",chamber)
    assert leader and leader[1] in re.findall(dead+r"goblin\.vif state=20 ",chamber)


def greater_checkpoint(source,root,run):
    """Resume a copied, village-cleared US import. Preserve the original world."""
    version = lib.pointer(source)
    if not version or not lib.intact_generation(source/version):
        raise ValueError("Expected a verified Kelethin checkpoint")
    before = lib.read(source,version)
    world, = before["runs"].values()
    hero, = world["party"]
    if (world["campaign"],world["checkpoint"])!=("con","kelethin") or not matches_import(before["heroes"][hero]):
        raise ValueError("Expected the cleared village with the level 24 Dark Elf Shadow Knight")
    shutil.copytree(source/version,root/version)
    (root/"current").write_text(version)
    pad = Path(__file__).with_name("greater-faydark-rta.pad")
    trace = run("greater",59411,["--replay",pad])
    verify_greater_route(trace)
    saved = lib.pointer(root)
    assert saved!=version and lib.intact_generation(root/saved)
    worlds = lib.read(root,saved)["runs"]
    assert sorted(w["checkpoint"] for w in worlds.values())==[
        "faydark1","faydark2","goblin1_f1","goblin1_f2","kelethin"]
    assert all(w["campaign"]=="con" and w["party"]==[hero] for w in worlds.values())
    reload = run("reload",2850,["--press","300:start","--press","600:down:6",
        "--press","670:down:6","--press","750:cross:6","--press","1680:cross:6"])
    assert "[campaign] fay2 meshes=" in reload
    position = re.search(r"frame=58500 player=([-\d.,]+)",trace)[1]
    assert f"frame=2750 player={position}\n" in reload
    assert lib.pointer(root)==saved and lib.pointer(source)==version and lib.intact_generation(source/version)
    print("Greater Faydark cold resume",position)


def forest_checkpoint(source,root,run,*,caves=False):
    """Start at the second torch, either before or after the river briefing."""
    version = lib.pointer(source)
    if not version or not lib.intact_generation(source/version):
        raise ValueError("Expected an intact Greater Faydark library")
    before = lib.read(source,version)
    hero, = before["heroes"]
    count = 7 if caves else 6
    if not matches_import(before["heroes"][hero]) or len(before["runs"])!=count:
        raise ValueError(f"Expected Salogeo's {count}-world US river checkpoint")
    shutil.copytree(source/version,root/version)
    (root/"current").write_text(version)
    def play(name):
        pad = Path(__file__).with_name(name+"-rta.pad")
        end = int(pad.read_text().splitlines()[-1].split()[1])
        return run(name,end+1,["--replay",pad])

    trace = play("orc-caves" if caves else "river-briefing")
    cues = ["koai01_003","duir01_004","duir01_003","iurd01_003","duir01_005","iurd01_004"]
    if caves:
        assert "[campaign] frame=2750 player=-2501.00,2760.20,-132.00" in trace
        assert "[campaign] innovat1 meshes=" in trace
        assert not any("speech "+cue in trace for cue in cues)
    else:
        assert re.findall(r"\[campaign\] speech (\w+)",trace)==cues
        assert trace.index("speech "+cues[-1]) < trace.index("[mc] folder save committed")
    assert trace.count("[mc] folder save committed")==1
    saved = lib.pointer(root)
    assert saved!=version and lib.intact_generation(root/saved)
    worlds = lib.read(root,saved)["runs"]
    assert before["runs"].keys() < worlds.keys() and len(worlds)==count+1
    new, = worlds.keys()-before["runs"].keys()
    assert worlds[new]["campaign"]=="con" and worlds[new]["party"]==[hero]
    if caves:
        assert worlds[new]["checkpoint"]=="orccave1"
        reload = run("orc-reload",2950,["--press","300:start","--press","600:down:6",
            "--press","670:down:6","--press","750:cross:6","--press","1680:cross:6"])
        assert "[campaign] innovat1 meshes=" in reload
        position = re.search(r"frame=8000 player=([-\d.,]+)",trace)[1]
        assert f"frame=2750 player={position}\n" in reload
        assert lib.pointer(root)==saved and lib.pointer(source)==version and lib.intact_generation(source/version)
        print("Orc Caves cold resume",position)
        return
    assert worlds[new]["checkpoint"]=="faydark2"
    revisit = play("river-revisit")
    position = re.search(r"frame=11100 player=([-\d.,]+)",trace)[1]
    assert f"frame=2750 player={position}\n" in revisit
    # Silence only counts if the player actually returned through the gate trigger.
    point = re.search(r"frame=5700 player=([-\d.,]+)",revisit)[1]
    assert math.dist(tuple(map(float,point.split(","))),(-610,1960,-120))<100
    assert not any("speech "+cue in revisit for cue in cues)
    assert lib.pointer(root)==saved and lib.pointer(source)==version
    print("River briefing saved at",position,"and revisited at",point)


def forest_gate_reload(root,run):
    saved = lib.pointer(root)
    assert lib.intact_generation(root/saved)
    pad = Path(__file__).with_name("forest-gate-reload-rta.pad")
    trace = run("forest-gate-reload",int(pad.read_text().splitlines()[-1].split()[1])+1,["--replay",pad])
    assert re.findall(r"\[campaign\] (\w+) meshes=",trace)==["fay2","fay3"]
    assert "frame=2750 player=-2535.54,2771.60,-132.00" in trace
    assert "frame=7100 player=5960.52,-3341.71,-120.00" in trace
    assert lib.pointer(root)==saved and lib.intact_generation(root/saved)
    print("Cold resume through the open gate into the Forest Ruins passed")


def cave_checkpoint(source,root,run,*,gate=False,return_forest=False):
    version = lib.pointer(source)
    if not version or not lib.intact_generation(source/version):
        raise ValueError("Expected an intact Orc Caves library")
    before = lib.read(source,version)
    hero, = before["heroes"]
    if not matches_import(before["heroes"][hero]) or len(before["runs"])!=8:
        raise ValueError("Expected Salogeo's eight-world US first-floor checkpoint")
    shutil.copytree(source/version,root/version)
    (root/"current").write_text(version)
    pad = Path(__file__).with_name("orc-depths-rta.pad")
    if gate:
        # The gate branch heads directly to the stairs instead of the second torch.
        tail = pad.with_name("orc-gate-rta.pad.inc").read_text().splitlines()
        rows = pad.read_text().splitlines()
        split = next(i for i,row in enumerate(rows) if row.startswith("p1 "+tail[0].split()[1]+" "))
        if return_forest:
            tail = tail[:-1]+pad.with_name("forest-return-rta.pad.inc").read_text().splitlines()
        pad = root.parent/"orc-gate.pad"
        pad.write_bytes(("\n".join(rows[:split]+tail)+"\n").encode("ascii"))
    end = int(pad.read_text().splitlines()[-1].split()[1])
    trace = run("orc-gate" if gate else "orc-depths",end+1,["--replay",pad])
    assert trace.index("innovat1 meshes=")<trace.index("speech elgo01_006")<trace.index("speech elgo01_007")<trace.index("innovat2 meshes=")
    if gate:
        maps = ["innovat1","innovat2","boar1","fire4","boar1"]
        if return_forest:
            maps.extend(["innovat2","innovat1","fay2","fay3"])
        assert re.findall(r"\[campaign\] (\w+) meshes=",trace)==maps
        assert "frame=53400 player=-6856.38,-5468.98,3.85" in trace
        assert "frame=53600 player=-6864.56,-5212.21,0.00" in trace
        if return_forest:
            assert trace.count("[mc] folder save committed")==1
            assert "frame=89900 player=-2535.54,2771.60,-132.00" in trace
            assert "frame=99300 player=5960.52,-3341.71,-120.00" in trace
            worlds = lib.read(root,lib.pointer(root))["runs"]
            assert before["runs"].keys() < worlds.keys()
            new, = worlds.keys()-before["runs"].keys()
            assert worlds[new]["checkpoint"]=="faydark2"
            assert worlds[new]["campaign"]=="con" and worlds[new]["party"]==[hero]
            forest_gate_reload(root,run)
        else:
            assert lib.pointer(root)==version
        assert lib.pointer(source)==version and lib.intact_generation(source/version)
        print("Forest gate scene and return to Orc Caves 3 passed")
        return
    assert trace.count("[mc] folder save committed")==1
    saved = lib.pointer(root)
    assert saved!=version and lib.intact_generation(root/saved)
    worlds = lib.read(root,saved)["runs"]
    assert before["runs"].keys() < worlds.keys()
    new, = worlds.keys()-before["runs"].keys()
    assert worlds[new]["campaign"]=="con" and worlds[new]["party"]==[hero]
    assert worlds[new]["checkpoint"]=="orccave2"
    position = re.search(r"frame=20000 player=([-\d.,]+)",trace)[1]
    reload = run("depths-reload",3001,["--press","300:start","--press","600:down:6",
        "--press","670:down:6","--press","750:cross:6","--press","1680:cross:6"])
    assert "innovat2 meshes=" in reload and f"frame=2750 player={position}\n" in reload
    assert lib.pointer(root)==saved and lib.pointer(source)==version and lib.intact_generation(source/version)
    print("Orc Caves 2 cold resume",position)


def check(iso, assets, output,source=None,clear=False,greater=None,river=None,orc=None,depths=None,gate=None,return_forest=False):
    assert rta_profile.identify(iso)["game"]=="rta"
    game=ENGINE/"build/native-rta"/("ps2run.exe" if os.name=="nt" else "ps2run")
    env=checkpoint_environment("rta",output)
    root=output/"Universal"
    env.update(RTA_CON_ASSETS=str(assets),RTA_CON_LIBRARY=str(root),
               RTA_CON_ROUTE_CHECKPOINTS="1",RTA_CON_TRAVEL="")

    def run(name,end,keys):
        os.environ.update(RTA_LIBRARY_SESSION=lib.identifier(),RTA_LIBRARY_BASE=lib.prepare(root,launcher=True))
        log=output/(name+".log")
        with log.open("wb") as stream:
            subprocess.run([game,"--disc",iso,"--game-dir","games/rta","--memcard",root/"session",
                            "--no-record","--frames",str(end),*keys],cwd=ENGINE,check=True,
                           stdout=stream,stderr=subprocess.STDOUT,timeout=2400)
        text=log.read_text(errors="replace")
        assert "[campaign] card=kelethin" in text
        assert not any(s in text for s in ("unmapped","fall recovery","folder save failed"))
        # Normal transitions and cold loads also use the shared terrain loader.
        # RTA_CON_TRAVEL stays empty. Only the last map uses this loader here.
        visits = re.findall(r"\[travel\] visiting (\S+)",text)
        expected = ["faydark2"] if greater or river else []
        if orc:
            expected = ["orccave1"] if name=="orc-reload" else ["faydark2","orccave1"]
        if depths or gate:
            expected = [] if name=="depths-reload" else ["orccave1"]
        if return_forest:
            expected = ["faydark2","faydark3"]
            if name=="orc-gate":
                expected = ["orccave1","orccave1"]+expected
        assert visits == expected, visits
        return text

    with patch.dict(os.environ,env):
        if depths or gate:
            return cave_checkpoint(depths or gate,root,run,gate=bool(gate),return_forest=return_forest)
        if river or orc:
            return forest_checkpoint(river or orc,root,run,caves=bool(orc))
        if greater:
            return greater_checkpoint(greater,root,run)
        if source:
            imported=import_checkpoint(source,root,output,run,clear)
        elif not lib.pointer(root):
            prefix,_,_=campaign_inputs(output,"rta")
            pad,_=faydark_inputs(prefix)
            stop=129465
            rows=[s for s in pad.read_text().splitlines() if not s.startswith("e ") and
                  (not s.startswith("p1 ") or int(s.split()[1])<stop)]
            for dt,key in ((0,"0000"),(100,"8000"),(550,"4000"),(950,"4000"),(1400,"4000"),(1850,"4000")):
                rows.extend([f"p1 {stop+dt} {key} 128 128 128 128 255 255 1",
                             f"p1 {stop+dt+6} 0000 128 128 128 128 255 255 1"])
            pad.write_text("\n".join(rows+[f"e {stop+2350}"])+"\n")
            trace=run("walk",stop+2351,["--replay",pad])
            assert "[campaign] village read cleared=1" in trace
            assert "[mc] folder save committed" in trace
        version=lib.pointer(root)
        book=lib.read(root,version)
        key,=book["runs"]
        assert book["runs"][key]["checkpoint"]==("kelethin" if source else "faydark1")
        keys=["--press","300:start"]
        for t,button in ([(i,"cross") for i in range(600,1050,100)]+[(850,"up:5"),(1200,"triangle:6")]+
                         [(i,"cross:6") for i in range(2350,3850,100)]+
                         [(4100,"start"),(4300,"down"),(4350,"down"),(4450,"cross"),(4870,"cross"),(5200,"cross"),(5600,"cross")]):
            keys.extend(["--press",f"{t}:{button}"])
        if clear:
            from con_entry import goblin_count
            with tempfile.TemporaryDirectory(dir=output) as temp, patch.dict(os.environ,
                    PS2_CAPTURE_AOT_DIR=temp,PS2_CAPTURE_AOT_FRAMES="5900",PS2_CAPTURE_AOT_BASES="0x1000000"):
                trace=run("reload",12101,["--replay",cleared_return(output)])
                assert goblin_count(temp,5900)==0
                assert trace.index("speech thar01_006")<trace.index("Faydark meshes=")<trace.index("speech iurd01_001")
        else:
            trace=run("reload",6801,keys)
        assert lib.pointer(root)==version
        if source:
            assert trace.count("[campaign] village read")==2
            positions=[re.search(rf"\[campaign\] frame={tick} player=([-\d.,]+)",log)[1]
                       for tick,log in ((30500 if clear else 8000,imported),(5200,trace))]
            assert positions[0]==positions[1]
            print("Imported Shadow Knight cold resume",positions[0])
        else:
            pos=verify_resume((output/"walk.log").read_text(errors="replace"),trace)
            print("Lesser Faydark cold resume",pos)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--keep-artifacts", action="store_true", help="Keep successful trial files")
    parser.add_argument("iso",type=Path)
    parser.add_argument("assets",type=Path)
    parser.add_argument("--import-from",type=Path,
                        help="Test a copied level 24 Dark Elf Shadow Knight at the first village savepoint")
    parser.add_argument("--clear",action="store_true",help="Clear Kelethin before saving the imported hero")
    parser.add_argument("--greater-from",type=Path,
                        help="Replay the US mine and Greater Faydark route from the isolated village clear")
    parser.add_argument("--river-from",type=Path,
                        help="Replay the US river briefing from the second torch before meeting the commander")
    parser.add_argument("--orc-from",type=Path,
                        help="Enter the Orc Caves from the post-briefing US second torch and cold-load a new slot")
    parser.add_argument("--depths-from",type=Path,help="Replay Elgoain and cold-load Orc Caves 2 from an isolated US first-floor save")
    parser.add_argument("--gate-from",type=Path,help="Open the forest gate from the same isolated US first-floor save")
    parser.add_argument("--return-to-forest",action="store_true",help="Extend --gate-from through a Greater Faydark save and both gate crossings")
    args=parser.parse_args()
    if args.return_to_forest and not args.gate_from:
        parser.error("--return-to-forest requires --gate-from")
    if sum(map(bool,(args.gate_from,args.depths_from,args.orc_from,args.river_from,args.greater_from,args.import_from)))>1:
        parser.error("Choose one starting library")
    if args.clear and not args.import_from:
        parser.error("--clear requires --import-from")
    # Later stages cold-load the Universal library from the preceding stage.
    with trial_directory(ENGINE/"build", "road-checkpoint-", args.keep_artifacts,
                         preserve=("Universal",)) as folder:
        print(folder,flush=True)
        check(args.iso.resolve(),args.assets.resolve(),folder,args.import_from,args.clear,args.greater_from,args.river_from,args.orc_from,args.depths_from,args.gate_from,args.return_to_forest)
