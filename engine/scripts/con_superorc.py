"""Bind the two CON Orc Leader state machines to Reborn's Creature ABI.

Only the player's verified disc supplies guest instructions. Positions below
are offsets in the two supported executables, never native code addresses.
"""
import hashlib
import struct
from rta_campaigns import require

BASE=0xe0000
RUN=BASE+0x1000
MAP=BASE+0x3000
TABLE=BASE+0x3400

# From the original class's constructor, in resource index order.
ASSETS=("superorc.lmp superorc.vif superorc.tex atak1.anm atak2.anm atakrush.anm "
        "atakwlk.anm idle1.anm idle2.anm talk.anm taunt.anm walk.anm playdead.anm "
        "wakeup.anm dead.anm cleever.vif cleever.tex").split()

# Calls in first-use order in both validated msg_run/setState implementations.
# US and EU addresses refer to the host, independent of the source disc.
CALLS=[
 (0x110d30,0x110d48), # newDamageHandler
 (0x112948,0x112960), # everyFrame
 (0x10c0f0,0x10c110), # objectActivationCheck
 (0x1162b0,0x1162c0), # creatureAdvanceAnimation
 (0x115eb8,0x115ec8), # slideBack
 (0x113c48,0x113c60), # move2
 (BASE+0x900,)*2,     # enemyInZone, single-angle overload
 (0x119f38,0x119f48), # smartWander
 (0x1509d0,0x1509c0), # eRand
 (0x1143e8,0x114400), # steerAndRouteToEnemy
 (0x1195e0,0x1195f0), # bExitStatePersueIdle
 (0x1196e8,0x1196f8), # produceMeleeDamage
 (0x1187e0,0x1187f0), # turnToFaceEnemy
 (0x16d748,0x16d830), # animAdvanceAnimationTime
 (0x166630,0x166620), (0x1666e0,0x1666d0), # icos, isin
 (0x117230,0x117240), # shared slam effect
 (0x14f290,0x14f280), # objectRemoveFromRunList
 (0x10a9c0,0x10a9e0), # setStateProcessing
 (0x11a1e0,0x11a1f0), # resetRouting
 (0x110b58,0x110b70), # getSmartRandomDestination
 (0x16cfe0,0x16d0c8), # animAddTransitionTo
 (0x1709f8,0x170ae0), # animGlobalSync
 (0x16ceb0,0x16cf98), # animAddOneShot
 (0x10f2c8,0x10f2e0), # dropTreasure
 (0x211338,0x211f80), # soundFadeStream
]

# Only accesses through the preserved self register ($s2) are rebased.
FIELDS={180:188,184:192,188:196,200:208,202:210,204:212,224:220,
        272:260,279:267,280:268,288:276,294:282,572:562,576:564,
        800:764,804:244,808:768,960:984,964:988,968:992,
        **{i:i+24 for i in range(1056,1072,2)}}


def host_image(host):
    import disc
    from pathlib import Path
    image=disc.Image(Path(host.file.name))
    try:
        name,pos,size=next((k.lower(),p*2048,n) for k,_,p,n in image.files()
                           if k.lower() in ("sles_530.39","slus_209.73"))
    finally:
        image.file.close()
    return name=="sles_530.39",host.read(pos,size)


