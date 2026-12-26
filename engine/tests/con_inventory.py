"""Report native model/animation coverage and data dependencies per local disc."""
import argparse
from collections import Counter
from contextlib import closing
import io
import json
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_scene as scene
from con_story import Progress, Room, Dialogue
from rta_campaigns import require


def decode(proc,kind,data):
    proc.stdin.write(struct.pack("<II",kind,len(data)))
    proc.stdin.write(data)
    proc.stdin.flush()
    result=proc.stdout.readline().decode().strip()
    if not result:raise RuntimeError("Native reader stopped")
    if result.startswith("error"):raise ValueError(result)
    return int(result)


def validate_equipment(profile,results,fallbacks):
    folders=["bg/data"] if profile=="con-us" else ["bg/data","data"]
    sizes={"eqcache":3686,"eqcache2":3686,"wcache":3869}
    expected={folder+"/"+cache:n for folder in folders for cache,n in sizes.items()}
    require({k:v["pairs"] for k,v in results.items()}==expected,"Incomplete equipment cache")
    # Keep alternate bindings visible. New substitutions need review.
    known={"eqcache/wem_lethhelmet/24":"eqcache2/wem_lethhelmet/24",
           "eqcache2/bf_chaingloves/21":"eqcache/bf_chaingloves/21"}
    for key,info in fallbacks.items():
        require(any(key==folder+"/"+src and info["alternate"]==folder+"/"+dst
                    for folder in folders for src,dst in known.items()),
                "Unexpected equipment substitution "+key)


def equipment(source,proc):
    """Resolve every physical cache through the same pair lookup used by outfits."""
    results={}
    errors={}
    keys={}
    for path in sorted(source.files):
        if not path.endswith(("/eqcache.hdr","/eqcache2.hdr","/wcache.hdr")):continue
        prefix=path[:-4]
        directory=scene.assets.equipment_directory(source,prefix)
        labels={family+"/"+str(v) for family,variants in directory.items() for v in variants}
        stem=prefix.split("/")[-1]
        group="armor" if stem.startswith("eqcache") else "weapons"
        require(keys.setdefault(group,labels)==labels,"Equipment binding mismatch in "+prefix)
        counts=results[prefix]=dict(families=len(directory),pairs=len(labels),decoded=0,faces=0)
        for family,variants in directory.items():
            for variant in variants:
                key=f"{prefix}/{family}/{variant}"
                try:
                    out=io.BytesIO()
                    scene.assets.build(source,key,out)
                    faces=decode(proc,2,out.getvalue())
                    require(faces>0,"Empty equipment geometry")
                    counts["decoded"]+=1
                    counts["faces"]+=faces
                except (KeyError,IndexError,ValueError,struct.error) as exc:
                    errors[key]=str(exc)
        print(prefix,counts,flush=True)
    validate_equipment(source.index["profile"],results,source.gear_fallbacks)
    return dict(profile=source.index["profile"],equipment=results,errors=errors,
                fallbacks=source.gear_fallbacks,bindings={k:sorted(v) for k,v in keys.items()})


def placements(source,proc):
    counts=Counter()
    errors={}
    usage={}
    for world,variants in source.index["worlds"].items():
        for archive,_,_ in variants:
            actors=scene.objects(source.read(*source.entries(archive)["objects.ob"]))
            for pack,mesh,image,clips in source.placement_assets(archive,actors):
                counts["placements"]+=1
                counts["animation_refs"]+=len(clips)
                for clip in clips or (None,):
                    key=(pack,mesh,image,clip)
                    usage.setdefault(key,set()).add(archive)
    results=[]
    for (pack,mesh,image,clip),archives in usage.items():
        results.append(dict(pack=pack,mesh=mesh,image=image,clip=clip,areas=sorted(archives)))
        try:
            out=io.BytesIO()
            scene.assets.build(source,pack+"/"+mesh,out,clip=pack+"/"+clip if clip else None,texture=image)
            counts["faces"]+=decode(proc,5,out.getvalue())
            counts["animated" if clip else "static"]+=1
        except (ValueError,KeyError,IndexError,struct.error) as exc:
            errors["/".join((pack,mesh,image,clip or "-"))]=str(exc)
    return dict(profile=source.index["profile"],counts=counts,bindings=results,errors=errors)


