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


def check(iso, assets, output):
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
        if not lib.pointer(root):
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
        assert book["runs"][key]["checkpoint"]=="faydark1"
        keys=["--press","300:start"]
        for t,button in ([(i,"cross") for i in range(600,1050,100)]+[(850,"up:5"),(1200,"triangle:6")]+
                         [(i,"cross:6") for i in range(2350,3850,100)]+
                         [(4100,"start"),(4300,"down"),(4350,"down"),(4450,"cross"),(4870,"cross"),(5200,"cross"),(5600,"cross")]):
            keys.extend(["--press",f"{t}:{button}"])
        trace=run("reload",6801,keys)
        pos=verify_resume((output/"walk.log").read_text(errors="replace"),trace)
        assert lib.pointer(root)==version
        print("Lesser Faydark cold resume",pos)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso",type=Path)
    parser.add_argument("assets",type=Path)
    args=parser.parse_args()
    folder=Path(tempfile.mkdtemp(prefix="road-checkpoint-",dir=ENGINE/"build")).resolve()
    print(folder,flush=True)
    check(args.iso.resolve(),args.assets.resolve(),folder)
