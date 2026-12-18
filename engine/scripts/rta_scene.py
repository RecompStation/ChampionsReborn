"""Inspect the player's ISO or compare read-only scene captures. Standard library only."""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import struct


def archives(stream, size):
    # Follow actual ISO9660 directory extents, independent of region and LBA.
    def read(at, length):
        if at + length > size or length > 16 << 20:
            raise ValueError("Invalid directory bounds")
        stream.seek(at)
        data = stream.read(length)
        if len(data) != length:
            raise ValueError("Truncated ISO")
        return data

    def extent(data, i):
        sector, length = struct.unpack_from("<I4xI", data, i+2)
        if sector*2048 + length > size:
            raise ValueError("Extent outside ISO")
        return sector*2048, length

    pvd = read(16*2048, 2048)
    if pvd[:7] != b"\1CD001\1" or struct.unpack_from("<H", pvd, 128)[0] != 2048:
        raise ValueError("Expected a 2048-byte sector ISO9660 image")
    pending = [("", *extent(pvd,156))]
    seen = set()
    while pending:
        prefix, at, length = pending.pop()
        if at in seen:
            continue
        seen.add(at)
        data = read(at,length)
        i = 0
        while i < len(data):
            n = data[i]
            if not n:
                i += 2048-i%2048
                continue
            if n < 34 or i+n > len(data) or data[i+32] > n-33:
                raise ValueError("Invalid directory record")
            raw = data[i+33:i+33+data[i+32]]
            if raw not in (b"\0", b"\1"):
                name = prefix+raw.split(b";")[0].decode("ascii").lower()
                if data[i+25]&2:
                    pending.append((name+"/", *extent(data,i)))
                elif name.endswith((".lmp",".gob",".hdr",".dat",".tex")):
                    yield name, *extent(data,i)
            i += n


def entries(stream, start, length):
    stream.seek(start)
    directory = stream.read(min(length, 1 << 20))
    if len(directory)<4:
        raise ValueError("Short header")
    count, = struct.unpack_from("<I",directory)
    if count>65536 or 4+12*count>len(directory):
        raise ValueError("Unknown directory")
    for i in range(count):
        name, offset, size = struct.unpack_from("<III", directory, 4+12*i)
        end = directory.find(b"\0", name, name+256)
        if end<=name or offset+size>length or name<4+12*count:
            raise ValueError("Bad LMP entry")
        key = directory[name:end].decode("ascii").lower()
        if key.endswith((".tex",".vif",".anm")):
            stream.seek(start+offset)
            yield key, size, start+offset, stream.read(min(768,size) if key.endswith(".tex") else min(40,size))


def signature(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte)*16777619) & 0xffffffff
    return value


