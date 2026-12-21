"""Alternating ps2run benchmark. Supply a disposable checkpoint and matching game arguments after --."""
import argparse
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import tempfile
import time


def intervals(times):
    values = sorted((b-a)/1e6 for a, b in zip(times, times[1:]))
    if not values:
        return None
    def low(fraction):
        tail = values[-max(1, math.ceil(len(values)*fraction)):]
        return 1000/statistics.mean(tail) if sum(tail) else None
    return dict(samples=len(values), mean=statistics.mean(values),
                fps=1000/statistics.mean(values) if sum(values) else None,
                low1=low(.01), low01=low(.001),
                p50=statistics.median(values), p95=values[math.ceil(.95*len(values))-1],
                p99=values[math.ceil(.99*len(values))-1], maximum=max(values),
                hitches=sum(x > 1000/30 for x in values))


def summary(log, warmup):
    updates = [tuple(map(int, x)) for x in re.findall(
        r"\[update-time\] (\d+) (\d+) (\d+)", log)]
    if len(updates) < warmup + 3:
        raise ValueError("insufficient update samples")
    measured = updates[warmup:]
    present = [int(ns) for ns, ok in re.findall(r"\[surface-return\] (\d+) (\d+)", log)
               if ok == "1" and measured[0][0] <= int(ns) <= measured[-1][0]]
    # Match a successful surface return to exactly one new presentation.
    # Time progression is a proxy for motion, not a physical display measurement.
    advancing = []
    previous = pending = None
    for line in log.splitlines():
        scene = re.search(r"\[scene-sample\] (\d+) (\d+) ([0-9.]+) (\d+)", line)
        if scene:
            epoch, tick, fraction, rate = scene.groups()
            pending = (epoch, int(tick)-1+float(fraction))
        surface = re.search(r"\[surface-return\] (\d+) (\d+)", line)
        if surface:
            ns = int(surface[1])
            if pending and surface[2] == "1" and measured[0][0] <= ns <= measured[-1][0]:
                if previous is None or pending[0] != previous[0] or pending[1] > previous[1]:
                    advancing.append(ns)
                    previous = pending
            pending = None
    duration = (measured[-1][0]-measured[0][0])/1e9
    # Queue and build spans share the steady clock with surface returns.
    # Ignore ticks outside the measurement window and incomplete pairs.
    events = {}
    for stage, ns, tick in re.findall(r"\[scene-(post|start|ready)\] (\d+) (\d+)", log):
        if measured[0][0] <= int(ns) <= measured[-1][0]:
            events.setdefault(int(tick), {})[stage] = int(ns)

    def span(a, b):
        ms = sorted((e[b]-e[a])/1e6 for e in events.values() if a in e and b in e)
        return dict(samples=len(ms), p50=statistics.median(ms),
                    p95=ms[math.ceil(.95*len(ms))-1]) if ms else None

    return dict(seconds=duration, advancing=intervals(advancing),
                queue_ms=span("post", "start"), build_ms=span("start", "ready"),
                advancing_fps=len(advancing)/duration if duration and advancing else None,
                unclassified=len(present)-len(advancing),
                update=intervals([u[0] for u in measured]), present=intervals(present),
                failed_presents=len(re.findall(r"\[surface-return\] \d+ 0", log)),
                adapter=re.findall(r"\[gpu\] graphics API: (.*)", log)[:1],
                ticks=[updates[0][1], updates[-1][1]],
                cycles=updates[-1][2]-updates[0][2]), [(u[1], u[2]) for u in updates]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("reference", type=Path)
    p.add_argument("candidate", type=Path)
    p.add_argument("--pairs", type=int, default=5)
    p.add_argument("--warmup", type=int, default=40)
    p.add_argument("--interactive", action="store_true",
                   help="threaded window, no frame capture, preserve RTA_RENDER_HZ")
    p.add_argument("--logs", type=Path, required=True)
    import sys
    if "--" not in sys.argv:
        p.error("supply game arguments after --")
    split = sys.argv.index("--")
    opts = p.parse_args(sys.argv[1:split])
    args = sys.argv[split+1:]
    if "--load-state" not in args or "--frames" not in args or opts.pairs < 1 or opts.warmup < 0:
        p.error("use --load-state and --frames with a bounded replay")
    if any(k in args for k in ("--save-state", "--memcard", "--quick-dir", "--frames-dir")):
        p.error("benchmark controls its own output paths")
    capture = ["--frames-dir", None, "--frame-every", "99999"]
    if opts.interactive:
        if "--window" not in args or any(os.getenv(k) is not None for k in ("PS2_ONE_THREAD", "PS2_TIME")):
            p.error("interactive measurements require a threaded --window run")
        capture = []
    opts.logs.mkdir(parents=True, exist_ok=False)
    baseline = None
    adapter = None
    for pair in range(opts.pairs):
        runs = [("reference", opts.reference), ("candidate", opts.candidate)]
        for name, exe in runs[::(-1 if pair % 2 else 1)]:
            path = opts.logs / f"{pair}-{name}.log"
            with tempfile.TemporaryDirectory() as temp, path.open("wb") as out:
                root = Path(temp)
                env = dict(os.environ, RTA_SAVES=str(root/"Progress"), PS2_KEYS=str(root/"keys.ini"),
                           PS2_NO_LOG_COPY="1", RTA_PACING_TRACE="1", PS2_PRESENT_LOG="1")
                start = time.perf_counter()
                subprocess.run([str(exe.resolve()), *args, "--quick-dir", temp, "--no-record",
                                "--memcard", str(root/"session"),
                                *(temp if x is None else x for x in capture)], env=env, stdout=out,
                               stderr=subprocess.STDOUT, check=True, timeout=300)
                elapsed = time.perf_counter()-start
            stats, ticks = summary(path.read_text(errors="replace"), opts.warmup)
            if baseline is None:
                baseline = ticks
                adapter = stats["adapter"]
            stats.update(interactive=opts.interactive, pair=pair, build=name, elapsed=elapsed, identical_ticks=baseline == ticks)
            print(json.dumps(stats), flush=True)
            if "--window" in args and (not stats["present"] or not adapter or stats["adapter"] != adapter):
                raise RuntimeError(f"missing presentation data or adapter mismatch in {path}")
            if ticks != baseline or stats["failed_presents"]:
                raise RuntimeError(f"review divergent replay {path}")


if __name__ == "__main__":
    main()
