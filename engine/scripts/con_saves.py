"""Opt-in single-character CON runs in the atomic Reborn library."""
import json
import math
import os
import re
import secrets
import struct

import con_story
import rta_library as lib
from rta_library import require

AREAS=("kelethin","faydark1","faydark2")
LOCATIONS=("Kelethin","Lesser Faydark","Greater Faydark")
DIFFICULTIES=("Adventurous","Courageous","Champion")
REGIONS=("con-us","con-eu")


def choices(book):
    # Never unlock a harder tier by importing a high-level character alone.
    tiers={hero:1 for hero in book["heroes"]}
    for run in book["runs"].values():
        if (run["campaign"],run["layout"])!=("rta",lib.LAYOUT):continue
        tier=struct.unpack_from("<H",lib.decode(run["world"],lib.SIZE),0x6c)[0]
        for hero in filter(None,run["party"]):
            tiers[hero]=max(tiers[hero],tier)
    for hero,entry in book["heroes"].items():
        h=lib.tagged(entry)
        name=h[:32].partition(b"\0")[0].decode("cp1252","replace")
        for tier in range(1,4):
            key=hero+"-"+str(tier)
            run=book.get("con_runs",{}).get(key)
            if not run and tier>tiers[hero]:continue
            action="Continue "+LOCATIONS[AREAS.index(run["checkpoint"])] if run else "Start in Kelethin"
            yield dict(id=key,label=f"{name} L{h[88]} [{hero[:6]}]   |   {DIFFICULTIES[tier-1]}   |   {action}")


def check_walk(lines,seed):
    require(len(lines)==3)
    for i,line in enumerate(lines):
        row=line.split()
        require(len(row)==10 and list(map(int,row[:2]))==[i,seed] and
                int(row[2])==len(row[9]) and re.fullmatch("[01]{1,65536}",row[9]) and
                all(math.isfinite(float(n)) and abs(float(n))<1e7 for n in row[3:9]),
                "Invalid CON checkpoint")


def check_patrol(line):
    p=line.split()
    require(len(p) in (6,9) and p[0]=="patrol1" and p[1] in ("0","1","2") and
            p[2]==("1" if len(p)==9 else "0") and not (p[1]=="2" and p[2]=="1") and
            0<int(p[3])<=100 and 0<=int(p[4])<=90 and 0<=int(p[5])<=3600 and
            all(math.isfinite(float(x)) for x in p[6:]),"Invalid CON encounter")


def validate(book):
    runs=book.get("con_runs",{})
    require(isinstance(runs,dict))
    for key,r in runs.items():
        require(re.fullmatch("[0-9a-f]{32}-[123]",key) and r["layout"]=="con-1" and
                r["hero"] in book["heroes"] and key==r["hero"]+"-"+str(r["difficulty"]) and
                r["checkpoint"] in AREAS and r["region"] in REGIONS and
                type(r["seed"])==int and 0<=r["seed"]<2**32 and
                r["region"] in r["walks"] and set(r["walks"])<=set(REGIONS),
                "Unsupported CON campaign record")
        companions=r.get("companions",[])
        require(isinstance(companions,list) and len(companions)<=3 and
                all(isinstance(k,str) and re.fullmatch("[0-9a-f]{32}",k) for k in companions) and
                len(set(companions))==len(companions) and r["hero"] not in companions,
                "Invalid campaign companions")
        for walk in r["walks"].values():check_walk(walk,r["seed"])
        check_patrol(r["patrol"])
        require(set(r["story"])=={"flags","quests","items","rng"})
        con_story.Progress.read(json.dumps(r["story"]))
        require(set(r["claimed"])<={"guard","recruit","soldier"} and
                len(set(r["claimed"]))==len(r["claimed"]))


