"""Exercise ordered RTA/CON edition pairs against the local Rooms relay."""
import argparse
import itertools
import os
from pathlib import Path
import subprocess
from concurrent.futures import ThreadPoolExecutor

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "engine/build"
PAIRS = ("uu", "ue", "eu", "ee")  # RTA first, then CON


def play(case):
    env = {k:v for k,v in os.environ.items() if not k.startswith(("RTA_DISC_", "RTA_TEST_CON_"))}
    cmd = ["dotnet", "Tests/RoomTests/bin/Release/net10.0/RoomTests.dll",
           "--game", "--party-pair", "--launcher-defaults", "--native-con", "--con-smoke"]
    for seat, (rta, con) in zip(("host","guest"), (case[:2], case[2:])):
        if rta == "e":
            cmd.append("--eu-"+seat)
        if con == "e":
            cmd.append("--con-eu-"+seat)
        cache = BUILD / "con-assets" / ("rta-eu-101" if rta=="e" else "rta") / ("con-eu" if con=="e" else "con-us")
        folder = cache / (cache/"current").read_text().strip()
        if folder.parent != cache or not (folder/"campaign.txt").is_file():
            raise ValueError(f"Missing prepared assets for {case}")
        env["RTA_TEST_CON_"+seat.upper()] = str(folder)
    log = BUILD / f"mix-{case}.log"
    with log.open("wb") as out:
        result = subprocess.run(cmd, cwd=ROOT, env=env, stdout=out, stderr=subprocess.STDOUT, timeout=600)
    print(case, "PASS" if not result.returncode else f"FAIL {log}", flush=True)
    return result.returncode


if __name__ == "__main__":
    cases = [a+b for a,b in itertools.product(PAIRS, repeat=2)]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("pairs", nargs="*")
    args = parser.parse_args()
    if not set(args.pairs).issubset(cases):
        parser.error("Use four letters, e.g. ueeu for US/EU hosting EU/US")
    with ThreadPoolExecutor(args.jobs) as pool:
        raise SystemExit(int(any(list(pool.map(play,args.pairs or cases)))))
