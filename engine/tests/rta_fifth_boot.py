"""Prepare a disposable offline RTA US hub with four standard player seats."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]
TICK = 22800


def inputs():
    yield "300:start"
    for frame in range(600,1400,100):
        yield f"{1140 if frame==1100 else frame}:cross"
    for frame in (1050,1080,1110):
        yield f"{frame}:down:5"
    # Follow native_scene's two-player handoff for seats 2 through 4.
    for seat in range(1,5):
        offset = (seat-1)*4800
        if seat>1:
            for frame in (1000,1030):
                yield f"{frame+offset}:p{seat}:right:5"
        for start, stop, step, key in (
            (1400,2000,100,"cross"),(2000,2200,10,"right:5"),
            (2300,2500,100,"cross"),(2500,2650,22,"right:6"),
            (2700,2830,22,"down:6"),(2900,2910,10,"right:7"),
            (3000,3700,100,"cross"),(3850,4400,12,"right:5"),
            (4500,5200,100,"cross"),(5300,5310,10,"up"),
            (5400,5410,10,"left"),(5500,5600,100,"cross")):
            for frame in range(start,stop,step):
                yield f"{frame+offset}:p{seat}:{key}"
        if seat<4:
            yield f"{5600+offset}:p{seat}:cross"
    for frame in range(20000,22600,100):
        yield f"{frame}:p{4 if frame<21000 else 1}:cross"


def prepare(iso, output, runner, capture):
    output.parent.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as work:
        scratch=Path(work)
        state=scratch/"hub.state"
        args=[runner,"--disc",iso,"--game-dir","games/rta","--memcard",scratch/"test.ps2",
              "--no-record","--quick-dir",scratch,"--frames",str(TICK+2),
              "--save-state",f"{TICK}:{state}"]
        for press in inputs():
            args.extend(("--press",press))
        if capture:
            args.extend(("--frames-dir",output.parent,"--frame-every","500","--frame-at",str(TICK)))
        env={k:v for k,v in os.environ.items() if not k.startswith(("RTA_","PS2_"))}
        env.update(RTA_SAVES=work, RTA_READONLY="1", PS2_NO_LOG_COPY="1", RTA_ENGINE_STATS="1",
                   RTA_NATIVE_MESH="1", RTA_TERRAIN_PASS="native-only", RTA_VISUAL="65552")
        log=output.with_suffix(".log")
        with log.open("wb") as stream:
            subprocess.run(args,cwd=ENGINE,env=env,stdout=stream,stderr=subprocess.STDOUT,
                           check=True,timeout=600)
        if b"[roster] players=4" not in log.read_bytes():
            raise RuntimeError(f"Four-player hub did not load. See {log}")
        state.replace(output)
        print(output)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iso",type=Path,required=True)
    parser.add_argument("--output",type=Path,required=True)
    parser.add_argument("--runner",type=Path,default=ENGINE/"build/native-rta/ps2run.exe")
    parser.add_argument("--capture",action="store_true")
    options=parser.parse_args()
    prepare(options.iso.resolve(),options.output.resolve(),options.runner.resolve(),options.capture)
