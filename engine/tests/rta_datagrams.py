"""Local, disc-derived gameplay datagram experiment. Run from the repo root.

Install unicorn==2.1.4 for the test interpreter. Build Rooms and RoomTests
(Release) first. Only synthetic records enter the loopback room. There is no
path from the wire to the interpreter without complete local byte equality.
"""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

import unicorn as u
from unicorn.mips_const import UC_MIPS_REG_0, UC_MIPS_REG_PC, UC_CPU_MIPS64_MIPS64R2_GENERIC


def check(ok, message):
    if not ok:
        raise ValueError(message)


class Machine:
    def __init__(self, elf, pal, local):
        self.m = m = u.Uc(u.UC_ARCH_MIPS, u.UC_MODE_MIPS64 | u.UC_MODE_LITTLE_ENDIAN)
        m.ctl_set_cpu_model(UC_CPU_MIPS64_MIPS64R2_GENERIC)
        m.mem_map(0x100000, 0x1f00000)
        for i in range(elf[44]):
            off = struct.unpack_from("<I", elf, 28)[0] + 32*i
            kind, start, address, _, n = struct.unpack_from("<5I", elf, off)
            if kind == 1:
                m.mem_write(address, elf[start:start+n])
        self.delta = 16 if pal else 0
        self.base = 0x5c2238 if pal else 0x5bf838
        self.table = 0x5d3e98 if pal else 0x5d1498
        self.handler = 0x1d99b0 if pal else 0x1d8ca0
        self.record = 0x4da3f0 if pal else 0x4d8af0
        self.producer = 0x1dee14 if pal else 0x1de06c
        self.send = 0x367130 if pal else 0x365830
        self.receive = 0x366f70 if pal else 0x365670
        self.inbox = []
        self.zero = 0x3b79c0 if pal else 0x3b60c0
        m.hook_add(u.UC_HOOK_CODE, self.instruction)
        m.mem_write(self.base, bytes(4*0x44e0))
        self.put(0x86d640 if pal else 0x86ac40, 3)
        # Synthetic centered predictors, not the original connection handshake.
        for j in range(2):
            for k in range(4):
                self.m.mem_write(self.base+0x10+0x44e0*j+k*16,struct.pack('<IIff',0,128,128.,0.))
        self.put(self.table+12, self.handler)
        config = 0x404330 if pal else 0x402a30
        m.mem_write(config+7,bytes([2,0,local]))
        for i in range(2):
            m.mem_write(config+0x10b+4*i,bytes([0,0,0,i+1]))
            self.put(config+0x12c+4*i,0x100+i)
        self.set(3,0x400000)
        self.run(0x1375e0+self.delta,0x13767c+self.delta)
        check(self.get(self.base+local*0x44e0+0x44d4)==1, "roster")
        m.mem_write(0x404091 if pal else 0x402791,b'\x01')
        self.put(0x4040ac if pal else 0x4027ac,0)
        self.put(0x4040cc if pal else 0x4027cc,0)

    def put(self, a, x):
        self.m.mem_write(a,struct.pack('<I',x))

    def get(self, a):
        return int.from_bytes(self.m.mem_read(a,4),'little')

    def reg(self, i):
        return self.m.reg_read(UC_MIPS_REG_0+i)

    def set(self, i, x):
        self.m.reg_write(UC_MIPS_REG_0+i,x & ((1<<64)-1))

    def instruction(self, m, a, size, data):
        self.last = a
        # Replace only the receive shim. Supply one locally verified datagram
        # and the original "no more packets" result on the next poll.
        if a==self.receive:
            check(self.reg(8)==1984 and self.reg(9)==self.table-4, "receive ABI")
            if self.inbox:
                packet=self.inbox.pop()
                check(len(packet)<=self.reg(8),"receive capacity")
                m.mem_write(self.reg(7),packet)
                self.set(2,len(packet))
            else:
                self.set(2,-500)
            m.reg_write(UC_MIPS_REG_PC,self.reg(31))
            return
        # No network libraries or PS2 OS. Intercept the endpoint clear.
        check(0x130000 <= a < 0x140000 or 0x1d8000 <= a < 0x1e0000 or a==self.zero,
              f"unexpected branch {a:x}")
        if a==self.zero:
            check(self.reg(6)==16 and self.reg(5)==0, "unexpected memset")
            m.mem_write(self.reg(4),bytes(16))
            self.set(2,self.reg(4))
            m.reg_write(UC_MIPS_REG_PC,self.reg(31))
            return
        # EE MULT writes a third register, unlike standard MIPS64. These
        # routines use the low result and do not consume HI/LO for this form.
        x=self.get(a)
        rd=(x>>11)&31
        if (x & 0xfc00003e)==0x18 and rd:
            v=self.reg((x>>21)&31)*self.reg((x>>16)&31)&0xffffffff
            self.set(rd,v if v<2**31 else v-2**32)
            m.reg_write(UC_MIPS_REG_PC,a+4)

    def run(self, start, end, *args):
        self.set(29,0x1ff0000)
        self.set(31,end)
        for i,arg in enumerate(args):
            self.set(4+i,arg)
        self.m.emu_start(start,end,count=50000)
        check(self.m.reg_read(UC_MIPS_REG_PC)==end or (end==0x13767c+self.delta and self.last==end-4),
              f"halted at {self.last:x} before {end:x}")

    def build(self, seat, count):
        row=self.base+seat*0x44e0
        for _ in range(count):
            self.run(self.producer,0x100000,seat,0,2)
        check(self.get(row+0x44ac)==count*6,"writer")
        frame=row+0xac+24
        self.put(frame+20,count*6)
        axes = [128]*4 if count==1 else [0,80,180,255]
        self.m.mem_write(frame+4,bytes([17,4,*axes,0,0]))
        # Tick one, no preceding history or periodic checksum.
        self.run(0x137d60+self.delta,self.send,1-seat,1,1,0xbd3f,seat,row+16,0)
        check(self.reg(8)==30+6*count,"length")
        packet=bytes(self.m.mem_read(self.reg(7),self.reg(8)))
        check(packet[8]==0x30+seat and packet[30:]==bytes([3,4,0,seat,0,2])*count,"payload")
        return packet

    def consume(self, packet, seat, count):
        row=self.base+seat*0x44e0
        frame=row+0xac+24
        field=self.record+seat*0x4c30+0x4a84
        self.put(field,0)
        for _ in range(2):
            self.inbox.append(packet)
            self.run(0x13c078+self.delta,0x100000)
            check(not self.inbox,"receive pump did not poll")
            check(self.get(row+0x44bc)==1 and self.get(row+0x44ac)==6*count,"parser/duplicate")
        check(self.get(frame)==1 and self.get(frame+4)&65535==0x411,"buttons")
        check(self.m.mem_read(row+0x24ac,6*count)==packet[30:],"ring bytes")
        axes = [128]*4 if count==1 else [122,122,134,134]
        check(self.m.mem_read(frame+6,4)==bytes(axes),"analog predictor")
        for i,value in enumerate([0,row+12,6*count,0x1880000,self.table]):
            self.set(17+i,value)
        self.run(0x13acc0+self.delta,0x13ad44+self.delta)
        check(self.reg(17)==6*count and self.reg(19)==0 and self.get(field)&65535==2,"player handler")


