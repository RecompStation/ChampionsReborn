"""Cold-load a retained RoomTests CON guest save through the native menu."""
import argparse
import math
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parent))
from con_entry import ENGINE, native_scene, rta_profile
import rta_library as lib


def check(iso, trial):
    game=rta_profile.identify(iso)["game"]
    folder=trial.resolve()/"peer1"
    root=folder/"Universal"
    assert folder.parent.parent==(ENGINE/"games/rta/room-tests").resolve()
    assert folder.parent.name.startswith("lobby-") and root.resolve()==root
    version=lib.pointer(root)
    assert version
    env=native_scene.kelethin_environment(folder)
    env.update(RTA_LIBRARY_GAME=game,RTA_SAVES=str(root),RTA_CON_CHECKPOINTS="1",
               RTA_CON_ROUTE_CHECKPOINTS="1",RTA_CON_TEST_HUB="",RTA_READONLY="0",
               RTA_CONTENT_HASH=lib.sha(b"1|"),RTA_CONTENT_V1="1|",RTA_NATIVE_MESH="1",
               RTA_LIBRARY_BASE=version,RTA_LIBRARY_SESSION=lib.identifier())
    with patch.dict(os.environ,env):
        book=lib.read(root,version)
        key,=book["runs"]
        hero,=book["heroes"]
        run=book["runs"][key]
        assert run["party"]==[hero] and run["checkpoint"]=="kelethin"
        if "native_write" in book:
            receipt=book["native_write"]
            assert receipt["hero"]==hero and receipt["binding"][2:4]==[2,True]
        else:  # Retained legacy two-player fixture.
            assert run["shared_guest"]==hero and book["guest_write"]["seat"]==1
        card=lib.con_slot(book,key)
        assert len(lib.seats(card))==1
        host=folder.parent/"peer0"/"Universal"
        if host.exists():
            assert host.resolve()==host
            leader=lib.read(host,lib.pointer(host))
            host_run,=leader["runs"]
            host_hero,=leader["heroes"]
            shared=lib.con_slot(leader,host_run)
            assert len(lib.seats(shared))==1 and host_hero!=hero
            assert shared[lib.FIRST:lib.FIRST+20]!=card[lib.FIRST:lib.FIRST+20]
            # Room and difficulty, then the script variables and world
            # records following the four reserved character rows.
            assert shared[:20]==card[:20] and shared[0x6c:0x70]==card[0x6c:0x70]
            assert shared[0x13418:]==card[0x13418:], "Joint world records differ"
        expected=struct.unpack_from("<3f",card,lib.FIRST-12)
        eu=game!="rta"
        picker=1550 if eu else 850
        delay=1000 if eu else 0
        runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
        with tempfile.TemporaryDirectory(dir=folder) as temp:
            args=[runner,"--disc",iso,"--game-dir","games/"+game,"--no-record",
                  "--memcard",Path(temp)/"card","--frames",str(6401+delay),"--press","300:start"]
            for t in range(600,picker+200,100):
                args.extend(["--press",f"{t}:cross"])
            args.extend(["--press",f"{picker}:up:5","--press",f"{picker+350}:triangle:6"])
            for t in range(picker+1500,picker+3000,100):
                args.extend(["--press",f"{t}:cross:6"])
            for t,button in [(4100,"start"),(4300,"down"),(4350,"down"),(4450,"cross"),
                             (4870,"cross"),(5200,"cross"),(5600,"cross")]:
                args.extend(["--press",f"{t+delay}:{button}:6"])
            if eu:
                args.extend(["--press",f"{4730+delay}:left:6"])
            with (folder/"solo.log").open("wb") as output:
                subprocess.run(args,cwd=ENGINE,stdout=output,stderr=subprocess.STDOUT,check=True,timeout=300)
        log=(folder/"solo.log").read_text(errors="replace")
        assert log.count("[campaign] village read")==2
        resumed=log.rsplit("[campaign] village read",1)[1]
        position=re.search(r"\[campaign\] frame=\d+ player=([-\d.,]+)",resumed)
        assert position and math.dist(expected,tuple(map(float,position[1].split(","))))<1
        assert "[roster] players=1 attachments=" in resumed and "[roster] players=2" not in log
        assert "unmapped" not in log and "fall recovery" not in log
        assert lib.pointer(root)==version
        print(game,"guest checkpoint reloaded solo without changing the library")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso",type=Path)
    parser.add_argument("trial",type=Path)
    options=parser.parse_args()
    check(options.iso.resolve(),options.trial)
