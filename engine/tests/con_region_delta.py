"""Reproduce the online collision, placement and event corrections from local builds.

Only the differences between corresponding gameplay archives enter the delta.
Never include speech, portraits, textures, terrain pages or original archives.
Run with --write after reviewing changes to the campaign packer.
"""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import zlib

ROOT = Path(__file__).resolve().parents[2]
DELTA = ROOT / "Launcher/ConRegions.delta"
ROOMS = ("faydark.bin", "campaign-fay2.bin", "campaign-storm1.bin",
         "campaign-swamp1.bin", "campaign-drundar.bin")


# Local playback may include extra clips. The common English cues and
# cinematic signatures must keep their timing across the reference builds.
def timeline(folder):
    with (folder/"speech.bin").open("rb") as file:
        magic,n,t=struct.unpack("<4sII",file.read(12))
        assert magic==b"CSP4"
        rows={}
        for j in range(n):
            signature=file.read(8) if j<t else b""
            key,rate,num=struct.unpack("<32sII",file.read(40))
            rows[key]=(signature,rate,num)
            file.seek((4 if j<t else 2)*num,1)
        return rows


def differences(host):
    def current(region):
        folder = ROOT / "engine/build/con-assets" / host / region
        return folder / (folder/"current").read_text().strip()

    eu, us = current("con-eu"), current("con-us")
    if (eu/"campaign.txt").read_bytes() != (us/"campaign.txt").read_bytes():
        raise ValueError("Room layouts require review")
    cues = timeline(us)
    regional = timeline(eu)
    if not cues or any(regional.get(key) != value for key,value in cues.items()):
        raise ValueError("Review regional dialogue timing")
    result = bytearray()
    names = {p.name for folder in (eu, us) for p in folder.glob("campaign-*.bin")}
    for name in sorted(names | {"entry.bin", "return.bin", "faydark.bin"}):
        # Sector numbers belong to the local RTA disc.
        skip = 4 if name == "faydark.bin" else 0
        src, dst = ((folder/name).read_bytes()[skip:] for folder in (eu, us))
        if name not in ROOMS:
            if src != dst:
                raise ValueError(f"Unexpected regional difference in {name}")
            continue
        if len(src) != len(dst) or src == dst:
            raise ValueError(f"Review {name}")
        result += name.encode("ascii") + b"\0"
        result += sha256(src).digest() + sha256(dst).digest()
        result += struct.pack("<I", len(src))
        result += bytes((b-a) & 255 for a,b in zip(src,dst))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    data = differences("rta")
    if data != differences("rta-eu-101"):
        raise ValueError("Regional corrections depend on the RTA host")
    if args.write:
        DELTA.write_bytes(zlib.compress(data,9))
    if zlib.decompress(DELTA.read_bytes()) != data:
        raise ValueError("Stale CON simulation corrections")
    print("Both RTA hosts agree on all campaign room corrections")
