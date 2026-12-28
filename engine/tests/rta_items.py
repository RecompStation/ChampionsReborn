"""Run mixed Windows collection checks using a disposable guest save fixture."""
import argparse
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import uuid
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'engine/scripts'))
import rta_content as content
import rta_saves as saves


def catalogue_image(path):
    data=path.read_bytes()
    segments=[]
    for i in range(struct.unpack_from('<H',data,44)[0]):
        t,offset,addr,_,size=struct.unpack_from('<5I',data,struct.unpack_from('<I',data,28)[0]+i*32)
        if t==1:
            segments.append((addr,addr+size,offset))
    def position(address):
        return next(offset+address-start for start,end,offset in segments if start<=address<end)
    return data,position


def prepare(source, target, european, blob):
    region = 'BESLES-53039' if european else 'BASLUS-20973'
    disc = 'rta-eu-101/disc/SLES_530.39' if european else 'rta/disc/SLUS_209.73'
    base = 0x3f8f50 if european else 0x3f7650
    image,position = catalogue_image(ROOT/'engine/games'/disc)
    entries = []
    for i,(kind,name,size) in enumerate(json.loads((source/'index.json').read_bytes())):
        name = name.replace('BASLUS-20973',region)
        if kind=='folder':
            entries.append((kind,name))
            continue
        data = bytearray((source/f'{i:03}.sav').read_bytes())
        if size==0x4bc78:
            if data[0x32e:0x330]!=b'b\0' or data[:4]!=b'hub\0':
                raise ValueError('Expected the single-character hub fixture from the browser test')
            # Populate the isolated copy only. The first weapon remains equipped.
            bag = 0x32e + 0x130
            rows = blob.split('|')[2].split(';')
            # Rebuild the loose-item bag so automatic healing cannot pick the
            # starter potion instead of the Rose Tonic under test.
            data[bag+2*4616:bag+3*4616] = bytes(4616)
            counts = [0,struct.unpack_from('<I',data,bag+4616+4608)[0],0]
            for row in rows:
                index,_,_,_,damage,element,low,high = map(int,row.split(',')[1:9])
                group = content.inventory_bag(index)
                slot = counts[group]
                if slot>=64:
                    raise ValueError('Fixture bag full')
                counts[group]+=1
                # The fixture already equips a coat and boots. Point those two
                # equipment references at the new pieces in the disposable copy.
                equipment = {'vanguard.wardens_coat':4, 'vanguard.wardens_boots':10}
                uid = row.split(',')[0]
                if uid in equipment:
                    struct.pack_into('<I',data,0x32e+0x43f0+4*equipment[uid],1000+slot)
                p = bag+group*4616+slot*72
                data[p:p+72] = bytes(72)
                struct.pack_into('<IH',data,p,index,2 if uid=='vanguard.rose_tonic' else 1)
                at = position(base+64*index+40)
                # Use the first model, not the catalogue's model count.
                flags = struct.unpack_from('<Q',image,at)[0] & ~(31 << 11)
                struct.pack_into('<Q',data,p+8,flags)
                if row.count(',')==21:
                    fields = list(map(int,row.split(',')[1:]))
                    effects = [v for k,n in zip(fields[13::2],fields[14::2]) for v in (k,n,0,0)]
                    effects[2:4] = [fields[5],0x5243]
                    struct.pack_into('<BBH16H',data,p+32,255,255,slot,*effects)
                    continue
                struct.pack_into('<BBH16H',data,p+32,255,255,slot,35,damage,0,0x5242,
                                 element,low,high,0,14,1,0,0,65535,0,0,0)
            for group,count in enumerate(counts):
                struct.pack_into('<I',data,bag+group*4616+4608,count)
        entries.append((kind,name,bytes(data)))
    saves.publish(target,entries)
    saves.load(target)


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('fixture',type=lambda s:uuid.UUID(s).hex)
    args = parser.parse_args()
    root = ROOT/'engine/games/rta/room-tests'
    peer = root/('lobby-'+args.fixture)/'peer1'
    generation = (peer/'current').read_text().strip()
    if not re.fullmatch('[0-9]{19}',generation):
        raise ValueError('Invalid fixture pointer')
    # This fixture supplies its own Vanguard definitions and fixed inventory slots.
    sources = list(content.inputs(ROOT/'Content','rta',bundled=True))[:2]
    sources[1] = ('Reborn', (ROOT/'engine/tests/fixtures/packs/Reborn/manifest.json').read_bytes())
    demo = json.loads((ROOT/'engine/tests/fixtures/packs/vanguard/manifest.json').read_bytes())
    # Use a nonzero price with a remainder to verify both the charge and resale rounding.
    next(item for item in demo['definitions'] if item['id']=='vanguard.dawnstrike')['price'] = 137
    sources.append(('vanguard',json.dumps(demo).encode()))
    payload = content.compile_packs(sources)
    pack = content.encode_pack(payload)
    digest = content.gameplay_hash(payload)
    gameplay,names = content.split_names(content.decode_pack(pack))
    blob = gameplay.decode('ascii')
    os.environ.update(RTA_CONTENT_HASH=digest,RTA_CONTENT_V1=blob,RTA_ITEM_NAMES=names)
    for european in (False,True):
        run = uuid.uuid4().hex
        with tempfile.TemporaryDirectory(dir=root) as staging:
            # RoomTests accepts only a 32-digit run ID. Never overwrite a fixture.
            prepare(peer/generation,Path(staging)/'peer1',european,blob)
            target = root/('lobby-'+run)
            Path(staging).rename(target)
            try:
                subprocess.run(['dotnet','run','-c','Release','--project','Tests/RoomTests','--',
                                '--game','--party-pair','--launcher-defaults','--item-collection','--verify-import','--verify-gameplay',
                                '--eu-guest' if european else '--eu-host'],cwd=ROOT,check=True,
                               env=dict(os.environ,RTA_DISC_IMPORT=run))
            finally:
                target.rename(staging)