def main():
    inputs=[]
    for profile in json.loads(Path('engine/profiles.json').read_text()):
        if profile['game'] not in ('rta','rta-eu-101'):
            continue
        path=Path('engine/games')/profile['game']/'disc'/profile['boot']
        if not path.is_file():
            continue
        elf=path.read_bytes()
        check(hashlib.sha256(elf).hexdigest()==profile['elfSha256'].lower(), "unknown ELF")
        for count in (1,16):
            for seat in (0,1):
                inputs.append((profile['game'],elf,profile['game']!='rta',seat,count))
    check(inputs,"No extracted disc found")
    packets=[Machine(elf,pal,seat).build(seat,count) for _,elf,pal,seat,count in inputs]
    result=subprocess.run(['dotnet','Tests/RoomTests/bin/Release/net10.0/RoomTests.dll','--native-datagrams'],
        input=''.join(p.hex()+'\n' for p in packets),capture_output=True,text=True,timeout=60)
    check(result.returncode==0,result.stderr)
    returned=[bytes.fromhex(line[9:]) for line in result.stdout.splitlines() if line.startswith('DATAGRAM ')]
    check(returned==packets,"relay data changed")
    for (game,elf,pal,seat,count),packet in zip(inputs,returned):
        Machine(elf,pal,1-seat).consume(packet,seat,count)
        print(game, 'P'+str(seat+1), len(packet),'bytes,',count,'commands, duplicate ignored, field applied')
    if len(inputs)==8:
        if packets[:4]==packets[4:]:
            for i,(game,elf,pal,seat,count) in enumerate(inputs):
                Machine(elf,pal,1-seat).consume(returned[(i+4)%8],seat,count)
            print("Both editions decoded the other edition's matching test records")
        else:
            print("Edition-specific bytes detected. Skipping mixed replay.")


if __name__=='__main__':
    main()

