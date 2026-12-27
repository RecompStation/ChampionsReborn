"""Walk through the normal US campaign to the Lesser Faydark savepoint."""
import argparse
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parent))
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


def import_checkpoint(source,root,output,run,clear):
    """Copy one hero only. Use Import and the first empty CON slot in a fresh library."""
    version=lib.pointer(source)
    if not version or not lib.intact_generation(source/version):
        raise ValueError("A verified Universal generation is required")
    original=lib.read(source,version)
    matches=[k for k,h in original["heroes"].items()
             if lib.tagged(h)[80:89]==bytes([2,0,0,0,8,0,0,0,24])]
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


def check(iso, assets, output,source=None,clear=False):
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
        assert not any(s in text for s in ("unmapped","fall recovery","folder save failed","[travel] visiting"))
        return text

    with patch.dict(os.environ,env):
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
    parser.add_argument("iso",type=Path)
    parser.add_argument("assets",type=Path)
    parser.add_argument("--import-from",type=Path,
                        help="Test a copied level 24 Dark Elf Shadow Knight at the first village savepoint")
    parser.add_argument("--clear",action="store_true",help="Clear Kelethin before saving the imported hero")
    args=parser.parse_args()
    if args.clear and not args.import_from:
        parser.error("--clear requires --import-from")
    folder=Path(tempfile.mkdtemp(prefix="road-checkpoint-",dir=ENGINE/"build")).resolve()
    print(folder,flush=True)
    check(args.iso.resolve(),args.assets.resolve(),folder,args.import_from,args.clear)