def decode_strip(parts,stride=4):
    """Decode three- and four-slot RTA strip position, normal, scatter, skin, seams, tags and UV."""
    if [op for op,_ in parts] != [105,106,105,110,109,108,101]:
        raise ValueError("Unsupported strip layout")
    pos,normal,scatter,weights,seams,tags,uv = (data for _,data in parts)
    n = len(pos)//6
    count = len(uv)//4
    if not (stride in (3,4) and 0<n<=41 and 3<=count<=(63 if stride==4 else 83) and len(normal)==3*n and len(scatter)==6*(n+2)
            and len(tags)==stride*16-32 and struct.unpack_from("<H",tags)[0]==0x8000+count):
        raise ValueError("Invalid strip sizes")
    skin = []
    records = iter(struct.iter_unpack("<4B",weights))
    while len(skin)<n:
        x,y,z,w = next(records,(0,0,255,0))
        if z==255:
            if not w or y!=255:
                raise ValueError("Invalid rigid run")
            skin.extend([[(x,255)]]*min(w,n-len(skin)))
        else:
            row = [(x,y),(z,w)]
            if y+w<255:
                x,y,z,w = next(records,(255,0,255,0))
                row.append((x,y))
                if z!=255:
                    row.append((z,w))
            skin.append(row)
    if any(sum(w for _,w in row)!=255 or any(j%4 for j,_ in row) for row in skin):
        raise ValueError("Invalid joint data")
    slots = [None]*count
    copies = []

    def place(address,index):
        slot = (address&32767)//stride
        if slot>=count or index is None:
            raise ValueError("Invalid strip destination")
        slots[slot] = (index,bool(address&32768))

    for i,(a,b,c) in enumerate(struct.iter_unpack("<3H",scatter[12:])):
        place(a,i)
        if b!=c:
            copies.append((b,c))
    if len(seams)<8 or len(seams)!=8*(1+struct.unpack_from("<H",seams)[0]):
        raise ValueError("Invalid seam table")
    copies.extend(struct.iter_unpack("<2H",seams[8:]))
    for a,b in copies:
        source = (a&32767)//stride
        if a!=b:
            if source>=count or slots[source] is None:
                raise ValueError("Invalid seam source")
            place(b,slots[source][0])
    if None in slots:
        raise ValueError("Incomplete strip")
    faces = []
    for i in range(2,count):
        tri = [i-2+(i%2),i-1-(i%2),i]
        if not slots[i][1] and len({slots[j][0] for j in tri})==3:
            faces.append(tri)
    return dict(key=signature(pos), positions=[[c/16 for c in v] for v in struct.iter_unpack("<3h",pos)],
                normals=[[c/127 for c in v] for v in struct.iter_unpack("<3b",normal)],
                skin=[[(j//4,w/255) for j,w in row] for row in skin],
                indices=[i for i,_ in slots], uv=[[c/16 for c in v] for v in struct.iter_unpack("<2h",uv)],
                triangles=faces)


def strips(data):
    """Read the first VIF model stream. MSCAL precedes its UV upload."""
    if len(data)<48:
        raise ValueError("Missing model directory")
    i,end = struct.unpack_from("<II",data,40)
    if i<48 or i%4 or not i<end<=len(data):
        raise ValueError("Bad model extent")
    pending = False
    parts = []
    while i+4<=end:
        word, = struct.unpack_from("<I",data,i)
        i += 4
        op = (word>>24)&127
        n = (word>>16)&255 or 256
        size = {32:4,48:16,49:16,74:n*8,80:(word&65535 or 65536)*16,81:(word&65535 or 65536)*16}.get(op,0)
        if op>=96:
            size = n*2 if op&3==3 else n*((op>>2&3)+1)*(4>>(op&3))
            if op==0x69 and word&1023==0:
                pending = False
                parts = []
            if len(parts)<8:
                parts.append((op,data[i:i+size]))
        if i+size>end:
            raise ValueError("Truncated VIF command")
        if op==0x14:
            pending = word&65535==0x44
        elif pending and op==0x65:
            yield decode_strip(parts)
            pending = False
            parts = []
        i += (size+3)&~3
    if pending:
        raise ValueError("Missing UV upload")


def link_strips(meta,assets,iso):
    pairs = {(archive,p["family"],p["variant"]):p
             for archive,items in assets["equipment"].items() for p in items}
    cache = {}
    if not meta["strips"]:
        return
    with iso.open("rb") as stream:
        # Archive models (including NPCs and gates) can bypass equipment
        # submissions. Keep every possible source when a mesh is reused.
        for archive,items in assets["archives"].items():
            for item in items:
                if "offset" not in item or item["bytes"]>16<<20:
                    continue
                stream.seek(item["offset"])
                try:
                    for strip in strips(stream.read(item["bytes"])):
                        target = meta["strips"].get(str(strip["key"]))
                        if target is not None:
                            candidate = [archive,item["name"]]
                            names = target.setdefault("models",[])
                            if candidate not in names:
                                names.append(candidate)
                except ValueError:
                    # Other microprograms have their own formats.
                    continue
        for binding in meta["bindings"]:
            for name in binding.get("candidates",[]):
                key = tuple(name)
                if key not in pairs:
                    continue
                if key not in cache:
                    pair = pairs[key]
                    cache[key] = set()
                    if pair["length"]>16<<20:
                        continue
                    stream.seek(pair["offset"])
                    try:
                        for strip in strips(stream.read(pair["length"])):
                            cache[key].add(str(strip["key"]))
                    except ValueError:
                        meta.setdefault("unsupportedMeshes",[]).append(name)
                for k in sorted(cache[key].intersection(meta["strips"])):
                    match = dict(asset=name,player=binding["player"],mesh=binding["mesh"])
                    owners = meta["strips"][k].setdefault("candidates",[])
                    if match not in owners:
                        owners.append(match)


def link(meta, assets):
    """Resolve only candidate names. Different skins can share one VIF header."""
    index = collections.defaultdict(list)
    for archive,items in assets["archives"].items():
        by_name = {i["name"]:i for i in items}
        for mesh in items:
            if "signature" not in mesh:
                continue
            texture = by_name.get(mesh.get("textureCandidate"), {})
            dims = texture.get("dimensions", (0,0))
            index[(mesh["signature"],)+tuple(dims)].append(
                (texture.get("textureSample"),[archive,mesh["name"],texture.get("name")]))
    for archive,pairs in assets["equipment"].items():
        for pair in pairs:
            index[pair["signature"],pair["width"],pair["height"]].append(
                (pair["textureSample"],[archive,pair["family"],pair["variant"]]))
    for binding in meta["bindings"]:
        if binding["mesh"]:
            key = binding["signature"],binding["width"],binding["height"]
            binding["candidates"] = [item for sample,item in index.get(key,[])
                                     if sample and sample==binding.get("textureSample")]


def camera_space(camera, xyz):
    # Original frustum routine takes the dot products against each axis.
    return [camera[9+j]+sum(xyz[i]*camera[i*3+j] for i in range(3)) for j in range(3)]


def wireframe(path, page=None, mesh=None):
    """SVG in GS framebuffer pixels. No rasterization or depth rejection."""
    raw = path.with_suffix(".draw").read_bytes()
    clips = collections.Counter(st[9] for st,_ in draws(raw))
    if not clips:
        raise ValueError("Frame has no draws")
    clip = clips.most_common(1)[0][0]
    width,height = ((clip>>16)&2047)+1, ((clip>>48)&2047)+1
    print(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}">')
    print('<rect width="100%" height="100%" fill="#121620"/>')
    for state, vertices in draws(raw):
        attr,tex = state[:2]
        if mesh is not None and attr>>32!=mesh:
            continue
        if page is not None and (not attr&16 or tex&16383!=page):
            continue
        if len(vertices)!=3:
            continue
        x0,y0 = state[8]&65535,(state[8]>>32)&65535
        points = " ".join(f"{(v[0]-x0)/16:g},{(v[1]-y0)/16:g}" for v in vertices)
        hue = (tex&16383)*137%360
        print(f'<polygon points="{points}" stroke="hsl({hue},70%,65%)" stroke-width=".3" fill="none"/>')
    print('</svg>')


def cache_pairs(stream, header, payload):
    # Each HDR group names one equipment family. Adjacent records give
    # texture and model lengths and positions in sectors of the DAT file.
    start, length = header
    base, size = payload
    if length>16<<20:
        raise ValueError("Oversized equipment index")
    stream.seek(start)
    hdr = stream.read(length)
    count, = struct.unpack_from("<I",hdr)
    if 4+12*count>length:
        raise ValueError("Bad equipment index")
    for i in range(count):
        off,key,num = struct.unpack_from("<III",hdr,4+i*12)
        end = hdr.find(b"\0",key,key+256)
        if end<=key or num%2 or off+8*num>length:
            raise ValueError("Invalid equipment group")
        family = hdr[key:end].decode("ascii")
        for j in range(0,num,2):
            variant,n,t,other,m,v = struct.unpack_from("<HHIHHI",hdr,off+8*j)
            if variant!=other or not n or not m or t+n!=v or (v+m)*2048>size:
                raise ValueError("Invalid equipment pair")
            stream.seek(base+t*2048)
            width,height = struct.unpack("<HH",stream.read(4))
            stream.seek(base+t*2048+512)
            sample = signature(stream.read(256))
            stream.seek(base+v*2048)
            yield dict(family=family, variant=variant, textureOffset=base+t*2048, textureLength=n*2048, offset=base+v*2048, length=m*2048, width=width, height=height,
                       signature=signature(stream.read(40)),textureSample=sample)


def containers(stream,files):
    for path,(start,size) in files.items():
        if path.endswith(".lmp"):
            yield path,start,size
        elif path.endswith(".gob"):
            stream.seek(start)
            table = stream.read(min(size,2048))
            for name,offset,length in struct.iter_unpack("<32sII",table[:len(table)//40*40]):
                name = name.split(b"\0")[0].decode("ascii").lower()
                if not name:
                    break
                if offset<2048 or offset+length>size:
                    raise ValueError("Bad GOB extent in "+path)
                if name.endswith(".lmp"):
                    yield path+"/"+name,start+offset,length


def catalog(path):
    result = {"schema":1, "archives":{}, "unparsed":[]}
    with path.open("rb") as stream:
        files = {k:(a,n) for k,a,n in archives(stream,path.stat().st_size)}
        result["equipment"] = {}
        for name,extent in files.items():
            if name.split("/")[-1] in ("eqcache.hdr","eqcache2.hdr","wcache.hdr"):
                result["equipment"][name] = list(cache_pairs(stream,extent,files[name[:-3]+"dat"]))
        for archive, at, size in containers(stream,files):
            try:
                items = list(entries(stream,at,size))
            except ValueError:
                result["unparsed"].append(archive)
                continue
            names = {name for name,_,_,_ in items}
            assets = []
            for name, length, offset, data in items:
                item = {"name":name,"bytes":length}
                if name.endswith(".tex") and length>=4:
                    item["dimensions"] = struct.unpack_from("<HH",data)
                    if length>=768:
                        item["textureSample"] = signature(data[512:768])
                if name.endswith(".vif") and length>=36:
                    item["offset"] = offset
                    item["socketTable"] = data[34]*16
                    if length>=40:
                        item["signature"] = signature(data)
                    pair = name[:-4]+".tex"
                    if pair in names:
                        item["textureCandidate"] = pair
                if name.endswith(".anm") and length>=12:
                    joints, frames, offset = struct.unpack_from("<III",data)
                    if 0<joints<=64 and offset<length:
                        item.update(joints=joints, frames=frames, stream=offset)
                assets.append(item)
            result["archives"][archive] = assets
    if not result["archives"]:
        raise ValueError("No readable LMP archives")
    return result


STATE = struct.Struct("<11Q")
VERTEX = struct.Struct("<4I3f3I")
COUNTS = (1,2,2,3,3,3,2,1)


def draws(raw):
    if raw[:4]!=b"RGS1" or raw[-4:]!=b"DONE":
        raise ValueError("Incomplete, oversized or unknown draw stream")
    i = 4
    while i<len(raw)-4:
        if i+STATE.size>len(raw)-4:
            raise ValueError("Short draw state")
        state = STATE.unpack_from(raw,i)
        i += STATE.size
        n = COUNTS[state[0]&7]
        if i+n*VERTEX.size>len(raw)-4:
            raise ValueError("Short vertex stream")
        vertices = [VERTEX.unpack_from(raw,i+j*VERTEX.size) for j in range(n)]
        i += n*VERTEX.size
        yield state, vertices
    if i!=len(raw)-4:
        raise ValueError("Misaligned draw stream")


def inspect(path):
    meta = json.loads(path.read_text())
    if meta["schema"]!=1:
        raise ValueError("Unknown scene schema")
    raw = path.with_suffix(".draw").read_bytes()
    for obj in meta["objects"]:
        if meta["camera"] and obj["position"]:
            obj["cameraSpace"] = camera_space(meta["camera"],obj["position"])
    materials = collections.Counter()
    primitives = collections.Counter()
    meta["strips"] = {}
    for number,(state,vertices) in enumerate(draws(raw)):
        attr,tex,sampling,wrap,blend,test,frame,zbuf,origin,clip,texa = state
        key = attr>>32
        attr &= 0xffffffff
        if key:
            spans = meta["strips"].setdefault(str(key),{"ranges":[]})["ranges"]
            if spans and spans[-1][1]==number:
                spans[-1][1] += 1
            else:
                spans.append([number,number+1])
        primitives[str(attr&7)] += 1
        # A GS texture address can be reused. Keep the full binding state.
        materials[attr,tex,sampling,wrap,blend,test,frame,zbuf,texa] += 1
    meta["primitives"] = primitives
    meta["materials"] = [{"state":[hex(x) for x in key], "draws":count,
                          "texturePage":(key[1]&16383) if key[0]&16 else None}
                         for key,count in materials.most_common()]
    meta["drawHash"] = hashlib.sha256(raw).hexdigest()
    return meta


def compare(a,b):
    left,right = inspect(a),inspect(b)
    diff = sorted(k for k in left.keys() | right.keys() if left.get(k)!=right.get(k))
    return {"equal":not diff,"changed":diff}


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="mode",required=True)
    for name in ("catalog","inspect","compare","wireframe"):
        cmd = commands.add_parser(name)
        cmd.add_argument("path",type=Path)
        if name=="wireframe":
            cmd.add_argument("--page",type=int)
            cmd.add_argument("--mesh",type=int)
        if name=="inspect":
            cmd.add_argument("--iso",type=Path)
        if name=="compare":
            cmd.add_argument("other",type=Path)
    args = parser.parse_args()
    if args.mode=="wireframe":
        wireframe(args.path,args.page,args.mesh)
    elif args.mode=="inspect":
        result = inspect(args.path)
        if args.iso:
            assets = catalog(args.iso)
            link(result,assets)
            link_strips(result,assets,args.iso)
        print(json.dumps(result,indent=2))
    elif args.mode=="compare":
        print(json.dumps(compare(args.path,args.other)))
    else:
        print(json.dumps(catalog(args.path),indent=2))