def generate(source,host):
    pal,exe=host_image(host)
    european="sles_523.25" in source.files
    elf=source.read(*source.files["sles_523.25" if european else "slus_205.65"])
    if european:
        start,state,end,table=0x233cd8,0x234968,0x234d80,0x4896e0
        digest="0f0aca6507deff37901b48540fab36e94733c6065f04d0bc1705d9a057d4b7dc"
    else:
        start,state,end,table=0x22a0a8,0x22ad00,0x22b0c8,0x471b90
        digest="248aab623fc121552822328dbab040f4d3b2a5721133fc8dc755703262df5286"
    code=elf[start-0xff000:end-0xff000]
    require(hashlib.sha256(code).hexdigest()==digest,"Unsupported SuperOrc methods")
    out=bytearray(0x4000)
    def put(at,*values):
        struct.pack_into("<%dI"%len(values),out,at-BASE,*values)
    def host_bytes(at,n):
        return exe[at-0xff000:at-0xff000+n]
    def copy(at,data):
        out[at-BASE:at-BASE+len(data)]=data
    def jal(target):
        return 0x0c000000 | (target>>2)
    def upper(r,n):
        return 0x3c000000 | r<<16 | ((n+32768)>>16)
    frame=0x4516cc if pal else 0x44fdcc
    if not european:
        copy(BASE+0x3800,elf[0x481850-0xff000:0x48188c-0xff000])
    for i in range(2):
        entries=struct.unpack_from("<17I",elf,table-0xff000+i*(128 if european else 112))
        require(all(start<=v-(0xf00 if european else 0)<end and v%4==0 for v in entries),
                "Invalid SuperOrc state table")
        # RTA sends hit, stun and death as 18, 19 and 20, where CON used
        # 8, 9 and 10. Leave the host IDs visible to its damage handler.
        entries+= (entries[2],*entries[8:11])
        put(BASE+0x3600+i*128,*(RUN+v-start-(0xf00 if european else 0) for v in entries))
    targets={}
    for off,(v,) in enumerate(struct.iter_unpack("<I",code)):
        op,r,imm=v>>26,v>>21&31,v&65535
        if op==3:
            idx=targets.setdefault(v,len(targets))
            v=jal(CALLS[idx][pal])
        elif v==0x2c620011: # sltiu v0,v1,number of states
            v+=4
        elif r==18 and (op==9 or op>=32) and imm in FIELDS:
            v=v&~65535|FIELDS[imm]
        elif v in (0x244200a8,0x244200b8,0x244200c0):
            # updateEnemy, setState, death gained slots in RTA.
            v+=16 if imm==168 else 32
        elif op==15 and v>>16==0x3c03 and imm in (71,73):
            v=upper(3,BASE)
        elif v>>16==0x8c63 and imm in (7056,7168,0xa5e0,0xa660):
            v=0x8c633600+(128 if imm in (7168,0xa660) else 0)
        elif op==49 and r==28:
            # $k0 addresses the disc's float pool, independent of host gp.
            v=(v&0xfc1f0000)|(26<<21)|(0x3800+imm-40544)
        elif op==35 and r==28:
            require(imm==51892,"Unexpected SuperOrc global")
            v=(v&0xfc1f0000)|(27<<21)|(frame&65535)
        elif european and op==15 and imm==0x39:
            v=upper(v>>16&31,frame)
        elif european and op==35 and imm==0x2f48:
            v=v&~65535|(frame&65535)
        put(RUN+off*4,v)
    require(len(targets)==len(CALLS),"Missing SuperOrc imports")
    # The one-angle overload has no direct callsites in RTA. Preserve its
    # short wrapper and the native range check it calls.
    copy(BASE+0x900,host_bytes(0x118cc0 if pal else 0x118cb0,64))
    vt=0x50ee98 if pal else 0x50cc58
    copy(TABLE,host_bytes(vt,40*8))
    for slot,offset in ((4,0x800),(5,0x500),(27,0x820)):
        put(TABLE+slot*8+4,BASE+offset)
    # CON death() has no second argument. RTA death(bool) suppresses
    # authored dropitem when true. Always request the normal death path.
    put(TABLE+28*8+4,BASE+0x840)
    put(BASE+0x840,0x08000000|((0x10bed8 if pal else 0x10beb8)>>2),0x0000282d)
    for offset,target in ((0x800,RUN),(0x820,RUN+state-start)):
        put(BASE+offset,upper(26,BASE),0x08000000|target>>2,upper(27,frame))
    cursor=MAP+0x100
    for i,name in enumerate(ASSETS):
        put(MAP+i*8,cursor)
        copy(cursor,name.encode()+bytes(1))
        cursor+=(len(name)+4)&~3

    # Small guest ABI shims. Keep the normal Creature constructor, combat
    # stats, event registration, renderer, and death/inventory callbacks.
    pc=BASE
    def emit(*ops):
        nonlocal pc
        put(pc,*ops)
        pc+=len(ops)*4
    def invoke(us,eu):
        emit(jal(eu if pal else us),0)
    def imm(reg,value):
        emit(0x24000000|reg<<16|value&65535)
    def fp(reg,value):
        bits=struct.unpack("<I",struct.pack("<f",value))[0]
        emit(0x3c010000|bits>>16,0x34210000|bits&65535,0x44810000|reg<<11)
    def self_arg():
        emit(0x0200202d)
    def enter():
        emit(0x27bdffc0,0xffbf0038,0xffb00030,0x0080802d)
    def leave():
        emit(0xdfb00030,0xdfbf0038,0x03e00008,0x27bd0040)
    enter()
    # Incoming a0=this, a1=pos, a2=heading, a3=props, t0=type.
    emit(0x00e0482d,0x00c0382d,0x00a0302d,0x0100282d,upper(8,MAP),0x25083000)
    fp(12,10)
    invoke(0x109d68,0x109d90)
    emit(upper(2,TABLE),0x24423400,0xae020048)
    imm(2,80)
    emit(0xa2020028,0xa6000232,0xae0000e8,0xae0003d8,0xae0003dc,0xae0003e0)
    emit(upper(2,frame),0x8c420000|(frame&65535),0xae0200ec)
    for offset,val in ((28,20),(176,1.2),(184,40),(220,1.3)):
        fp(0,val)
        emit(0xe6000000|offset)
    self_arg()
    imm(5,1)
    for i,val in enumerate((48,1.4,1.95,4.2,10.5)):
        fp(12+i,val)
    invoke(0x10a620,0x10a648)
    emit(0x8e020024,0x8c44000c)
    imm(5,0)
    invoke(0x179550,0x179890)
    emit(0xfe020220,0x26040114)
    invoke(0x1707b0,0x170898)
    emit(0x26040114,0x8e020024,0x8c450044)
    imm(6,1)
    invoke(0x170838,0x170920)
    self_arg()
    invoke(0x14f2b8,0x14f2a8)
    for idx,times in enumerate(((0.1,),(0.3,0.8,1.3),(1.05,),(0.3,0.7)),3):
        self_arg()
        imm(5,idx)
        for j in range(4):
            fp(12+j,times[j] if j<len(times) else 0)
            imm(6+j,1<<j if j<len(times) else 0)
        invoke(0x118378,0x118388)
    self_arg()
    invoke(0x10a230,0x10a258)
    emit(0x0200102d)
    leave()
    require(pc<BASE+0x500,"Constructor overflow")
    pc=BASE+0x500
    enter()
    emit(0x8e020024,0x8c45000c,0x8c460014,0x0000382d)
    invoke(0x10b048,0x10b068)
    emit(0x0040402d,0x8e020024,0x8c44007c,0x8c450084,0x0000302d,0x8c47000c)
    imm(9,-1)
    imm(10,-1)
    imm(11,0)
    invoke(0x178c28,0x178f68)
    leave()
    require(len(out)==0x4000,"Module overflow")
    return out
