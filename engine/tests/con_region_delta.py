"""Reproduce the online collision, placement and event corrections from local builds.

Only the differences between corresponding gameplay archives enter the delta.
Never include speech, portraits, textures, terrain pages or original archives.
Run with --write after reviewing changes to the campaign packer.
"""
import argparse
import json
import sys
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


REFERENCE = Path(__file__).with_name("con_region_reference.json")
sys.path.insert(0,str(ROOT/"engine/scripts"))
from con_cache import REVISIONS


def reference(data):
    return {"campaign": REVISIONS["campaign"], "sha256": sha256(data).hexdigest()}


def current_build(base):
    if not (base/"current").is_file():
        return None
    folder=base/(base/"current").read_text().strip()
    if folder.parent!=base or not (folder/"manifest.json").is_file():
        return None
    inputs=json.loads((folder/"manifest.json").read_bytes())["inputs"]
    if inputs["revisions"]!=REVISIONS or inputs["language"]!="en":
        return None
    return folder


def verify_release():
    # Also check clean packaging machines without any local disc images.
    data=zlib.decompress(DELTA.read_bytes())
    if reference(data)!=json.loads(REFERENCE.read_bytes()):
        raise ValueError("CON revision or compatibility data changed. Rebuild the four disc pairs and review con_region_delta.py --write")
    # A machine may have just one donor installed. Verify its inputs
    # against the same per-archive digests that GameLink checks at launch.
    hashes={}
    offset=0
    for name in sorted(ROOMS):
        label=name.encode("ascii")+b"\0"
        if not data.startswith(label,offset):
            raise ValueError("Unexpected CON compatibility table")
        offset+=len(label)
        eu,us,size=struct.unpack_from("<32s32sI",data,offset)
        hashes[name]={"con-eu":eu,"con-us":us}
        offset+=68+size
    if offset!=len(data):
        raise ValueError("Invalid CON compatibility table size")
    checked=0
    for host in ("rta","rta-eu-101"):
        base=ROOT/"engine/build/con-assets"/host
        builds={r:current_build(base/r) for r in ("con-eu","con-us")}
        for region,folder in builds.items():
            if not folder:continue
            for name,expected in hashes.items():
                skip=4 if name=="faydark.bin" else 0
                if sha256((folder/name).read_bytes()[skip:]).digest()!=expected[region]:
                    raise ValueError(f"Unexpected CON revision in {host}/{region}/{name}")
        if all(builds.values()):
            if differences(host)!=data:
                raise ValueError(f"Stale CON simulation corrections for {host}")
            checked+=1
    print(f"CON compatibility reference verified, {checked} local host pairs compared")


def differences(host):
    def current(region):
        folder = ROOT / "engine/build/con-assets" / host / region
        ready=current_build(folder)
        if not ready:
            raise ValueError(f"Rebuild current English campaign assets for {host}/{region}")
        return ready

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
        REFERENCE.write_text(json.dumps(reference(data),indent=2)+"\n",encoding="ascii")
    if zlib.decompress(DELTA.read_bytes()) != data:
        raise ValueError("Stale CON simulation corrections")
    print("Both RTA hosts agree on all campaign room corrections")
