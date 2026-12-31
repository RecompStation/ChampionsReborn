"""Offline US solo combat comparison. All save writes go to disposable copies."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from performance_replay import intervals
from performance_hubs import ENGINE, distribution

BLOOD = ("300:start", "600:down", "660:down", "730:cross", "1150:down", "1250:cross",
         "1470:cross", "1700:cross", "2200:cross", "3050:cross:120", "3300:cross:100",
         "3700:cross:120", "4050:cross:560")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def comparable_card_region(data, start, stop):
    # Kelethin retains the freshly formatted card's creation time in a
    # directory entry. rta_saves.load uses host time even with a fixed RTC.
    # Accept only an actual mcformat.tod value from this process interval.
    offset = 0x4f95c0 - 0x4d8000
    for second in range(start, stop+1):
        t = time.localtime(second)
        stamp = struct.pack("<xBBBBBH", t.tm_sec, t.tm_min, t.tm_hour, t.tm_mday, t.tm_mon, t.tm_year)
        if data[offset:offset+8] == stamp:
            return data[:offset] + bytes(8) + data[offset+8:]
    raise ValueError("Unexpected US Kelethin memory card timestamp")


def trial(game, runner, options, folder, checkpoint=None, seed=False):
    con = game == "con"
    start, end = (9000, 10500) if con else (3100, 4900)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PS2_", "RTA_"))}
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        root = Path(tmp)
        saves = root / "Progress"
        saves.mkdir()
        env.update(RTA_SAVES=str(saves), RTA_ENGINE_STATS="1", RTA_PASS_PROFILE="1",
                   RTA_PACING_TRACE="1", PS2_KEYS=str(root/"keys.ini"), PS2_NO_LOG_COPY="1",
                   RTA_NATIVE_SCENE="1", RTA_NATIVE_MESH="1", RTA_TERRAIN_PASS="native-only",
                   RTA_TEXT="1", RTA_VISUAL="65552", RTA_SKILL_TRACE="1",
                   PS2_CAPTURE_AOT_DIR=tmp, PS2_CAPTURE_AOT_BASES="0x630000,0x4d8000",
                   PS2_CAPTURE_AOT_FRAMES=str(end+1))
        if options.profile:
            env.update(PS2_PROFILE=str(folder/"cpu.prof"), PS2_PROFILE_FROM=str(start),
                       PS2_PROFILE_TO=str(end), PS2_INTERP_STATS="1", PS2_INTERP_PROFILE="1",
                       RTA_PARTICLE_STATS="1")
        args = [runner.resolve(), "--disc", options.iso.resolve(), "--game-dir", "games/rta",
                "--no-record", "--quick-dir", root, "--memcard", root/"card.ps2",
                "--frames-dir", root, "--frame-every", "99999", "--frames", str(end+26)]
        if con:
            env.update(RTA_CON_ASSETS=str(options.con.resolve()), RTA_LIVE="0",
                       RTA_ISO_TEXTURES="0", RTA_READONLY="1")
            # A frame limit before the recording's end is a failed replay.
            # Retain the exact clock and pad events through the last capture.
            recording = (ENGINE/"tests/kelethin-rta.pad").read_text().splitlines()
            replay = root/"fight.pad"
            prefix = [line for line in recording if not line.startswith("e ") and
                      (line.split()[0] not in ("p1", "p2", "p3", "p4") or int(line.split()[1]) <= end+26)]
            replay.write_text("\n".join([*prefix, f"e {end+26}", ""]))
            args.extend(["--replay", replay])
        else:
            pointer = (options.rta/"current").read_text().strip()
            if not pointer.isdecimal():
                raise ValueError("Expected a numbered US Progress snapshot")
            shutil.copytree(options.rta/pointer, saves/pointer)
            (saves/"current").write_text(pointer)
            args.extend(["--rtc", "1798222056", "--axis", "3880:ly:0:122"])
            for press in BLOOD:
                args.extend(["--press", press])
        if checkpoint is not None:
            if seed:
                args.extend(["--save-state", f"2700:{checkpoint}"])
            else:
                args.extend(["--load-state", checkpoint])
        for frame in range(end+1, end+25):
            args.extend(["--frame-at", str(frame)])
        path = folder/"run.log"
        launched = int(time.time())
        with path.open("wb") as log:
            subprocess.run(args, cwd=ENGINE, env=env, stdout=log, stderr=subprocess.STDOUT,
                           timeout=600, check=True)
        log = path.read_text(errors="replace")
        marker = "[campaign] selected=con" if con else "[terrain] gameplay area=31646f6f6c62 "
        if marker not in log or f"stopped after {end+26} frames," not in log or "Traceback" in log:
            raise ValueError(f"Check campaign, saves and runner in {path}")
        rows = [m for m in re.finditer(r"\[update-time\] (\d+) (\d+) (\d+)", log)
                if start <= int(m[2]) <= end]
        if [int(m[2]) for m in rows] != list(range(start, end+1)):
            raise ValueError(f"Missing combat updates in {path}")
        body = log[rows[0].start():rows[-1].start()]
        if "[cpu-scene]" in body or re.search(r"rejected=[1-9]|native-incomplete|native-fallback", body):
            raise ValueError(f"Unexpected capture or missing geometry in {path}")
        passes = {}
        for name, ms in re.findall(r"\[cpu-pass\] (\w+) ([\d.]+) ms", body):
            passes.setdefault(name, []).append(float(ms))
        if len(passes.get("objects", [])) != end-start:
            raise ValueError(f"Missing object timings in {path}")
        files = {}
        raw = {}
        for p in root.iterdir():
            if p.suffix not in (".ppm", ".bin"):
                continue
            data = p.read_bytes()
            if p.suffix == ".bin":
                raw[p.name] = digest(data)
            if con and p.name.endswith("_004D8000.bin"):
                data = comparable_card_region(data, launched, int(time.time()))
            files[p.name] = digest(data)
        if (sum(name.endswith(".bin") for name in files) != 2 or
                sum(name.endswith(".ppm") for name in files) != 24):
            raise ValueError(f"Expected 24 pictures and two guest memory samples in {path}, got {len(files)}")
        trace = "".join(f"{m[2]} {m[3]}\n" for m in rows)
        gpu = {}
        for name, ms in re.findall(r"\[gpu-pass\] (\S+) ([\d.]+) ms", log[rows[-1].end():]):
            gpu.setdefault(name, []).append(float(ms))
        actors = re.findall(r"\[campaign-actor\].*", body)
        if con and not any("goblin.vif" in actor for actor in actors):
            raise ValueError(f"Missing village combatants in {path}")
        result = dict(files=files, raw_memory=raw, cycles=digest(trace.encode()),
                      actor_history=digest("\n".join(actors).encode()),
                      hits=re.findall(r"\[skill-hit\].*", body),
                      effects=re.findall(r"\[simulation-effects\].*", body),
                      models=re.findall(r"\[models\].*", body),
                      update=intervals([int(m[1]) for m in rows]),
                      gpu={k: distribution(v) for k, v in gpu.items()},
                      cpu={k: distribution(v) for k, v in passes.items()})
        (folder/"result.json").write_text(json.dumps(result, indent=2))
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("iso", "baseline", "candidate", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--rta", type=Path, help="original Progress folder with Blood1 in slot two")
    parser.add_argument("--con", type=Path, help="prepared US Kelethin assets directory")
    parser.add_argument("--pairs", type=int, default=5)
    parser.add_argument("--resume", action="store_true",
                        help="seed a temporary Blood1 checkpoint. Kelethin always starts from power-on")
    parser.add_argument("--profile", action="store_true", help="diagnostic run only, distorts timing")
    opts = parser.parse_args()
    if not (opts.rta or opts.con) or opts.pairs < 1:
        parser.error("Choose --rta or --con and a positive pair count")
    for game in ("rta", "con"):
        if not getattr(opts, game):
            continue
        runs = {"baseline": [], "candidate": []}
        reference = None
        with tempfile.TemporaryDirectory() as temp:
            checkpoint = Path(temp).resolve()/"combat.state" if opts.resume and game == "rta" else None
            if checkpoint:
                folder = opts.output.resolve()/f"{game}-power-on"
                folder.mkdir(parents=True)
                reference = trial(game, opts.baseline, opts, folder, checkpoint, seed=True)
            for i in range(opts.pairs):
                for label in list(runs)[::1 if i%2 == 0 else -1]:
                    folder = opts.output.resolve()/f"{game}-{i}-{label}"
                    folder.mkdir(parents=True)
                    r = trial(game, getattr(opts, label), opts, folder, checkpoint)
                    print(folder.name, r["update"]["mean"], r["cpu"]["objects"], flush=True)
                    runs[label].append(r)
                    if reference is None:
                        reference = r
                    for key in ("cycles", "files", "actor_history", "hits", "effects", "models"):
                        if reference[key] != r[key]:
                            raise ValueError(f"{folder.name} diverged in {key}")
        for label, rows in runs.items():
            print(game, label, {k: statistics.median(r["update"][k] for r in rows)
                                for k in ("mean", "p50", "p95", "p99")}, flush=True)


if __name__ == "__main__":
    main()
