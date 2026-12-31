"""Offline US hub baselines. CPU updates first, optional GPU capture afterwards."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from performance_replay import intervals

ENGINE = Path(__file__).resolve().parents[1]
RUNNER = ENGINE / "build/native-rta" / ("ps2run.exe" if os.name == "nt" else "ps2run")
START = {"con": 3500, "rta": 8400}
COUNT = 600


def inputs(game):
    # US creation route from native_scene.capture. Stop before village movement.
    yield "300:start"
    if game == "con":
        yield "1250:up:5"
    for a, b, step, key in [
        (600, 2000, 100, "cross"), (2000, 2200, 10, "right:5"),
        (2300, 2500, 100, "cross"), (2500, 2650, 22, "right:6"),
        (2700, 2830, 22, "down:6"), (2900, 2910, 10, "right:7"),
        (3000, 3700, 100, "cross"), (3850, 4400, 12, "right:5"),
        (4500, 5200, 100, "cross"), (5300, 5310, 10, "up"),
        (5400, 5410, 10, "left"), (5500, 8400, 100, "cross")
    ]:
        for tick in range(a, min(b, 3200 if game == "con" else 8400), step):
            yield f"{tick}:{key}"


def distribution(values):
    data = sorted(values)
    return dict(n=len(data), median=statistics.median(data),
                p95=data[math.ceil(.95 * len(data))-1])


def summarize(log, game):
    start = START[game]
    end = start + COUNT
    rows = list(re.finditer(r"\[update-time\] (\d+) (\d+) (\d+)", log))
    measured = [m for m in rows if start <= int(m[2]) <= end]
    if [int(m[2]) for m in measured] != list(range(start, end+1)):
        raise ValueError("missing or repeated updates")
    body = log[measured[0].start():measured[-1].start()]
    if "frame limit reached" not in log or "[cpu-scene]" in body:
        raise ValueError("incomplete run or GPU capture inside CPU interval")
    if game == "con":
        if "[campaign] selected=con" not in log or "[campaign] frame=4000 player=" not in body:
            raise ValueError("missing village")
    elif "[terrain] gameplay area=627568 " not in log or "[support] frame=8900 " not in body:
        raise ValueError("missing hub")
    passes = {}
    for name, ms in re.findall(r"\[cpu-pass\] (\w+) ([\d.]+) ms", body):
        passes.setdefault(name, []).append(float(ms))
    for name in ("prepare", "handoff", "lights", "terrain", "objects", "seal"):
        if len(passes.get(name, [])) != COUNT:
            raise ValueError("incomplete pass " + name)
    gpu = {}
    for name, ms in re.findall(r"\[gpu-pass\] (\S+) ([\d.]+) ms", log[measured[-1].end():]):
        gpu.setdefault(name, []).append(float(ms))
    trace = "".join(f"{m[2]} {m[3]}\n" for m in measured)
    times = [int(m[1]) for m in measured]
    spans = [(b-a)/1e6 for a, b in zip(times, times[1:])]
    loads = {}
    for a, b in zip(rows, rows[1:]):
        if int(a[2]) >= start:
            break
        section = log[a.end():b.start()]
        area = re.search(r"\[terrain\] gameplay area=(\w+)", section)
        prep = re.search(r"\[cpu-pass\] prepare ([\d.]+) ms", section)
        if area and prep:
            loads[a[2]] = dict(area=area[1], update_ms=(int(b[1])-int(a[1]))/1e6,
                               prepare_ms=float(prep[1]))
    draws = re.findall(r"\[cpu-scene\] \d+ (\d+) \d+ \d+ (\d+) (\d+)", log[measured[-1].end():])
    return dict(game=game, ticks_sha256=hashlib.sha256(trace.encode()).hexdigest(),
                loads=loads, submissions=len(draws),
                first_draw_ms=int(draws[0][0])/1e6 if draws else None,
                warm_draw_ms=distribution(int(d[0])/1e6 for d in draws[1:]) if len(draws)>1 else None,
                dimensions=sorted(set(d[1:] for d in draws)),
                update=intervals(times), over_budget=sum(x > 1001/60 for x in spans),
                cpu_ms={k: distribution(v) for k, v in passes.items()},
                gpu_ms={k: distribution(v) for k, v in gpu.items()})


def run(opts, game, prefix, runner=RUNNER):
    start = START[game]
    end = start + COUNT
    with tempfile.TemporaryDirectory(dir=opts.out) as folder:
        root = Path(folder)
        env = {k: v for k, v in os.environ.items() if not k.startswith(("RTA_", "PS2_"))}
        env.update(RTA_SAVES=folder, RTA_READONLY="1", PS2_NO_LOG_COPY="1",
                   RTA_NATIVE_MESH="1", RTA_NATIVE_SCENE="1", RTA_TERRAIN_PASS="native-only",
                   RTA_VISUAL="65552", RTA_PACING_TRACE="1", PS2_INTERP_STATS="1",
                   RTA_PASS_PROFILE="1", RTA_ENGINE_STATS="1", PS2_KEYS=str(root/"keys.ini"),
                   PS2_PROFILE=str(prefix.with_suffix(".prof")), PS2_PROFILE_FROM=str(start),
                   PS2_PROFILE_TO=str(end))
        if game == "con":
            env.update(RTA_CON_ASSETS=str(opts.con), RTA_LIVE="0", RTA_ISO_TEXTURES="0", RTA_TEXT="1")
        args = [runner, "--disc", opts.iso, "--game-dir", "games/rta", "--memcard",
                root/"test.ps2", "--quick-dir", root, "--no-record", "--frames",
                str(end+1+opts.captures), "--frames-dir", root, "--frame-every", "99999"]
        for press in inputs(game):
            args.extend(["--press", press])
        for tick in range(end+1, end+1+opts.captures):
            args.extend(["--frame-at", str(tick)])
        path = prefix.with_suffix(".log")
        with path.open("xb") as output:
            subprocess.run(args, cwd=ENGINE, env=env, stdout=output,
                           stderr=subprocess.STDOUT, timeout=360, check=True)
        result = summarize(path.read_text(errors="replace"), game)
        if result["submissions"] != opts.captures:
            raise ValueError("unexpected submission count")
        frames = hashlib.sha256()
        for tick in range(end+1, end+1+opts.captures):
            frames.update((root/f"frame_{tick:05d}.ppm").read_bytes())
        result["frames_sha256"] = frames.hexdigest() if opts.captures else None
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path, help="RTA USA 2.00 ISO")
    parser.add_argument("con", type=Path, help="matching prepared US CON asset folder")
    parser.add_argument("out", type=Path, help="new directory for traces")
    parser.add_argument("--runs", type=int, default=2)
    parser.add_argument("--reference", type=Path, default=RUNNER)
    parser.add_argument("--candidate", type=Path, help="alternate build order and verify captured pixels")
    parser.add_argument("--captures", type=int, choices=range(97), metavar="0..96", default=64)
    opts = parser.parse_args()
    opts.iso, opts.con, opts.out = opts.iso.resolve(), opts.con.resolve(), opts.out.resolve()
    if opts.runs < 1 or not opts.iso.is_file() or not (opts.con/"campaign.txt").is_file():
        parser.error("supply US disc, prepared campaign and positive run count")
    builds = [("reference", opts.reference.resolve())]
    if opts.candidate:
        builds.append(("candidate", opts.candidate.resolve()))
    if not all(path.is_file() for _, path in builds):
        parser.error("missing runner")
    opts.out.mkdir(parents=True)
    baseline = {}
    with (opts.out/"results.jsonl").open("x") as output:
        for i in range(opts.runs):
            for game in (("con", "rta") if i % 2 == 0 else ("rta", "con")):
                for label, runner in builds[::-1] if i % 2 else builds:
                    name = f"{game}-{i}" if not opts.candidate else f"{game}-{i}-{label}"
                    result = run(opts, game, opts.out/name, runner)
                    result.update(build=label, run=i)
                    print(json.dumps(result), file=output, flush=True)
                    print(name, result["update"], flush=True)
                    key = (result["ticks_sha256"], result["frames_sha256"])
                    if baseline.setdefault(game, key) != key:
                        raise ValueError(f"{name} replay cycles or captured pixels diverged")


if __name__ == "__main__":
    main()