class Session:
    def __init__(self,root,version,key,region):
        self.root,self.version,self.key,self.region=root,version,key,region
        require(region in REGIONS and os.environ.get("RTA_READONLY")!="1","Use the primary launcher")
        with lib.locked(root):
            require(version and version==lib.pointer(root),"Library changed. Choose the character again.")
            self.book=book=lib.read(root,version)
        require(book["gameplay"]==os.environ["RTA_CONTENT_HASH"] and
                key in {c["id"] for c in choices(book)},"Choose a compatible character and difficulty.")
        self.hero,tier=key.split("-")
        self.difficulty=int(tier)
        self.entry=entry=book["heroes"][self.hero]
        h=lib.decode(entry["record"],lib.HERO)
        self.model=struct.unpack_from("<I",h,0x54)[0]
        self.level=h[88]
        run=book.setdefault("con_runs",{}).get(key)
        self.seed=run["seed"] if run else secrets.randbits(32)
        self.walks=run["walks"] if run else {}
        self.progress=s=con_story.Progress(**run["story"]) if run else con_story.Progress(rng=self.seed)
        s.gold=struct.unpack_from("<I",h,228)[0]
        require(s.gold<=0x7fffffff,"Unsupported character gold balance")
        bag=entry.get("con_inventory",dict(bag={},gear={}))
        require(set(bag)=={"bag","gear"})
        s.market=dict(version=1,claimed=run["claimed"] if run else [],**bag)
        self.resume=None
        if run:
            index=AREAS.index(run["checkpoint"])
            patrol=run["patrol"]
            # A pending pickup on another map must use a reachable local anchor.
            if region!=run["region"] and patrol.split()[2]=="1":
                patrol=" ".join(patrol.split()[:6])+" local"
            self.resume="\n".join([str(index),*self.walks.get(region,["arrival"]),patrol,""])

    def bind(self,market):
        # Native equipment references address the shared bags after removal of
        # quest rows. Do not recreate enchanted rows from their base IDs.
        h=lib.decode(self.entry["record"],lib.HERO)
        market.level_bonus=min(12,(self.level-1)//3)
        name=h[:32].partition(b"\0")[0].decode("cp1252","replace")
        market.character=f"{name} L{self.level}  |  {DIFFICULTIES[self.difficulty-1]}"
        bases={item.host:item for item in market.catalog.values() if item.host is not None}
        for slot,index in (("weapon",2),("weapon",0),("chest",4),("boots",10)):
            ref=struct.unpack_from("<I",h,0x43f0+4*index)[0]
            if ref==0xffffffff:continue
            group,row=divmod(ref,1000)
            start=0x130+group*0x1208
            require(group<3 and row<struct.unpack_from("<I",h,start+0x1200)[0],
                    "Invalid equipped item in shared inventory")
            base=struct.unpack_from("<i",h,start+72*row)[0]
            item=bases.get(base)
            if item and item.slot==slot:market.host_gear.setdefault(slot,item.uid)

    def finish(self,result):
        lines=result.decode("ascii").splitlines()
        require(len(lines)==5 and lines[0] in ("0","1","2"),"Incomplete CON session")
        check_walk(lines[1:4],self.seed)
        check_patrol(lines[4])
        self.walks[self.region]=lines[1:4]
        s=self.progress
        require(0<=s.gold<=0x7fffffff,"Gold exceeds character capacity")
        self.book["con_runs"][self.key]=dict(layout="con-1",region=self.region,
            hero=self.hero,difficulty=self.difficulty,checkpoint=AREAS[int(lines[0])],
            seed=self.seed,walks=self.walks,patrol=lines[4],claimed=s.market["claimed"],
            story=dict(flags=s.flags,quests=s.quests,items=s.items,rng=s.rng))
        h=self.party.save() if hasattr(self,'party') else bytearray(lib.decode(self.entry["record"],lib.HERO))
        struct.pack_into("<I",h,228,s.gold)
        self.entry.update(con_inventory=dict(bag=s.market["bag"],gear=s.market["gear"]),
                          record=lib.encode(h),revision=self.entry["revision"]+1)
        validate(self.book)
        with lib.locked(self.root):
            require(os.environ.get("RTA_READONLY")!="1","Temporary instance")
            return lib.commit(self.root,self.book,self.version)
