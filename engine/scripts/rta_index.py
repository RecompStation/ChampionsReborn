"""Build an edition-local index of model and world strip extents, never copied to releases."""
from pathlib import Path
import os
import re
import struct
import tempfile

import rta_assets

# Match position uploads followed by the normal array. The live reader verifies
# the complete positions, normals and scatter before taking ownership.
POSITION = re.compile(rb"\x00\x80[\x01-\x29]\x69")
RECORD = struct.Struct("<QQI")
MAGIC = b"RTAIDX11"


GEAR = struct.Struct("<2I2HQIQI")
PLACEMENT = struct.Struct("<QQQI3iIQ4f8sII9fQI")


def illumination(blob, base):
    """Read the three primary world lighting records from the nested level lump."""
    fallback = (0.,)*9+(0,0)
    if len(blob)<4:
        return fallback
    for i in range(min(struct.unpack_from("<I",blob)[0], (len(blob)-4)//12)):
        key, start, length = struct.unpack_from("<3I",blob,4+i*12)
        if blob[key:key+11].lower()!=b"objects.ob\0":
            continue
        if length<8 or start+length>len(blob):
            return fallback
        data = blob[start:start+length]
        count, strings = struct.unpack_from("<II",data)
        if strings>length:
            return fallback
        at, values = 8, {}
        for _ in range(count):
            if at+24>strings:
                return fallback
            k, size, x, y, z = struct.unpack_from("<IHxx3f",data,at)
            if size<24 or at+size>strings:
                return fallback
            end = data.find(b"\0",strings+k,strings+k+24)
            if end>=0:
                values[data[strings+k:end]] = (x,y,z)
            at+=size
        keys = (b"Ambient_Light", b"Directional_Light", b"Directional_LightD")
        if at==strings and all(k in values for k in keys):
            return tuple(v for k in keys for v in values[k])+(base+start,length)
    return fallback


def placements(disc):
    for path in disc.files:
        if not path.endswith(".tex"):
            continue
        name = Path(path).stem
        archive = path[:-4]+".gob/"+name+".lmp"
        if archive not in disc.archives:
            continue
        start, length = disc.archives[archive]
        world = disc.world(name)
        blob = disc.read(start, length)
        lights = illumination(blob, start)
        offset = blob.find(world)
        if offset < 0:
            continue
        banks = dict(disc.banks(name))
        for first, end, (bank, entry), (basis, origin), _ in rta_assets.records(world):
            if not entry or bank not in banks or not 0 <= first < end <= len(world):
                continue
            at, size = banks[bank]
            yield (start+offset+first, start+offset+end, at, size,
                   *(int(v*4) for v in origin), entry, start+offset, *basis, name.encode("ascii"),
                   struct.unpack_from("<I",world)[0], struct.unpack_from("<I",world,36)[0], *lights)


def streams(disc, gear):
    for name, extent in disc.archives.items():
        entries = list(rta_assets.scene.entries(disc.file, *extent))
        textures = {key: (at, size) for key, size, at, _ in entries if key.endswith(".tex")}
        for key, size, at, _ in entries:
            if key.endswith(".vif"):
                tex = textures.get(key[:-4]+".tex")
                if tex and tex[1]:
                    # Zero signatures distinguish base models from worn variants.
                    sky = name.endswith("/dome.lmp") or name.startswith("bg/data/d_")
                    gear.append((0, 0, int(sky), 0, at, size, *tex))
                yield at, size, 1
    for cache in ("eqcache", "eqcache2", "wcache"):
        if "bg/data/"+cache+".hdr" in disc.files:
            for _, pair in disc.equipment(cache):
                gear.append((pair["signature"],pair["textureSample"],pair["width"],pair["height"],
                             pair["offset"],pair["length"],pair["textureOffset"],pair["textureLength"]))
                yield pair["offset"], pair["length"], 2
    for path in disc.files:
        if not path.endswith(".tex"):
            continue
        archive = path[:-4]+".gob/"+Path(path).stem+".lmp"
        if archive in disc.archives:
            yield (*disc.archives[archive], 3)


def index(iso, folder, digest):
    dest = folder/"native.idx"
    header = MAGIC+bytes.fromhex(digest)
    if dest.is_file():
        with dest.open("rb") as f:
            if f.read(len(header))==header:
                sizes=f.read(12)
                if len(sizes)==12:
                    count, instances, items=struct.unpack("<III",sizes)
                    if dest.stat().st_size==52+count*RECORD.size+instances*PLACEMENT.size+items*GEAR.size:
                        return
    disc = rta_assets.Disc(iso)
    entries = []
    with tempfile.NamedTemporaryFile(dir=folder, delete=False) as out:
        temp = Path(out.name)
    try:
        with temp.open("wb") as out:
            out.write(header+bytes(12))
            gear=[]
            for at,size,kind in streams(disc,gear):
                data=disc.read(at,size)
                for match in POSITION.finditer(data):
                    start=match.end()
                    n=data[start-2]
                    normals=start+((n*6+3)&~3)
                    if data[normals:normals+4]==b"\0\0\0\x05":
                        normals+=4
                    if start%4 or data[normals+2:normals+4]!=bytes((n,106)):
                        continue
                    if n<3:
                        continue
                    x,y,z,u,v,w=struct.unpack_from("<6h",data,start)
                    prefix=((u-x)&65535)|(((v-y)&65535)<<16)|(((w-z)&65535)<<32)|(n<<48)
                    entries.append((prefix,at+start,(kind<<24)|min(4096,size-start)))
            count=len(entries)
            out.seek(len(header))
            instances=sorted(placements(disc))
            out.write(struct.pack("<III",count,len(instances),len(gear)))
            for record in sorted(entries):
                out.write(RECORD.pack(*record))
            for item in instances:
                out.write(PLACEMENT.pack(*item))
            for item in sorted(gear, key=lambda entry: entry[4]):
                out.write(GEAR.pack(*item))
        os.replace(temp,dest)
        print("Indexed",count,"native strips",flush=True)
    finally:
        disc.file.close()
        temp.unlink(missing_ok=True)
