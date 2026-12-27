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


def equipment_directory(disc, prefix):
    header = disc.read(*disc.files[prefix+'.hdr'])
    base, limit = disc.files[prefix+'.dat']
    count, = struct.unpack_from('<I',header)
    result = {}
    if count > (len(header)-4)//12:
        raise ValueError('Invalid equipment index')
    for i in range(count):
        off, key, num = struct.unpack_from('<III', header, 4+i*12)
        family = header[key:header.index(0,key,key+256)].decode('ascii').lower()
        if not family or num%2 or off+8*num > len(header):
            raise ValueError('Invalid equipment group')
        variants = result.setdefault(family,{})
        for j in range(0,num,2):
            variant,n,t,other,m,v = struct.unpack_from('<HHIHHI',header,off+8*j)
            if variant in variants or variant!=other or not n or not m or t+n!=v or (v+m)*2048>limit:
                raise ValueError('Invalid equipment extent')
            variants[variant] = ((base+v*2048,m*2048),(base+t*2048,n*2048))
    return result


def empty_model_texture(tex):
    # Valid small textures can have the same length and zero sector padding.
    return len(tex)==1616 and tex[:8]==bytes.fromhex("0000000005004800") and not any(tex[1280:])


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
        cache,family,variant = key.rsplit("/",2)
        if "/" not in cache:
            cache="bg/data/"+cache
        folder,stem=cache.rsplit("/",1)
        if folder not in ("bg/data","data") or stem not in ("eqcache","eqcache2","wcache") or texture:
            raise ValueError("Invalid equipment reference")
        if not hasattr(self,"_gear"):
            self._gear={}
        if cache not in self._gear:
            self._gear[cache]=equipment_directory(self,cache)
        try:
            mesh,image=self._gear[cache][family][int(variant)]
        except KeyError as exc:
            raise ValueError("Unknown equipment variant") from exc
        return self.read(*mesh),self.read(*image)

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


def terrain_banks(placements,banks,seed):
    keys = {k for _,_,(k,t),_,_ in placements if t}
    if keys<=banks.keys():
        return banks
    result = {}
    for key in keys:
        variants = [banks[key*4+i] for i in range(4) if key*4+i in banks]
        if not variants:
            raise ValueError(f"Missing sector bank {key}")
        result[key] = variants[seed%len(variants)]
    return result


def write_terrain(disc,out,data,placements,banks,bank_variant=None):
    placements=list(placements)
    groups = {}
    for _,_,(bank,offset),_,_ in placements:
        if offset and (bank_variant is None or bank in banks):
            groups.setdefault(bank,set()).add(offset)
    put(out,len(groups))
    refs = {}
    for bank,offsets in groups.items():
        blob(out,disc.read(*banks[bank]))
        put(out,len(offsets))
        for offset in sorted(offsets):
            refs[bank,offset] = len(refs)+1
            put(out,offset)
    for a,end,pair,transform,_ in placements:
        if not pair[1] or pair not in refs:  # occlusion helpers or outside selected group
            continue
        for strip in packets(data,a,end):
            write_strip(out,strip,refs.get(pair,0),transform)
    return refs


def build(disc,key,out,clip=None,texture=None,*,vq=False,bank_variant=None,region=None,assembly=None):
    out.write(b"CAQ1" if vq else b"CAR1")
    if key.startswith("world/"):
        if clip or texture:
            raise ValueError("World geometry has its own materials")
        blob(out,b"")
        name = key[6:]
        data = disc.world(name)
        banks = dict(disc.banks(name))
        if bank_variant is not None:
            group, variant = bank_variant
            refs = {k for _,_,(k,t),_,_ in records(data) if t}
            if (not vq or not 0<=variant<4 or group not in refs or refs<=banks.keys()
                    or not refs<={k//4 for k in banks} or 4*group+variant not in banks):
                raise ValueError("Invalid grouped terrain variant")
            banks = {group:banks[4*group+variant]}
        placements = records(data)
        if assembly:
            if region or bank_variant is not None:
                raise ValueError("Cannot crop assembled rooms")
            placements,banks = assembly(disc,data,records)
        if vq and region is None and assembly is None and bank_variant is None:
            # Full CON room sheets use the same grouped bank IDs as a crop.
            # Resolve only material-bearing sectors and keep the native IDs
            # for direct layouts. Room rotation remains the assembler's job.
            placements = list(placements)
            banks = terrain_banks(placements,banks,0)
        if region:
            x,y,radius,seed = region
            placements = [row for row in placements if row[4][0]<=x+radius and row[4][3]>=x-radius
                          and row[4][1]<=y+radius and row[4][4]>=y-radius]
            banks = terrain_banks(placements,banks,seed)
        write_terrain(disc,out,data,placements,banks,bank_variant)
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
            if empty_model_texture(tex):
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
        # Some donor clips omit a terminal attachment. Only fold that
        # weight into its parent when a companion rig proves the hierarchy.
        resolve=getattr(disc,"attachment_parent",None)
        local_clip=motion and resolve and len(pieces)==1 and pieces[0].rsplit("/",1)[0]==archive
        joints=struct.unpack_from("<I",motion)[0] if local_clip else 0
        parent=None
        for material,data in models:
            for strip in model(data):
                if joints:
                    for weights in strip["skin"]:
                        for i,(bone,weight) in enumerate(weights):
                            if bone==joints and weight:
                                if parent is None:parent=resolve(archive,motion)
                                weights[i]=(parent,weight)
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
