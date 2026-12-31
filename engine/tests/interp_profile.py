"""Check a PS2_INTERP_PROFILE=1, PS2_INTERP_STATS=1 replay against its totals.

Optionally supply a baseline run.log from the same replay with only
PS2_INTERP_STATS=1. Compare the EE cycle count, interpreter totals, actor
trace, and any matching replay captures in the two directories.
"""
import argparse
from collections import Counter
import filecmp
from pathlib import Path
import re


def one(pattern, text):
    result, = re.findall(pattern, text)
    return tuple(map(int, result))


def totals(text):
    return (one(r"stopped after (\d+) frames, (\d+) cycles", text),
            one(r"\[interp\] (\d+) instructions interpreted in (\d+) entries", text))


def check(log, baseline):
    text = log.read_text(errors="replace")
    end, counts = totals(text)
    entries, frames = Counter(), Counter()
    calls = checks = scans = label_ns = 0
    for frame, pc, n, insns, checked, scanned, ns in re.findall(
            r"\[interp-entry\] frame=(\d+) pc=([0-9A-F]+) calls=(\d+) instructions=(\d+) "
            r"checks=(\d+) scans=(\d+) label_ns=(\d+)", text):
        calls += int(n)
        entries[pc] += int(insns)
        frames[int(frame)] += int(insns)
        checks += int(checked)
        scans += int(scanned)
        label_ns += int(ns)
    if (sum(frames.values()), calls) != counts:
        raise ValueError("Missing or inconsistent interpreter profile")
    print(f"{counts[0]} instructions in {calls} entries over {len(frames)} active frames "
          f"({counts[0] / len(frames):.1f} mean, {max(frames.values())} peak)")
    print(f"{checks} label checks including {scans} scans, {label_ns / 1e6:.3f} ms total")
    for pc, insns in entries.most_common(10):
        print(f"0x{pc}  {insns} instructions")
    if baseline:
        reference = baseline.read_text(errors="replace")
        if totals(reference) != (end, counts):
            raise ValueError("Frame, cycle or interpreter totals changed")
        actors = r"\[campaign-actor\][^\n]*"
        if re.findall(actors, text) != re.findall(actors, reference):
            raise ValueError("Actor history changed")
        def captures(folder):
            return {p.name for p in folder.glob("frame_*") if p.suffix in (".ppm", ".bin")}
        names = captures(baseline.parent)
        if names != captures(log.parent):
            raise ValueError("Different capture sets")
        for name in sorted(names):
            if not filecmp.cmp(log.parent / name, baseline.parent / name, shallow=False):
                raise ValueError(f"{name} changed")
        print(f"Matched {end[0]} frames, {end[1]} cycles, interpreter totals, "
              f"actor trace and {len(names)} captures")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("baseline", type=Path, nargs="?")
    args = parser.parse_args()
    check(args.log, args.baseline)
