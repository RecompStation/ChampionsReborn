"""Check generated CON objects against local Reborn host data without touching saves."""
import argparse
from collections import Counter,defaultdict
from contextlib import closing
import hashlib
import json
from pathlib import Path
import random
import struct
import sys

ENGINE=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ENGINE/"scripts"))
import con_scene as scene
import con_entry_assets as entry
from con_audit import members
from rta_campaigns import require


def host_registry(iso):
    profiles=json.loads((ENGINE/"profiles.json").read_bytes())
    profile=next(p for p in profiles if p["size"]==iso.stat().st_size)
    game=profile["game"]
    image=(ENGINE/"games"/game/"disc"/profile["boot"]).read_bytes()
    require(hashlib.sha256(image).hexdigest()==profile["elfSha256"].lower(),"Unexpected host build")
    # Read the actor factory's exact and family comparisons. Require a
    # name address loaded into a1 at the matching call, not just an ELF string.
    calls={"rta":(0x0c056708,0x0c0ee068),"rta-eu-101":(0x0c056705,0x0c0ee6a8)}[game]
    def word(pos):return struct.unpack_from("<I",image,pos)[0]
    segments=[struct.unpack_from("<5I",image,word(28)+i*32)
              for i in range(struct.unpack_from("<H",image,44)[0])]
    def offset(address):
        return next((o+address-a for kind,o,a,_,size in segments
                     if kind==1 and a<=address<a+size),None)
    factory={}
    for pos in range(offset(0x158000),offset(0x15f000),4):
        if word(pos)>>16!=0x24a5 or word(pos-4) not in calls:continue
        upper=next((word(j)&65535 for j in range(pos-4,pos-100,-4) if word(j)>>16==0x3c05),None)
        if upper is None:continue
        start=offset((upper<<16)+struct.unpack_from("<h",image,pos)[0])
        if start is None:continue
        raw=image[start:start+64].split(b"\0")[0]
        if raw.isalnum():factory[raw.decode().lower()]=calls.index(word(pos-4))
    disc=scene.assets.Disc(iso)
    try:
        authored=set()
        for archive,extent in disc.archives.items():
            if ".gob/" not in archive:continue
            for name,start,size in members(disc.file,*extent):
                if name=="objects.ob":
                    authored.update(k.lower() for k,_,_,_ in scene.objects(disc.read(start,size)))
        evidence={}
        for actor,family in entry.ACTORS.items():
            if actor=="cthulu":
                require({"cthulu.vif","cthulu.tex","spit.anm","death.anm"}<=disc.entries("bg/data/cthulu.lmp").keys(),
                        "Missing Cthulu resources")
                evidence[actor]="CON guest module"
            elif actor in authored:evidence[actor]="host placement"
            elif actor in factory:evidence[actor]="factory"
            elif factory.get(family)==0 and actor.startswith(family) and actor.encode()+b"\0" in image.lower():
                evidence[actor]="family and variant"
            else:raise ValueError("No host registration evidence for "+actor)
        for name,lump in {**entry.CONTAINERS,"bat":"bat",**{"fish"+str(i):"fish" for i in range(1,4)}}.items():
            files=disc.entries("bg/data/"+lump+".lmp")
            require(all(name+ext in files for ext in (".vif",".tex")),"Missing host resources "+name)
            if name.startswith("fish"):require({"swim1.anm","swim2.anm"}<=files.keys(),"Missing swim clips")
            evidence[name]="host resource"
        return game,evidence
    finally:disc.file.close()


def inspect(donor,hosts):
    counts=Counter()
    usage=defaultdict(Counter)
    unresolved=[]
    rng=random.Random(11)
    for world,variants in donor.index["worlds"].items():
        for archive,_,_ in variants:
            for kind,pos,angle,props in scene.objects(donor.read(*donor.entries(archive)["objects.ob"])):
                if kind not in entry.SPAWNERS:continue
                counts[kind]+=1
                if not props:
                    counts["empty_markers"]+=1
                    continue
                types,*_=entry.spawn_spec(props)
                missing=False
                for token in types:
                    if token=="npc":
                        unresolved.append(dict(archive=archive,position=pos,actor=token))
                        missing=True
                        continue
                    actor,fields=entry.actor_binding(token)
                    require(all(actor in values for values in hosts.values()),"Missing actor "+actor)
                    usage[actor][world]+=1
                if missing:continue
                generated=list(entry.generated_objects(props,pos,angle,rng))
                if generated:entry.encode_objects(generated)
                counts["resolved_groups"]+=1
    return dict(profile=donor.index["profile"],counts=counts,usage=usage,unresolved=unresolved)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts",nargs=2,type=Path,required=True)
    parser.add_argument("--donors",nargs=2,type=Path,required=True)
    parser.add_argument("--report",type=Path,required=True)
    args=parser.parse_args()
    hosts=dict(host_registry(iso) for iso in args.hosts)
    require(len(hosts)==2,"Supply both host regions")
    reports=[]
    for root in args.donors:
        with closing(scene.Donor(root)) as donor:
            report=inspect(donor,hosts)
        reports.append(report)
        print(report["profile"],report["counts"],len(report["usage"]),Counter(r["actor"] for r in report["unresolved"]))
    require(reports[0]["profile"]!=reports[1]["profile"] and reports[0]["usage"].keys()==reports[1]["usage"].keys(),
            "Expected matching actor sets for both donor regions")
    args.report.write_text(json.dumps(dict(hosts=hosts,donors=reports),indent=2)+"\n")
