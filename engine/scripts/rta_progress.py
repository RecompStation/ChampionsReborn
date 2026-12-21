"""Launcher progress from build stages and Ninja's actual finished edge count."""
from pathlib import Path
import os
import re
import sys
import time


def jobs():
    if os.environ.get("PS2_JOBS"):
        return os.environ["PS2_JOBS"]
    cores = len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else os.cpu_count() or 2
    try:
        if sys.platform == "win32":
            import ctypes
            memory = (ctypes.c_ulonglong * 8)()
            memory[0] = ctypes.sizeof(memory)
            if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(memory)):
                raise OSError
            available = memory[2]
        else:
            available = int(Path("/proc/meminfo").read_text().split("MemAvailable:")[1].split()[0])*1024
        # Leave room for the desktop and asset indexer.
        cores = min(cores, max(1, (available - (1 << 30)) // (768 << 20)))
    except (OSError, ValueError, IndexError):
        cores = min(cores, 4)
    return str(max(1, cores))


class Progress:
    def __init__(self):
        self.start = self.since = time.monotonic()
        self.percent = 0
        self.label = None

    def show(self, percent, label, detail=""):
        now = time.monotonic()
        if self.label != label:
            if self.label:
                print(f"[build-time] {self.label} {now-self.since:.2f}s", flush=True)
            self.since = now
            self.label = label
        self.percent = max(self.percent, percent)
        print(f"[build-progress] {self.percent}|{int(now-self.start)}|{label}{detail}", flush=True)

    def monitor(self, work, game, stop):
        marker = work/"build/launcher-stage"
        while not stop.wait(.5):
            try:
                stage = marker.read_text().strip()
                if stage == "translate":
                    self.show(15, "Translating game code")
                elif stage == "engine":
                    self.show(22, "Compiling RecompEngine")
                elif stage == "explore":
                    self.show(77, "Checking game programs")
                elif stage == "compile":
                    log = work/"build"/("native-"+game)/"ninja.log"
                    counts = []
                    if log.exists() and log.stat().st_mtime_ns >= marker.stat().st_mtime_ns:
                        with log.open("rb") as f:
                            f.seek(max(0, log.stat().st_size-4096))
                            counts = re.findall(rb"\[(\d+)/(\d+)\]", f.read())
                    done, total = map(int, counts[-1]) if counts else (0, 0)
                    detail = f"   {done}/{total}" if total else ""
                    if total > done >= 10 and self.label == "Compiling game":
                        seconds = int((time.monotonic()-self.since)*(total-done)/done)
                        detail += f"   ~{max(1,seconds)}s left in stage"
                    self.show(28+int(48*done/max(1,total)), "Compiling game", detail)
                else:
                    self.show(self.percent, self.label)
            except OSError:
                continue
