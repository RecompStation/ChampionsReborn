"""Disc asset importer. No game process, emulated memory or frame capture."""
from pathlib import Path
import argparse
import math
import os
import shutil
import struct
import subprocess
import tempfile
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rta_scene as scene


def packets(data, start, end):
    if not 0 <= start < end <= len(data) or start % 4:
        raise ValueError("Bad packet extent")
    parts = []
    program = None
    i = start
    while i+4 <= end:
        word, = struct.unpack_from("<I", data, i)
        i += 4
        op = word >> 24 & 127
        n = word >> 16 & 255 or 256
        size = {32:4,48:16,49:16,74:n*8,80:(word&65535 or 65536)*16,81:(word&65535 or 65536)*16}.get(op,0)
        if op >= 96:
            size = n*2 if op&3==3 else n*((op>>2&3)+1)*(4>>(op&3))
        if i+size > end:
            raise ValueError("Truncated packet")
        if op == 20:
            program = word & 65535
        if op >= 96:
            if op == 105 and word&1023 == 0:
                if parts:
                    raise ValueError("Incomplete strip")
                parts = [(op,data[i:i+size])]
            elif parts:
                parts.append((op,data[i:i+size]))
                if len(parts)>9:
                    raise ValueError("Unknown strip")
            if parts and op == 101:
                if program not in (0x42,0x44,0x46,0x48):
                    raise ValueError(f"Unsupported mesh program {program}")
                if parts[-2][0]==106:
                    del parts[-2]  # auxiliary colour stream
                if program in (0x46,0x48):
                    parts.insert(3,(110,bytes((0,255,255,255))))
                yield scene.decode_strip(parts,4 if program in (0x44,0x48) else 3)
                parts = []
                program = None
        i += (size+3)&~3
    if parts:
        raise ValueError("Missing texture coordinates")


def model(data):
    if len(data)<48 or not data[18] or 44+4*data[18]>len(data):
        raise ValueError("Invalid model header")
    offsets = struct.unpack_from(f"<{data[18]+1}I",data,40)
    if offsets[0]<44+4*data[18]:
        raise ValueError("Invalid mesh directory")
    for start,end in zip(offsets,offsets[1:]):
        if start!=end:
            yield from packets(data,start,end)


class Disc:
    def __init__(self,path):
        self.file = path.open("rb")
        self.files = {k:(a,n) for k,a,n in scene.archives(self.file,path.stat().st_size)}
        self.archives = {k:(a,n) for k,a,n in scene.containers(self.file,self.files)}

    def read(self,offset,size):
        if not 0<size<=64<<20:
            raise ValueError("Invalid asset length")
        self.file.seek(offset)
        data = self.file.read(size)
        if len(data)!=size:
            raise ValueError("Truncated asset")
        return data

    def entries(self,key):
        matches = [v for k,v in self.archives.items() if k==key or k.endswith("/"+key)]
        if len(matches)!=1:
            raise ValueError("Specify a unique archive path")
        return {name:(at,size) for name,size,at,_ in scene.entries(self.file,*matches[0])}

    def equipment(self,cache):
        prefix = "bg/data/"+cache
        for item in scene.cache_pairs(self.file,self.files[prefix+".hdr"],self.files[prefix+".dat"]):
            yield item["family"].lower()+"/"+str(item["variant"]),item

    def pair(self,key,texture=None):
        pack,name = key.rsplit("/",1)
        if pack.endswith(".lmp"):
            entries = self.entries(pack)
            return self.read(*entries[name+".vif"]),self.read(*entries[(texture or name)+".tex"])
        cache,part = key.split("/",1)
        if cache not in ("eqcache","eqcache2","wcache") or texture:
            raise ValueError("Invalid equipment reference")
        for label,r in self.equipment(cache):
            if label==part:
                return self.read(r["offset"],r["length"]),self.read(r["textureOffset"],r["textureLength"])
        raise ValueError("Unknown equipment variant")

    def world(self,name):
        path = "bg/data/"+name
        start,length = self.archives[path+".gob/"+name+".lmp"]
        data = self.read(start,length)
        count, = struct.unpack_from("<I",data)
        if 4+count*12>length:
            raise ValueError("Bad world directory")
        for i in range(count):
            key,a,n = struct.unpack_from("<III",data,4+12*i)
            end = data.find(b"\0",key,key+256)
            if end>key and data[key:end].lower().endswith(b".world") and a+n<=length:
                return data[a:a+n]
        raise ValueError("No world geometry")

    def banks(self,name):
        start,length = self.files["bg/data/"+name+".tex"]
        table = self.read(start,min(2048,length))
        for pos in range(4,len(table)-11,12):
            key,at,n = struct.unpack_from("<III",table,pos)
            if key==0xfffffffe:
                break
            if at+n>length:
                raise ValueError("Invalid texture bank")
            if n:
                yield key,(start+at,n)