def inspect(source,proc,all_banks=False):
    stats=Counter()
    errors={}
    areas={}
    fallbacks=[]
    for name,variants in source.index["worlds"].items():
        for variant,(archive,member,path) in enumerate(variants):
            try:
                room=Room(source,name,Progress(),variant)
                actors=list(scene.objects(room.read("objects.ob")))
                kinds=Counter(k for k,_,_,_ in actors)
                area=areas[archive]=dict(world=name,geometry=member,bank=path,
                    objects=kinds,imports=sorted(room.script.imports),exports=sorted(room.script.exports))
                area.update(room.travel_manifest(actors))
                stats["portals"]+=len(area["portals"])
                stats["arrival_markers"]+=len(area["arrivals"])
                stats["travel_references"]+=len(area["travel"])
                stats["world_scripts"]+=1
                if all_banks:
                    area["bank_textures"]=0
                    for sector,(start,size) in scene.banks(source,path).items():
                        try:
                            count=decode(proc,4,source.read(start,size))
                            area["bank_textures"]+=count
                            stats["terrain_banks"]+=1
                            stats["bank_textures"]+=count
                        except ValueError as exc:
                            errors[f"{path}#{sector}"]=str(exc)
                for file in room.entries:
                    if file.endswith(".cut"):
                        room.timeline(file[:-4])
                        stats["cut_timelines"]+=1
                    if file.endswith(".dbin"):
                        require(len(room.read(file))%1096==0,"Dialogue stride "+file)
                        stats["dialogue_tables"]+=1
                if any(k.endswith(".dbin") for k in room.entries):
                    words=Dialogue(room)
                    area["voice_ranges"]=len(words.tracks[0])
                    stats["voice_ranges"]+=len(words.tracks[0])
            except (ValueError,KeyError,IndexError,struct.error) as exc:
                errors[archive]=str(exc)
    for archive in source.archives:
        entries=source.entries(archive)
        for name,extent in entries.items():
            key=archive+"/"+name
            try:
                if name.endswith(".anm"):
                    clip=source.read(*extent)
                    if name=="skintest.anm" and len(clip)==116 and not any(clip[:4]):
                        stats["zero_bone_test_clips"]+=1
                        continue
                    stats["frames"]+=decode(proc,1,clip)
                    stats["rig_clips"]+=1
                elif name.endswith(".vif"):
                    out=io.BytesIO()
                    scene.assets.build(source,key[:-4],out)
                    stats["faces"]+=decode(proc,2,out.getvalue())
                    tex=entries[name[:-4]+".tex"]
                    empty=tex[1]==1616 and scene.assets.empty_model_texture(source.read(*tex))
                    if empty:fallbacks.append(key)
                    stats["untextured_models" if empty else "textured_models"]+=1
                elif name.endswith(".tex") and name[:-4]+".vif" not in entries:
                    tex=source.read(*extent)
                    if name in ("blank.tex","bigblank.tex") and len(tex)==1616 and tex[128:140]==bytes.fromhex("00800000000000100e000000") and not any(tex[140:]):
                        stats["blank_placeholders"]+=1
                        continue
                    decode(proc,3,tex)
                    stats["standalone_textures"]+=1
                elif name.endswith(".vag"):
                    header=source.read(extent[0],min(48,extent[1]))
                    require(header[:4]==b"VAGp" and len(header)==48,"Unknown VAG header")
                    size,rate=struct.unpack_from(">II",header,12)
                    require(size%16==0 and size<=extent[1]-48 and rate>0,"Bad VAG extent")
                    stats["sound_headers"]+=1
            except (ValueError,KeyError,IndexError,struct.error,StopIteration) as exc:
                errors[key]=str(exc)
    return dict(profile=source.index["profile"],counts=stats,areas=areas,fallbacks=fallbacks,errors=errors)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reader",type=Path)
    parser.add_argument("roots",type=Path,nargs="+")
    mode=parser.add_mutually_exclusive_group()
    mode.add_argument("--all-banks",action="store_true")
    mode.add_argument("--equipment",action="store_true")
    mode.add_argument("--placements",action="store_true")
    args=parser.parse_args()
    failed=False
    expected=None
    with subprocess.Popen([args.reader],stdin=subprocess.PIPE,stdout=subprocess.PIPE) as proc:
        for root in args.roots:
            with closing(scene.Donor(root)) as source:
                if args.placements:
                    report=placements(source,proc)
                elif args.equipment:
                    report=equipment(source,proc)
                    if expected is None:expected=report["bindings"]
                    require(expected==report["bindings"],"Regional equipment bindings differ")
                else:
                    report=inspect(source,proc,args.all_banks)
            suffix="-placements.json" if args.placements else "-gear.json" if args.equipment else "-assets.json"
            path=args.reader.parent/(report["profile"]+suffix)
            path.write_text(json.dumps(report,indent=2)+"\n")
            failed|=bool(report["errors"])
            print(report["profile"],report.get("counts","equipment"),Counter(report["errors"].values()).most_common(8),flush=True)
        proc.stdin.close()
        sys.exit(proc.wait() or failed)
