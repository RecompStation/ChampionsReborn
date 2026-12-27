"""Relocate the verified Khathuun Cthulu methods from the player's disc."""
import hashlib
import struct

import con_superorc as orc
from rta_campaigns import require

BASE=0xe4000
CODE=BASE+0x800
MAP=BASE+0x3000
TABLE=BASE+0x3400

# First occurrence order in the verified constructor, tick, state, draw and
# collision methods. Reuse the existing Creature mappings where possible.
IMPORTS=[
    (0x109d68,0x109d90),orc.CALLS[8],
    (0x3aef58,0x3b0858),(0x3af410,0x3b0d10),(0x3afb90,0x3b1490),
    (0x10a620,0x10a648),(0x1707b0,0x170898),(0x170838,0x170920),
    (0x14f2b8,0x14f2a8),(0x118378,0x118388),(0x10a230,0x10a258),
    *(orc.CALLS[i] for i in (0,1,2,3,4,6,7,12,9,10,5,11,14,15)),
    (0x11aaf8,0x11ab08), # findEnemyLeadPosition
    (0x166798,0x166788), # iatan2
    (0x14fdb8,0x14fda8), # blockAlloc
    (0x2b153c,0x2b2684), # PoisonProjectile
    orc.CALLS[17],(0x19f110,0x19fa70), # floorAdd
    *(orc.CALLS[i] for i in (18,19,20,21,23,22,24)),
    (0x10b048,0x10b068),(0x1e8230,0x1e8fc8),(0x11a448,0x11a458)
]
# Creature's 64-bit flags move from +160 to +168 in both host builds.
FIELDS={**orc.FIELDS,160:168,168:176,176:184,192:200,228:224,236:232,248:236,
        256:1000,972:996}


def stage(host,source,folder,actors):
    path=folder/"cthulu.bin"
    if not path.exists() and any(k=="cthulu" for k,*_ in actors):
        path.write_bytes(generate(source,host))