def records(world):
    n, = struct.unpack_from("<I",world)
    offset, = struct.unpack_from("<I",world,36)
    if not n or offset+60*n>len(world):
        raise ValueError("Bad world mesh table")
    for i in range(n):
        a,size,*rest = struct.unpack_from("<II6f2I3iHhhH",world,offset+i*60)
        if not size:  # non-mesh records
            continue
        tex,flags,x,y,z,bank,c,s,_ = rest[6:]
        if flags&1:
            u,v = (-1 if c&1 else 1),(-1 if c&2 else 1)
            matrix = (0,v,u,0) if c&4 else (u,0,0,v)
        else:
            matrix = (c/32768,-s/32768,s/32768,c/32768)
        yield a,a+size*16,(bank,tex),(matrix,(x/4,y/4,z/4)),rest[:6]


def put(out,*words):
    out.write(struct.pack("<"+"I"*len(words),*words))


def blob(out,data):
    put(out,len(data))
    out.write(data)


def write_strip(out,strip,material,transform=None):
    if not strip["triangles"]:
        return
    put(out,len(strip["indices"]),material,len(strip["triangles"]))
    for idx,(u,v) in zip(strip["indices"],strip["uv"]):
        x,y,z = strip["positions"][idx]
        a,b,c = strip["normals"][idx]
        if transform:
            (xx,xy,yx,yy),(tx,ty,tz) = transform
            x,y,z = 4*x+tx,4*y+ty,4*z+tz
            x,y = x*xx+y*xy,x*yx+y*yy
            a,b = a*xx+b*xy,a*yx+b*yy
        weights = bytes(k for j,w in strip["skin"][idx] for k in (j,round(w*255)))
        out.write(struct.pack("<8f8s",x,y,z,a,b,c,u,v,weights))
    out.write(bytes(i for face in strip["triangles"] for i in face))


def build(disc,key,out,clip=None,texture=None):
    out.write(b"CAR1")
    if key.startswith("world/"):
        if clip or texture:
            raise ValueError("World geometry has its own materials")
        blob(out,b"")
        name = key[6:]
        data = disc.world(name)
        banks = dict(disc.banks(name))
        groups = {}
        for _,_,(bank,offset),_,_ in records(data):
            if offset:
                groups.setdefault(bank,set()).add(offset)
        put(out,len(groups))
        refs = {}
        for bank,offsets in groups.items():
            blob(out,disc.read(*banks[bank]))
            put(out,len(offsets))
            for offset in sorted(offsets):
                refs[bank,offset] = len(refs)+1
                put(out,offset)
        for a,end,pair,transform,_ in records(data):
            if not pair[1]:  # No colour material (occlusion helpers)
                continue
            for strip in packets(data,a,end):
                write_strip(out,strip,refs.get(pair,0),transform)
    else:
        pieces = key.split("+")
        if len(pieces)>64:
            raise ValueError("Too many model parts")
        motion = b""
        if clip:
            archive,action = clip.rsplit("/",1)
            motion = disc.read(*disc.entries(archive)[action+".anm"])
        blob(out,motion)
        models = []
        textures = []
        for piece in pieces:
            data,tex = disc.pair(piece,texture)
            # Some effect meshes ship with an empty TEX and a palette only.
            # Keep their geometry, with material zero (untextured).
            if len(tex)==1616 and tex[:8]==bytes.fromhex("0000000005004800") and not any(tex[1280:]):
                print("No image payload for "+piece+", rendering untextured",flush=True)
                material = 0
            else:
                textures.append(tex)
                material = len(textures)
            models.append((material,data))
        put(out,len(textures))
        for tex in textures:
            blob(out,tex)
            put(out,1,0)
        for material,data in models:
            for strip in model(data):
                write_strip(out,strip,material)
    put(out,0)

