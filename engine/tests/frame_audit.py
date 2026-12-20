"""Scan contiguous --frames-dir P6 captures. Restrict HUD checks to active gameplay."""
from pathlib import Path
import argparse
import re


def sample(path, box):
    magic, dims, peak, data = path.read_bytes().split(b'\n', 3)
    w, h = map(int, dims.split())
    if magic != b'P6' or peak != b'255' or len(data) != 3*w*h or min(w, h) < 1:
        raise ValueError(path)
    left, top, right, bottom = box
    pixels = [i for y in range(int(top*h), int(bottom*h))
              for i in range(3*(y*w+int(left*w)), 3*(y*w+int(right*w)), 3)]
    red = sum(data[i] > data[i+1]+35 for i in pixels)/max(len(pixels), 1)
    stride = max(1, w//160)
    grid = data[::3*stride+1]
    return red, sum(grid)/len(grid), grid, (w,h)


def scan(folder, box, reference=None):
    last = None
    count = 0
    for path in sorted(folder.glob("frame_*.ppm"), key=lambda p: int(p.stem[6:])):
        tick = int(path.stem[6:])
        red, mean, grid, dims = sample(path, box)
        if last is not None and last+1 != tick:
            yield tick, "capture gap"
        if mean < 1:
            yield tick, "black"
        if last is not None and last+1 == tick and abs(mean-old) > 25:
            yield tick, "brightness jump"
        if box[2] and red < .2:
            yield tick, "HUD missing"
        if reference:
            _, _, base, ref_dims = sample(reference/path.name, box)
            if ref_dims != dims:
                raise ValueError("unmatched resolution")
            if sum(abs(x-y) > 32 for x, y in zip(grid, base)) > .25*len(grid):
                yield tick, "large reference difference"
        last, old = tick, mean
        count += 1
    if count < 3:
        raise ValueError("need at least three captures")


def audit(log):
    count = 0
    previous_hold = None
    for line in log.open(errors="replace"):
        if "[frame-seal]" in line:
            fields = dict(re.findall(r"(\w+)=(\w+)", line))
            tick = int(fields["tick"])
            if fields["failed"] != "0":
                yield tick, "failed snapshot"
            if fields["hold"] == "1":
                if tick == previous_hold:
                    yield tick, "consecutive holds"
                previous_hold = tick + 1
        if "[frame-audit]" not in line:
            continue
        fields = dict(re.findall(r"(\w+)=(\w+)", line))
        count += 1
        if fields["dropped"] != "0" or fields["serial"] == "0":
            yield int(fields["tick"]), "incomplete input"
    if not count:
        raise ValueError("no RTA_FRAME_AUDIT records")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, nargs="?")
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--log", type=Path)
    parser.add_argument("--health", action="store_true", help="full player-one red bar in the save-crystal route only")
    args = parser.parse_args()
    region = (1/18, .105, .15, .117)
    if args.self_test:
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for tick, color in enumerate([b"\xff\x10\x10", bytes(3), b"\xff\x10\x10"]):
                (folder/f"frame_{tick}.ppm").write_bytes(b"P6\n100 100\n255\n"+color*10000)
            flags = list(scan(folder, region, folder))
            assert (1, "black") in flags and (1, "HUD missing") in flags
            assert (2, "brightness jump") in flags and len(flags) == 4
            log = folder/"log"
            log.write_text("[frame-audit] tick=1 serial=1 dropped=0\n"
                           "[frame-seal] tick=1 failed=0 hold=1\n"
                           "[frame-seal] tick=2 failed=0 hold=1\n")
            assert list(audit(log)) == [(2, "consecutive holds")]
        print("frame audit passed")
        raise SystemExit(0)
    if not args.folder:
        parser.error("a capture folder is required")
    if not args.health:
        region = (0, 0, 0, 0)
    issues = list(scan(args.folder, region, args.reference))
    if args.log:
        issues.extend(audit(args.log))
    for issue in issues[:30]:
        print(*issue)
    print(len(issues), "flags")
    raise SystemExit(bool(issues))
