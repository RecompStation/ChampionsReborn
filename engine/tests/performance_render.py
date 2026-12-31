"""Threaded US combat measurements. Run captures separately from real presentation."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from performance_combat import BLOOD, ENGINE, digest, distribution
from performance_replay import summary


def analyze(log, start, end):
    updates = list(re.finditer(r"\[update-time\] (\d+) (\d+) (\d+)", log))
    first = next((i for i, m in enumerate(updates) if int(m[2]) == start), None)
    if first is None or [int(m[2]) for m in updates[first:]] != list(range(start, end+1)):
        raise ValueError("Incomplete update sequence")
    stats, ticks = summary(log, first)
    stats["cycles_hash"] = digest(str(ticks).encode())
    body = log[updates[first].start():]
    timings = {}
    for kind, name, ms in re.findall(r"\[(cpu|gpu)-pass\] (\S+) ([\d.]+) ms", body):
        timings.setdefault(kind+"_"+name, []).append(float(ms))
    transfers = re.findall(r"\[cpu-gpu\] ([\d.]+) ([\d.]+) [^\n]*?geometry=(\d+)/(\d+)", body)
    if transfers:
        timings["host_transfer"] = [float(v)+float(a) for v, a, _, _ in transfers]
        stats["geometry_bytes"] = sum(int(t[2]) for t in transfers)
        stats["geometry_requested"] = sum(int(t[3]) for t in transfers)
    stats["passes_ms"] = {k: distribution(v) for k, v in timings.items()}
    waits = re.findall(r"\[wait-stats\] f\d+ [^\n]*?emulation thread waits ([\d.]+) ms/frame "
                       r"[^\n]*?window thread busy (\d+) %", body)
    if waits:
        stats["emulation_wait_ms"] = distribution(float(w) for w, _ in waits)
        stats["window_busy_percent"] = distribution(int(b) for _, b in waits)
    cpu = re.findall(r"\[wait-stats\]   emulation thread: ([\d.]+) ms/frame", body)
    if cpu:
        stats["emulation_cpu_ms"] = distribution(map(float, cpu))
    stats["dimensions"] = sorted(set(re.findall(r"\[cpu-scene\] \d+ \d+ \d+ \d+ (\d+ \d+)", body)))
    if stats["failed_presents"] or not stats["adapter"] or not stats["build_ms"]:
        raise ValueError("Missing threaded renderer or failed surface return")
    return stats


def trial(opts, runner, folder):
    con = bool(opts.con)
    start = 9000 if con else 3100
    end = 10526 if con else (3701 if opts.short else 4926)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("RTA_", "PS2_"))}
    folder.mkdir(parents=True)
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        root = Path(tmp)
        saves = root/"saves"
        env.update(PS2_NO_LOG_COPY="1", RTA_SAVES=str(saves), PS2_KEYS=str(root/"keys.ini"),
                   RTA_VISUAL="1275280856" if opts.enhanced else "65552", RTA_TEXT="1",
                   RTA_NATIVE_SCENE="1", RTA_NATIVE_MESH="1", RTA_TERRAIN_PASS="native-only",
                   PS2_GPU_BACKEND=opts.backend, RTA_PACING_TRACE="1", RTA_PASS_PROFILE="1",
                   SDL_AUDIODRIVER="dummy", PS2_THREADS="1")
        if opts.enhanced:
            env.update(RTA_GEOMETRY="3", PS2_SCALE="2")
        if opts.waits:
            env.update(PS2_QUEUE_STATS="1", PS2_WAIT_STATS="1", PS2_CORES="1")
        if opts.unlimited:
            env["PS2_NO_LIMIT"] = "1"
        args = [runner.resolve(), "--disc", opts.iso.resolve(), "--game-dir", "games/rta",
                "--memcard", root/"card.ps2", "--quick-dir", root, "--no-record", "--frames", str(end)]
        if opts.capture:
            args.extend(["--frames-dir", root, "--frame-every", "99999"])
            for t in range(end-25, end-1):
                args.extend(["--frame-at", str(t)])
        else:
            args.append("--window")
        if con:
            saves.mkdir()
            env.update(RTA_LIVE="0", RTA_READONLY="1", RTA_ISO_TEXTURES="0",
                       RTA_CON_ASSETS=str(opts.con.resolve()))
            pad = (ENGINE/"tests/kelethin-rta.pad").read_text().splitlines()
            events = [line for line in pad if not line.startswith("e ") and
                      (line.split()[0] not in ("p1", "p2", "p3", "p4") or int(line.split()[1]) <= end)]
            (root/"fight.pad").write_text("\n".join([*events, f"e {end}", ""]))
            args.extend(["--replay", root/"fight.pad"])
        else:
            pointer = (opts.progress/"current").read_text().strip()
            if not pointer.isdecimal():
                raise ValueError("Expected a numbered Progress snapshot")
            shutil.copytree(opts.progress/pointer, saves/pointer)
            (saves/"current").write_text(pointer)
            args.extend(["--load-state", opts.blood.resolve(), "--rtc", "1798222056",
                         "--axis", "3880:ly:0:122"])
            for key in BLOOD[-4:]:
                args.extend(["--press", key])
        path = folder/"run.log"
        with path.open("wb") as log:
            subprocess.run(args, env=env, cwd=ENGINE, stdout=log, stderr=subprocess.STDOUT,
                           timeout=600, check=True)
        stats = analyze(path.read_text(errors="replace"), start, end)
        expected_api = "Vulkan" if opts.backend == "vulkan" else "Direct3D 12"
        expected_size = "1280 894" if opts.enhanced else "640 447"
        if not stats["adapter"][0].startswith(expected_api) or stats["dimensions"] != [expected_size]:
            raise ValueError(f"Unexpected renderer or pass size in {path}")
        if opts.capture:
            images = {p.name: digest(p.read_bytes()) for p in root.glob("*.ppm")}
            if len(images) != 24:
                raise ValueError("Incomplete capture set")
            stats["images"] = images
        elif not stats["advancing"]:
            raise ValueError("Missing advancing frames")
        (folder/"stats.json").write_text(json.dumps(stats, indent=2))
        print(folder.name, stats["build_ms"], stats["advancing_fps"], flush=True)
        return stats


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("iso", "baseline", "candidate", "output"):
        p.add_argument(name, type=Path)
    route = p.add_mutually_exclusive_group(required=True)
    route.add_argument("--blood", type=Path, help="US Blood1 checkpoint at tick 2700")
    route.add_argument("--con", type=Path, help="prepared US Kelethin asset directory")
    p.add_argument("--progress", type=Path, help="matching Blood1 Progress folder")
    p.add_argument("--pairs", type=int, default=5)
    p.add_argument("--backend", choices=["dx12", "vulkan"], default="dx12")
    p.add_argument("--capture", action="store_true", help="offscreen image parity instead of window timing")
    p.add_argument("--enhanced", action="store_true", help="2x scale and enhanced effects")
    p.add_argument("--short", action="store_true", help="short Blood1 window")
    p.add_argument("--waits", action="store_true", help="extra queue and wait counters")
    p.add_argument("--unlimited", action="store_true", help="diagnostic throughput run without clock pacing")
    opts = p.parse_args()
    if opts.pairs < 1 or (opts.blood and not opts.progress) or (opts.short and opts.con):
        p.error("Use a positive pair count and matching route arguments")
    reference = None
    for i in range(opts.pairs):
        for label in ("baseline", "candidate")[::1 if i%2 == 0 else -1]:
            folder = opts.output.resolve()/f"{i}-{label}"
            result = trial(opts, getattr(opts, label), folder)
            if reference is None:
                reference = result
            for key in ("cycles_hash", "images", "adapter", "dimensions"):
                if reference.get(key) != result.get(key):
                    raise ValueError(f"{folder} diverged in {key}")


if __name__ == "__main__":
    main()