ENGINE = Path(__file__).resolve().parents[1]


def compile_viewer(folder,interactive):
    windows = os.name=="nt"
    exe = folder/("native-assets.exe" if windows else "native-assets")
    cxx = ENGINE/"tools/portable/llvm-mingw/bin/clang++.exe" if windows else os.environ.get("CXX","c++")
    cmd = [cxx,"-std=c++20","-O2","-I",ENGINE/"runtime/include",ENGINE/"tools/native_assets.cpp","-o",exe]
    if windows:
        cmd.append("-static")
    if interactive:
        cmd.append("-DASSET_VIEWER")
        if windows:
            sdl = ENGINE/"third_party/sdl2"
            cmd.extend(["-I",sdl/"include/SDL2",sdl/"lib/libSDL2.dll.a"])
            shutil.copyfile(sdl/"bin/SDL2.dll",folder/"SDL2.dll")
        else:
            import shlex
            flags = subprocess.check_output(["pkg-config","--cflags","--libs","sdl2"],text=True)
            cmd.extend(shlex.split(flags))
    subprocess.run(cmd,check=True)
    return exe


def catalog(disc):
    for name in disc.files:
        if name.endswith(".tex") and name[:-3]+"gob/"+name.split("/")[-1][:-3]+"lmp" in disc.archives:
            yield "world/"+Path(name).stem
    for name,extent in disc.archives.items():
        keys = {k for k,*_ in scene.entries(disc.file,*extent)}
        for k in sorted(keys):
            if k.endswith(".vif") and k[:-4]+".tex" in keys:
                yield name+"/"+k[:-4]
    for cache in ("eqcache","eqcache2","wcache"):
        if "bg/data/"+cache+".hdr" in disc.files:
            for label,_ in disc.equipment(cache):
                yield cache+"/"+label


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso",type=Path)
    parser.add_argument("model",nargs="?",default="world/hub",help="Asset key, optionally followed by @archive.lmp/clip")
    parser.add_argument("--list",action="store_true")
    parser.add_argument("--clip")
    parser.add_argument("--texture",help="Alternative TEX stem in the same LMP")
    parser.add_argument("--output",type=Path,help="Render to a new PPM instead of opening a window")
    parser.add_argument("--frame",type=float,default=0)
    parser.add_argument("--yaw",type=float,default=12)
    parser.add_argument("--pitch",type=float)
    parser.add_argument("--zoom",type=float,default=1)
    options=parser.parse_args()
    key,_,clip=options.model.strip().lower().partition("@")
    disc=Disc(options.iso)
    if options.list:
        for label in catalog(disc):
            print(label)
        return
    pitch=options.pitch if options.pitch is not None else (60 if key.startswith("world/") else 15)
    if not all(map(math.isfinite,(options.frame,options.yaw,pitch,options.zoom))) or not .25<=options.zoom<=256:
        parser.error("Invalid camera settings")
    if options.output and options.output.exists():
        parser.error("Choose a new output file")
    with tempfile.TemporaryDirectory(prefix="champions-assets-") as tmp:
        root=Path(tmp)
        print("Importing "+key+" from disc...",flush=True)
        with (root/"asset.bin").open("wb") as stream:
            build(disc,key,stream,options.clip or clip,options.texture)
        disc.file.close()
        print("Preparing native renderer...",flush=True)
        exe=compile_viewer(root,not options.output)
        command=[exe,"asset.bin"]
        if options.output:
            command.extend([str(options.frame),str(math.radians(options.yaw)),str(math.radians(pitch)),
                            str(options.zoom),"preview.ppm"])
        else:
            command.append(key+"   |   Drag: orbit   Right drag: pan   Wheel: zoom   Space: pause   R: reset")
        subprocess.run(command,cwd=root,check=True)
        if options.output:
            with options.output.open("xb") as stream:
                stream.write((root/"preview.ppm").read_bytes())
        print("Preview closed" if not options.output else "Preview rendered",flush=True)


if __name__=="__main__":
    try:
        main()
    except (KeyError,ValueError,struct.error,subprocess.CalledProcessError,OSError) as exc:
        raise SystemExit("Could not preview asset: "+str(exc)) from None
