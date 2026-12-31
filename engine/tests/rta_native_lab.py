"""Replay a trusted local US --native-count=5 capture in a separate test process."""
import argparse
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "engine/scripts"))
import rta_assets


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    capture = args.capture.resolve(strict=True)
    if (capture.parent != ROOT / "engine/games/rta/room-tests"
            or not capture.name.startswith("lobby-")
            or (capture / "party.bin").stat().st_size != 5 * 0x4C30):
        parser.error("Expected a five-seat RoomTests fixture")
    exe = ROOT / "engine/build/native-lab.exe"
    subprocess.run([
        "engine/tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20", "-O1",
        "-static", "-Iengine/runtime/include", "-Iengine/recomp", "-Iengine/generated/rta",
        "engine/tests/rta_native_lab.cpp", "engine/recomp/r5900.cpp",
        "-Wl,--stack,33554432", "-o", exe,
    ], cwd=ROOT, check=True)
    disc = rta_assets.Disc(ROOT / "engine/games/rta/disc.iso")
    try:
        index = "".join(f"{name} {offset} {length}\n"
                        for name in ("vashir.lmp", "select2.lmp")
                        for offset, length in [disc.files["bg/data/" + name]])
    finally:
        disc.file.close()
    subprocess.run([exe, capture], cwd=ROOT, input=index, text=True, check=True)


if __name__ == "__main__":
    main()
