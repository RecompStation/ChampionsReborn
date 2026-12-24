"""Audit spell identities, icon lookups and optional particle presets on local discs.

Run after building both supported profiles. Pass --list to print the catalogue.
Only reads local assets, no textures are written to the checkout.
"""
from pathlib import Path
import struct
import re
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'engine/scripts'))
import rta_assets
import rta_content
sys.path.insert(0,str(ROOT/"ContentEditor"))
from compiler import icon_pixels,tree_catalogue,CREATURE_PREVIEWS
from preview import Library


def audit(game,iso):
    pal=game=='rta-eu-101'
    ram=(ROOT/'engine/games'/game/'explore_ram.bin').read_bytes()
    word=lambda addr:struct.unpack_from('<I',ram,addr)[0]
    string=lambda addr:ram[addr:addr+64].split(b'\0',1)[0].decode('ascii')
    table=0x41ca70 if pal else 0x41b170
    catalogue=tree_catalogue()
    for job,offset in zip(rta_content.trees.TREES,[18584,20024,19304,20744,21464,22304,23064]):
        base=0x4f0000+offset+(6400 if pal else 0)
        nodes=rta_content.trees.TREES[job]
        masks=base-offset-2760+2696*list(catalogue).index(job)
        for slot in range(40,45):
            at=masks+56*slot
            assert ram[at-8]==255 and word(at)==word(at+4)==0
        for i,(sid,kind,x,y,parent,_) in enumerate(nodes):
            a=base+40*i
            row=catalogue[job][i]
            assert row[5] and row[6]['description'],(job,i)
            assert ram[a+1]==row[6]['level'],(job,i)
            if not kind:
                start=0x4f0000-2760+2696*list(catalogue).index(job)+(6400 if pal else 0)
                ability=next(start+j*56 for j in range(48) if word(start+j*56)==sid)
                assert ram[ability-7]==row[6]['maxRank'],(job,i)
            assert (word(a+8),ram[a],word(a+32),word(a+36))==(sid,kind,x,y)
            if parent.startswith("n"):
                assert [word(a+24),word(a+16)]==nodes[int(parent[1:])][:2]
            else:assert word(a+24)==(0 if parent else 0xffffffff)
        assert word(base+40*len(nodes))==65535
    rows=[]
    for i in range(1,102):
        obj=word(table+4*i)
        vtable=word(obj+96)
        method=word(vtable+60)
        icon=string((word(method+12)&65535)*65536+struct.unpack_from('<h',ram,method+20)[0])
        rows.append((i,string(word(obj)),icon))
        if i in rta_content.SKILL_ICONS:
            assert icon==rta_content.SKILL_ICONS[i],(game,i,icon)
    assert {row[2] for row in rows}-{'icblank.tex'}==set(rta_content.SKILL_ICONS.values())
    for addr in [0x8e8788,0x8e4bf0,0x8e8378,0x8e6040,0x8e6c90,0x8e7688,0x8e8508]:
        addr+=0x2a00 if pal else 0
        assert word(addr+40)==addr
    disc=rta_assets.Disc(iso)
    with disc.file:
        # The skill tree uses framed inventory artwork, including for skills
        # assigned to classes that do not load the donor's page.
        pages=disc.entries('inventry.lmp')
        framed=set()
        for job,nodes in rta_content.trees.TREES.items():
            name='barbarian' if job=='warrior' else job.lower()
            tex=disc.read(*pages[f'skilltree{name}.tex'])
            w,h=struct.unpack_from('<HH',tex)
            rx,ry=(26,49) if pal else (32,43)
            for sid,kind,x,y,*_ in nodes:
                if kind!=1:continue
                cx,cy=x+25,y+27
                if pal:cx,cy=(cx*4+2)//5,(cy*8+3)//7
                assert rx<=cx<=w-rx and ry<=cy<=h-ry,(game,job,sid)
                framed.add(sid)
        assert set(rta_content.SKILL_ICONS)<=framed
        entries=disc.entries('icons.lmp')
        for name in rta_content.SKILL_ICONS.values():
            tex=disc.read(*entries[name])
            assert len(icon_pixels(tex))==4096
        effects=disc.entries('fx.lmp')
        for cue in ('ew_shockfrost','ew_shock','he_heal','ew_shockfrost_hit','ew_shock_hit','de_disbolt_hit','bw_bash','bw_cyclone','ew_firestorm','de_shadowstep','de_sumskel','bw_bull_hit','ew_firestorm_hit','ew_flares_hit','ew_coldwpn_hit'):
            assert 'spel_'+cue+'.anm' in effects
    header=(ROOT/'engine/runtime/include/ps2/rta_companion_models.hpp').read_text()
    models=re.findall(r'^    \{"([a-z_0-9]+)","',header,re.M)
    assert models==['skeleton','gooddog',*CREATURE_PREVIEWS], 'Companion IDs differ from editor'
    library=Library(iso)
    with library.disc.file:
        for key in ['pet:11','pet:90',*('pet:'+str(i) for i in range(101,101+len(CREATURE_PREVIEWS)))]:
            info,data=library.scene(key)
            assert info['key'] and data.startswith(b'CAR1') and len(data)>128,(game,key)
    print(game,len(rows),'skill records,',len(rta_content.SKILL_ICONS),'distinct icons')
    return rows


if __name__=='__main__':
    us=audit('rta',next((ROOT/'isos').glob('*USA*.iso')))
    eu=audit('rta-eu-101',next((ROOT/'isos').glob('*Europe*.iso')))
    assert us==eu
    # Every original player-tree placement must have a known reuse path.
    import collections
    places=collections.defaultdict(list)
    for job,nodes in rta_content.trees.TREES.items():
        for sid,kind,x,y,parent,key in nodes:
            places[(kind,sid)].append(job)
    spells={sid for kind,sid in places if kind}
    masks={sid for kind,sid in places if not kind}
    assert spells==set(rta_content.NATIVE_SKILLS)|rta_content.FIXED_SKILLS
    assert masks=={16,64,512,131072,262144}
    assert {i for i,_,_ in us}-spells=={3,24,25,27,28,29,30,100,101}
    if '--coverage' in sys.argv:
        print('ID | Record | Authoring path | Trees')
        print('---|---|---|---')
        for i,name,_ in us:
            path='Native action' if i in rta_content.NATIVE_SKILLS else 'Fixed ID' if i in spells else 'Outside player trees'
            print(i,name,path,', '.join(places.get((1,i),[])),sep=' | ')
        for i,name in zip(sorted(masks),['Bind Wound','Endurance','Concentration','Slam','Dual Wield']):
            print(i,name,'Ability mask',', '.join(places[(0,i)]),sep=' | ')
    if '--list' in sys.argv:
        for row in us:print(*row)
