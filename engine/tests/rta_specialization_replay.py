"""Inspect Skills in a disposable directory using the native_scene Iksar hub fixture.

Run with a built RTA disc image path and a new directory for the screenshots.
The captures show Class, chooser, preview, confirmation, Fire, Class again, then Fire.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]


def replay(iso, output):
    # Both hub fixtures are Iksar. Use distinct native donors outside the
    # ordinary tree so an accidental return to the base layout is visible.
    import sys
    sys.path.insert(0, str(ENGINE / "scripts"))
    import rta_profile
    profile = next(p for p in rta_profile.catalog() if p["size"] == iso.stat().st_size)
    game = profile["game"]
    region, start = {"rta": ("USA", 8400), "rta-eu-101": ("Europe", 9400)}[game]
    runner = ENGINE / "build" / ("native-" + game) / ("ps2run.exe" if os.name == "nt" else "ps2run")
    state = ENGINE / "build" / ("p6-frame-" + region) / "hub.state"
    output.mkdir(parents=True)
    shots = (290, 330, 390, 460, 550, 610, 670)
    with tempfile.TemporaryDirectory(dir=output) as scratch:
        args = [runner, "--disc", iso, "--game-dir", "games/" + game,
                "--memcard", Path(scratch) / "test.ps2", "--no-record", "--load-state", state,
                "--frames", str(start + 690), "--frame-every", "20000", "--frames-dir", output]
        for delta in shots:
            args.extend(["--frame-at", str(start + delta)])
        for delta, key in ((20, "select"), (140, "r1"), (170, "r1"), (200, "r1"),
                           (230, "r1"), (260, "r1"), (310, "r3"), (360, "cross"),
                           (420, "cross"), (480, "right"), (520, "cross"), (580, "r3"), (640, "r3")):
            args.extend(["--press", f"{start+delta}:{key}:5"])
        data = ("~z,1,6,1,46697265,5370656369616C697A6520696E2046697265,test.a;"
                "z,2,6,1,496365,,test.b;t,257,254,17,24,0;t,258,256,17,24,0")
        env = dict(os.environ, RTA_SAVES=scratch, PS2_NO_LOG_COPY="1", RTA_VISUAL="97744",
                   RTA_CONTENT="1", RTA_CONTENT_V1=data, RTA_ITEM_NAMES="")
        with (output / "replay.log").open("wb") as log:
            subprocess.run(args, cwd=ENGINE, env=env, check=True, timeout=240,
                           stdout=log, stderr=subprocess.STDOUT)
    for delta in shots:
        path = output / f"frame_{start+delta:05}.ppm"
        if not path.is_file():
            raise RuntimeError(f"Missing capture {path}")
        print(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    replay(options.iso.resolve(), options.output.resolve())