def generate(source,host):
    pal,exe=orc.host_image(host)
    eu="sles_523.25" in source.files
    elf=source.read(*source.files["sles_523.25" if eu else "slus_205.65"])
    if eu:
        start,run,state,draw,collision,end=0x28eb80,0x28eed8,0x28fc58,0x2901f0,0x290218,0x290304
        jumps,resources=0x48ee70,0x44ca90
        digest="842185eb52011fba8ae8290da1ae8a287e8bd08d5a3efb62a0c58cfab46202c9"
    else:
        start,run,state,draw,collision,end=0x280a88,0x280da8,0x281b20,0x282010,0x282038,0x282124
        jumps,resources=0x476ad0,0x438a38
        digest="b84d27aadcbb9bdf5ac52c3d84bfcf22389a7dce53c7a3c2c56a09878c8a83be"
    code=elf[start-0xff000:end-0xff000]
    require(hashlib.sha256(code).hexdigest()==digest,"Unsupported Cthulu methods")
    image=bytearray(0x4000)
    def copy(at,data):
        image[at-BASE:at-BASE+len(data)]=data
    def put(at,*words):
        copy(at,struct.pack("<%dI"%len(words),*words))
    def upper(reg,x):
        return 0x3c000000 | reg<<16 | ((x+32768)>>16)
    def jump(pc):
        return 0x08000000 | pc>>2
    def read(at):
        return struct.unpack_from("<I",elf,at-0xff000)[0]

    names=host.entries("bg/data/cthulu.lmp")
    cursor=MAP+0x100
    for i in range(26):
        index=read(resources+i*8)-0xff000-(0xf00 if eu else 0)
        name=elf[index:elf.index(b"\0",index,index+64)]
        require(name==b"cthulu.lmp" if not i else name.decode() in names,"Unbound Cthulu asset")
        put(MAP+i*8,cursor)
        copy(cursor,name+b"\0")
        cursor+=(len(name)+4)&~3
    require(cursor<TABLE,"Resource overflow")
    vt=0x50ee98 if pal else 0x50cc58
    copy(TABLE,exe[vt-0xff000:vt-0xff000+320])
    for slot,method in ((4,run),(5,draw),(11,collision),(27,state)):
        wrapper=BASE+slot*16
        put(TABLE+slot*8+4,wrapper)
        put(wrapper,upper(26,BASE),jump(CODE+method-start),upper(27,0x4f8a4c if pal else 0x4f714c))
    put(TABLE+28*8+4,BASE+0x200)
    put(BASE+0x200,jump(0x10bed8 if pal else 0x10beb8),0x282d)
    put(BASE,upper(26,BASE),jump(CODE),upper(27,0x4516cc if pal else 0x44fdcc))
    # Reuse the short guest overload supplied by the host.
    enemy=0x118cc0 if pal else 0x118cb0
    copy(BASE+0x300,exe[enemy-0xff000:enemy-0xff000+64])
    for i in range(2):
        targets=[read(jumps+i*80+j*4)-(0xf00 if eu else 0) for j in range(17)]
        require(all(run<=x<draw and x%4==0 for x in targets),"Invalid Cthulu state")
        targets.extend([targets[2],*targets[8:11]])
        put(BASE+0x3600+i*128,*(CODE+v-start for v in targets))
    copy(BASE+0x3800,elf[0x482328-0xff000:0x48239c-0xff000] if not eu else b"")
    # The PAL linker leaves 16 extra bytes between the collision-radius
    # constant and the switch table. Reading padding gives a negative radius.
    radius=(0x48fd58-0xf00 if eu else 0x476ac8)-0xff000
    constant=elf[radius:radius+8]
    require(constant==struct.pack("<d",0.3),"Unsupported Cthulu radius")
    copy(BASE+0x3900,constant)
    frame=0x4516cc if pal else 0x44fdcc
    difficulty=0x4f8a4c if pal else 0x4f714c
    poison=0x41cad8 if pal else 0x41b1d8
    imports={}
    for i,(v,) in enumerate(struct.iter_unpack("<I",code)):
        pc=start+4*i
        op,r,imm=v>>26,v>>21&31,v&65535
        if i<27:
            # Host adds a type-name argument before the position.
            v={1:0x00e0482d,5:0x26110114,7:0x00c0382d,9:0x00a0302d,
               11:0x0100282d,13:upper(8,MAP),17:0x25087000,18:0,19:0,20:0,21:0,24:0,26:0}.get(i,v)
        if op==3:
            idx=imports.setdefault(v,len(imports))
            target=IMPORTS[idx][pal]
            if target==orc.BASE+0x900:target=BASE+0x300
            v=0x0c000000|(target>>2)
        elif i<27:pass
        elif v==0x2c620011:v+=4
        elif r==(16 if pc<run else 17) and (op==9 or op>=32) and imm in FIELDS:
            v=v&~65535|FIELDS[imm]
        elif v in (0x244200a8,0x244200b8,0x244200c0):v+=16 if imm==168 else 32
        elif pc<run and v in (0x3c030045,0x3c030046):v=upper(3,TABLE)
        elif pc<run and v in (0x24630160,0x246357e0):v=0x24637400
        elif v==0x3c050039:v=upper(5,frame)
        elif v in (0x8ca22f48,0x8f82cab4):v=0x8f620000|(frame&65535)
        elif v in (0x3c010049,0x3c010047):v=upper(1,BASE)
        elif v in (0xdc256ac8,0xdc25fd58):v=0xdc257900
        elif v in (0x3c030047,0x3c030049):v=upper(3,BASE)
        elif v in (0x8c636ad0,0x8c636b20,0x8c63fd70,0x8c63fdc0):
            v=0x8c637600+(128 if imm in (0x6b20,0xfdc0) else 0)
        elif v in (0x3c020035,0x3c020036):v=upper(2,poison)
        elif v in (0x8c47b4a8,0x8c47e788):v=0x8c470000|(poison&65535)
        elif v==0x24630060:v-=8
        elif v==0x3c040044:v=upper(4,difficulty)
        elif v in (0xc780d2bc,0xc480e064):v=0xc7600000|(difficulty&65535)
        elif r==28 and op>=32:
            require(op==49 and 0xa938<=imm<=0xa9a8,"Unknown Cthulu global")
            v=(v&0xfc1f0000)|(26<<21)|(0x7800+imm-0xa938)
        put(CODE+i*4,v)
    require(len(imports)==len(IMPORTS),"Missing Cthulu imports")
    return image
