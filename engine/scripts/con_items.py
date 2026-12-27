"""Local CON item catalogue and the exploration character's trading ledger."""
from collections import Counter
from dataclasses import dataclass
import hashlib
import math
import re
import struct

import rta_content as packs
from rta_campaigns import require

QUEST = "kitten raftpart trinketpart elfdraught mistruby bloodvine exchanger cellkey shell battleplans horn heart godpart godpart2".split()
TONIC = "con.leshealingpotion"
STOCK = (TONIC,"con.dagger","con.shorthammer","con.cloth1armor1","con.leatherboots1")
DROPS = ("con.shortmace","con.leatherarmor1")
REWARDS = {"guard":"conunique.acryliaring","soldier":"conunique.gatorsmashmaul"}
SLOTS = {0:"weapon",2:"weapon",259:"shield",260:"chest",265:"gloves",266:"boots",
         267:"helmet",268:"leggings",517:"ring",519:"neck",526:"earring"}


@dataclass(frozen=True)
class Item:
    uid: str
    title: str
    kind: str
    host: int | None
    level: int
    weight: float
    low: int
    high: int
    armor: int
    value: int
    slot: str
    effects: tuple

    def bonuses(self):
        # Preview damage augments the host's starting attack. Scale defense
        # to the small patrol's hits instead of nullifying them at level one.
        damage=min(18,(self.low+self.high)//2) if self.slot=="weapon" else 0
        armor=min(6,(self.armor+2)//4)
        mana=sum(int(e[9:]) for e in self.effects if re.fullmatch("manabonus[0-9]+",e))
        return damage,armor,min(30,mana)

    def price(self):
        if self.uid==TONIC:return max(1,self.value//16)
        damage,armor,mana=self.bonuses()
        return (2+damage*2+armor*5+mana+self.level)*(3 if self.kind=="unique" else 1)

    def description(self,tr=str):
        if self.uid==TONIC:return tr("Restores 45 health")
        damage,armor,mana=self.bonuses()
        return "  ".join(f"+{n} {tr(k)}" for n,k in zip((damage,armor,mana),("damage","Armor","mana")) if n)


def catalogue(donor,label):
    # Locate the table through an ELF load segment, not a regional file offset.
    exe="slus_205.65" if donor.index["profile"]=="con-us" else "sles_523.25"
    data=donor.read(*donor.files[exe])
    start,=struct.unpack_from("<I",data,28)
    stride,count=struct.unpack_from("<HH",data,42)
    require(data[:6]==b"\x7fELF\x01\x01" and stride==32 and count<=64,"Invalid CON executable")
    anchor=data.index(b"\0shortbow\0")+1
    for i in range(count):
        kind,offset,address,_,size=struct.unpack_from("<5I",data,start+i*stride)
        if kind==1 and offset<=anchor<offset+size<=len(data):
            delta=address-offset
            break
    else:
        raise ValueError("Missing CON item segment")
    base=data.index(struct.pack("<I",anchor+delta),offset,offset+size)
    require(offset<=base-733*64 and base+429*64<=offset+size,"Invalid CON item range")
    records={}
    for i in range(-733,428):
        if i==-1:continue  # null separator after the unique table
        p=base+i*64
        ref,level,weight,units,lo,hi,_,value,_,armor,_,slot=struct.unpack_from("<IIf9H",data,p)
        key=ref-delta
        require(offset<=key<offset+size and math.isfinite(weight) and weight>=0,"Invalid item record")
        raw=data[key:data.index(0,key,min(key+256,offset+size))].decode("ascii")
        name,*effects=raw.split("+")
        require(re.fullmatch("[a-z0-9_]+",name),"Invalid item key")
        if i>=0:
            require(name==(packs.BASES[i] if i<414 else QUEST[i-414]),"Unexpected base item "+name)
        records[i]=(name,raw,level,weight,lo,hi,armor,value,slot,tuple(effects))
    seen=Counter(v[0] for i,v in records.items() if i<0)
    result={}
    for i,(name,raw,level,weight,lo,hi,armor,value,slot,effects) in records.items():
        kind="unique" if i<0 else "quest" if i>=414 else "base"
        key=name
        if len(name)>24 or (i<0 and seen[name]>1):
            key=name[:13]+"_"+hashlib.sha256(raw.encode()).hexdigest()[:10]
        uid={"base":"con","unique":"conunique","quest":"conquest"}[kind]+"."+key
        require(uid not in result,"Ambiguous CON item "+uid)
        # Quest numbers overlap RTA throwing weapons. Never cast those IDs.
        host=i if kind=="base" else None
        result[uid]=Item(uid,label(name+"_name"),kind,host,level,weight,lo,hi,armor,value,
                         SLOTS.get(slot,""),effects)
    return result


def check_packs(blob):
    # Only stable IDs collide. A custom variant may share a native weapon base.
    for uid in re.findall(rb"(?:^|[|;~])(con(?:unique|quest)?\.[a-z0-9_]+)",blob):
        raise ValueError("Content pack uses a reserved campaign ID: "+uid.decode())


def installed(root,game):
    if packs.RELEASE_HASH is None:
        blob=packs.compile_packs(packs.inputs(root,game))
    else:
        with (root/"Reborn.pak").open("rb") as stream:
            blob=packs.decode_pack(stream.read(packs.PACK_LIMIT+1))
        require(packs.gameplay_hash(blob)==packs.RELEASE_HASH,"Invalid Reborn content pack")
    check_packs(blob)
    return packs.gameplay_hash(blob)


class Market:
    def __init__(self,state,catalog):
        self.state=state
        self.catalog=catalog
        self.level_bonus=0
        self.host_gear={}
        self.ui={}
        self.character=""
        self.page=""
        self.keys=[]
        if state.market is None:
            state.market=dict(version=1,bag={},gear={},claimed=[])
            if state.potions:state.market["bag"][TONIC]=state.potions
            state.potions=0
        m=state.market
        require(type(m)==dict and m.get("version")==1 and type(m.get("bag"))==dict and
                type(m.get("gear"))==dict and type(m.get("claimed"))==list,"Invalid item ledger")
        self.bag,self.gear,self.claimed=m["bag"],m["gear"],m["claimed"]
        for key,n in self.bag.items():
            require(key in catalog and key in STOCK+DROPS+tuple(REWARDS.values()) and type(n)==int and
                    1<=n<=(99 if key==TONIC else 1),"Missing or invalid inventory item "+key)
        for slot,key in self.gear.items():
            require(slot and isinstance(key,str) and key in self.bag and catalog[key].slot==slot,"Invalid equipped item")
        require(all(event in ("guard","recruit","soldier") for event in self.claimed) and
                len(set(self.claimed))==len(self.claimed),"Invalid reward history")

    def bonuses(self):
        stats=[self.catalog[key].bonuses() for key in (self.host_gear|self.gear).values()]
        return tuple(sum(row[i] for row in stats) for i in range(3))

    def tr(self,label):
        return self.ui.get(label,label)

    def grant(self,event):
        if event in self.claimed:return []
        keys={"guard":[REWARDS["guard"]],"recruit":[DROPS[0]],
              "soldier":[DROPS[1],REWARDS["soldier"]]}[event]
        for key in keys:
            self.bag[key]=1
            slot=self.catalog[key].slot
            if slot not in self.host_gear:self.gear.setdefault(slot,key)
        self.claimed.append(event)
        return [self.catalog[k].title+(" ("+self.tr("Unique")+")" if self.catalog[k].kind=="unique" else "")
                for k in keys]

    def drink(self):
        if not self.bag.get(TONIC):return False
        self.remove(TONIC)
        return True

    def remove(self,key):
        self.bag[key]-=1
        if not self.bag[key]:del self.bag[key]

    def buy(self,key):
        require(key in STOCK,"Unavailable merchant item")
        item=self.catalog[key]
        if self.bag.get(key,0)>=(99 if key==TONIC else 1):return self.tr("Already carrying the maximum.")
        if item.price()>self.state.gold:return self.tr("Not enough gold.")
        self.state.gold-=item.price()
        self.bag[key]=self.bag.get(key,0)+1
        return self.tr("Purchased {}").format(item.title)

    def sell(self,key):
        require(key in self.bag,"Item is not owned")
        if key in self.gear.values():return self.tr("Unequip this item first.")
        price=self.catalog[key].price()//2
        if self.state.gold+price>2**31:return self.tr("Gold limit reached.")
        self.remove(key)
        self.state.gold+=price
        return self.tr("Sold {} for {} gold").format(self.catalog[key].title,price)

    def equip(self,key):
        require(key in self.bag,"Item is not owned")
        item=self.catalog[key]
        if not item.slot:return self.tr("Press H to drink when injured.")
        if self.gear.get(item.slot)==key:
            del self.gear[item.slot]
            return self.tr("Unequipped")+" "+item.title
        self.gear[item.slot]=key
        return self.tr("Equipped")+" "+item.title

    def menu(self,page,notice=""):
        self.page=page
        self.keys=[]
        choices=[]
        def add(key,label):
            self.keys.append(key)
            choices.append(label)
        if page=="shop":
            add("buy","Buy")
            add("sell","Sell")
            add("gear","Equipment")
        else:
            for key in (STOCK if page=="buy" else sorted(self.bag)):
                item=self.catalog[key]
                owned=self.bag.get(key,0)
                name=("* " if key in self.gear.values() else "")+item.title
                if owned>1:name+=f" x{owned}"
                if item.kind=="unique":name+=" ("+self.tr("Unique")+")"
                if page=="buy":name+=f"   {item.price()} {self.tr('gold')}"
                if page=="sell":name+=f"   {item.price()//2} {self.tr('gold')}"
                if page!="sell":name+="   "+item.description(self.tr)
                add(key,name)
        add("close","Back" if page in ("buy","sell","gear") else "Leave" if page=="shop" else "Close")
        damage,armor,mana=self.bonuses()
        title={"shop":"Nenmar","buy":"Buy","sell":"Sell","gear":"Equipment","inventory":"Inventory"}[page]
        title=self.tr(title)
        summary=(f"{self.state.gold} {self.tr('gold')}   |   {self.tr('Attack')} {12+self.level_bonus+damage}"
                 f"   {self.tr('Armor')} {3+armor}   Mana {60+mana}")
        if self.character and page in ("inventory","gear"):
            title+="  |  "+self.character
            active=[self.catalog[k].title for slot,k in self.host_gear.items() if slot not in self.gear]
            if active:summary+="   |   RTA: "+", ".join(active)
        return title,summary+"   "+(notice or ("* "+self.tr("Equipped") if self.gear else "")),"",choices

    def choose(self,index):
        key=self.keys[index]
        if key=="close":
            if self.page not in ("shop","inventory"):return self.menu("shop")
            self.page=""
            return "","","",[]
        if self.page=="shop":return self.menu(key)
        action={"buy":self.buy,"sell":self.sell,"gear":self.equip,"inventory":self.equip}[self.page]
        return self.menu(self.page,action(key))
