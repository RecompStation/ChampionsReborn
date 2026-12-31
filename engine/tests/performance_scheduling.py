"""Run the installed champions-benchmark efficiency replay with Windows load samples.

From engine, pass --runner, --game and --out as for calibrate.py. The hooks are
local to this Python process. No skill files or Windows settings are changed.
"""
import argparse
import bisect
import csv
import ctypes as c
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time


def thread_summary(trace, start, end):
    log = trace.with_name("run.log").read_text(errors="replace")
    times = [int(ns) for ns in re.findall(r"\[surface-return\] (\d+) 1", log)
             if start <= int(ns) <= end]
    result = {}
    with trace.open(newline="") as stream:
        for row in csv.DictReader(stream):
            i = bisect.bisect_right(times, int(row["ns"]))
            if not 0 < i < len(times):
                continue
            group = "over_33ms" if times[i] - times[i-1] > 1e9 / 30 else "other"
            thread = result.setdefault(row["thread"], {})
            counts = thread.setdefault(group, {"samples": 0, "ready": 0})
            counts["samples"] += 1
            counts["ready"] += int(row["state"] == "1")
    if not result:
        raise ValueError("No game thread samples between measured presentations")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skill", type=Path, default=Path.home()/".codex/skills/champions-benchmark")
    parser.add_argument("--policy", choices=["default", "qos", "window"], default="default")
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--game", choices=["rta", "con", "both"], default="both")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--foreground", action="store_true", help="Request focus once per replay")
    parser.add_argument("--sampler", type=Path, help="Optional scheduler_trace.exe for separate diagnostics")
    parser.add_argument("--workers", type=int, choices=range(9), default=0,
                        help="Bounded CPU workers during the fight")
    args = parser.parse_args()
    sys.path.insert(0, str(args.skill/"scripts"))
    import calibrate
    import counters

    ui = c.WinDLL("user32")
    ui.SetProcessDPIAware()
    ui.GetForegroundWindow.restype = c.c_void_p
    kernel = c.WinDLL("kernel32")
    window_callback = c.WINFUNCTYPE(c.c_int, c.c_void_p, c.c_ssize_t)
    workers = []
    traces = []

    class LoadSampler(counters.GPU):
        def __init__(self, pid):
            super().__init__(pid)
            self.game_pid = pid
            self.previous = None
            self.started = time.monotonic()
            self.focus_requested = False

        def focus(self, hwnd, unused):
            owner = c.c_ulong()
            window = c.c_void_p(hwnd)
            ui.GetWindowThreadProcessId(window, c.byref(owner))
            if owner.value != self.game_pid or not ui.IsWindowVisible(window):
                return 1
            rect = (c.c_long * 4)()
            if not ui.GetClientRect(window, rect) or (rect[2], rect[3]) != (960, 720):
                return 1
            if ui.GetForegroundWindow() != hwnd:
                ui.SetForegroundWindow(window)
            self.focus_requested = True
            return 0

        def sample(self):
            if args.foreground and not self.focus_requested:
                ui.EnumWindows(window_callback(self.focus), 0)
            if args.sampler and not traces and time.monotonic() - self.started >= delay:
                with trace_path.open("wb") as stream:
                    traces.append(subprocess.Popen([args.sampler.resolve(), str(self.game_pid)], stdout=stream,
                                                   creationflags=subprocess.CREATE_NO_WINDOW))
            if args.workers and not workers and time.monotonic() - self.started >= delay:
                # Independent expiry also bounds the load if the parent exits.
                work = "import time\nend=time.monotonic()+55\nwhile time.monotonic()<end: pass"
                for _ in range(args.workers):
                    workers.append(subprocess.Popen([sys.executable, "-B", "-c", work],
                                                    creationflags=subprocess.CREATE_NO_WINDOW |
                                                    subprocess.BELOW_NORMAL_PRIORITY_CLASS))
            owner = c.c_ulong()
            ui.GetWindowThreadProcessId(c.c_void_p(ui.GetForegroundWindow()), c.byref(owner))
            row = dict(foreground=int(owner.value == self.game_pid),
                       workers=sum(p.poll() is None for p in workers))
            idle, kernel_time, user = (c.c_ulonglong() for _ in range(3))
            if not kernel.GetSystemTimes(c.byref(idle), c.byref(kernel_time), c.byref(user)):
                raise c.WinError()
            # Windows kernel time includes idle, so subtract it only once.
            total = kernel_time.value + user.value
            if self.previous:
                old_idle, old_total = self.previous
                if total > old_total:
                    row["busy"] = 100 * (1 - (idle.value - old_idle)/(total - old_total))
            self.previous = idle.value, total
            return {**row, **super().sample()}

    run, summarize = counters.run, counters.summarize
    delay = 0
    trace_path = None

    def measure(command, env, cwd, log):
        nonlocal delay, trace_path
        trace_path = Path(log.name).with_name("scheduler.csv")
        delay = 143 if "--replay" in command else 5
        policy = {"default": {}, "qos": {"PS2_QOS": "1"}, "window": {"PS2_PRIO": "0,0,1"}}
        try:
            return run(command, {**env, **policy[args.policy]}, cwd, log)
        finally:
            for child in workers:
                if child.poll() is None:
                    child.terminate()
                child.wait()
            workers.clear()
            for child in traces:
                if child.wait(timeout=8):
                    raise RuntimeError("Thread sampler failed")
            traces.clear()

    def report(rows, start, end, frames):
        result = summarize(rows, start, end, frames)
        if args.sampler:
            result["scheduler"] = thread_summary(trace_path, start, end)
        measured = [r for r in rows if start <= r["ns"] <= end]
        busy = [r["busy"] for r in measured if "busy" in r]
        result["efficiency"].update(policy=args.policy, busy=statistics.median(busy),
                                    focus_requested=args.foreground, sampled=bool(args.sampler),
                                    workers=args.workers, load_complete=all(r["workers"] == args.workers for r in measured),
                                    foreground=statistics.mean(r["foreground"] for r in measured))
        return result

    counters.GPU, counters.run, counters.summarize = LoadSampler, measure, report
    sys.argv = [sys.argv[0], "efficiency", "--tests", "E", "--game", args.game,
                "--runner", str(args.runner), "--out", str(args.out)]
    calibrate.main()


if __name__ == "__main__":
    main()
