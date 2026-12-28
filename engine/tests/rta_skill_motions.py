"""Audit the locally converted Sandbox skill clips. Pass one or more ISO paths."""
from pathlib import Path
import sys
import math
import struct

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
import rta_motion as motion
import rta_equipment as eq


def check(iso):
    library = eq.Library(iso)
    disc = library.disc
    attached = set()
    long_weapons = set()
    for name in library.meshes:
        if eq.content.family(eq.content.BASES.index(name)) not in ('weapon','shield','throwing weapon','throwable potion'):
            continue
        choices = library.choices(name)
        assert set(choices)==set(eq.PREFIXES),name
        key,variants = choices['hem']
        assert variants and all(pair==(key,variants) for pair in choices.values())
        for variant in variants:
            mesh,_ = library.objects[key][variant]
            slot = disc.read(mesh[0],20)[19]
            assert slot<7,(name,variant,slot)
            attached.add(slot)
            if slot==6:long_weapons.add(name)
    assert 'staff' in long_weapons and attached=={0,1,2,5,6}
    # Check every body variant, including quivers and drawn arrows.
    for archive in ('select.lmp','select2.lmp'):
        missing = {i:set() for i in range(7)}
        for name,extent in disc.entries(archive).items():
            if '_bodyv' not in name or not name.endswith('.vif'):continue
            prefix = name.split('_')[0]
            body = disc.read(*extent)
            start = body[34]*16
            for slot in range(7):
                raw = body[start+52*slot:start+52*(slot+1)]
                grip = library.grip(body,prefix,slot)
                if any(raw):
                    assert grip==struct.unpack('<I12f',raw)
                else:
                    missing[slot].add(prefix)
                    anchor = start+(52 if slot==5 else 0)
                    assert grip[0]==(12 if slot==4 else body[anchor])
                assert 0<grip[0]<64 and all(map(math.isfinite,grip)),(name,slot)
                a,b,c,d,e,f,g,h,i = grip[1:10]
                assert abs(a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g))>0.5,(name,slot)
        assert missing=={0:set(),1:set(),2:set(),3:{'im','hem','em'},
                         4:{'im','hem','em','ef'},5:{'im','hem','em','ef'},6:{'hem'}},missing
    print(iso.name,len(long_weapons),'long weapon bases checked across all player sockets')
    rigs = list(motion.archives(iso))
    count = 0
    stance_count = 0
    for model,rig in enumerate(rigs):
        equipment = list(motion.weapons(rigs,model))
        stance_count += len(equipment)
        assert len(equipment)*112 <= 0x2000
        donor = int(model in (3,5,7,9))
        for stance,key,data in equipment:
            assert data[0] == rig['ohw_idlea'][0]
            assert data[4:8] == rigs[donor][key][4:8]
            pose,keys = motion.decode(data)
            assert len(pose) == data[0]
            if 'block' not in key:
                assert keys,(model,key)
        for stance,prefix in motion.WEAPONS.items():
            added = {key for j,key,_ in equipment if j==stance}
            if prefix+'_idlea' in rig:
                assert not added
                continue
            needed = {'idlea','idled','walk','jog','hitreaction'}
            if stance==4:
                needed.update(('attacka','attackb'))
            else:
                needed.update(('block','blockgo','blockop','blockhit','evade'))
                needed.update(k.split('_')[1] for k in rigs[donor] if k.startswith(prefix+'_atakseq'))
            assert {prefix+'_'+action for action in needed} <= added,(model,stance)
        bank = list(motion.motions(rigs,model))
        for role,key,offset,data in bank:
            assert offset%16 == 0 and offset + len(data) <= 0x1dc00
            assert data[20:60] == bytes(40)
            assert data[0] == rig['ohw_idlea'][0]
            assert data[112:112+data[0]] == rig['ohw_idlea'][112:112+data[0]]
            pose,keys = motion.decode(data)
            assert len(pose) == data[0] and keys,(model,key)
            if key in rig and motion.decode(rig[key])[1]:
                assert (pose,keys) == motion.decode(rig[key])
            else:
                # Compare all body rotation keys, including their frame times.
                def rotations(index,clip):
                    bones = motion.skeleton(index,clip)
                    return [(frame,bones.index(j),v) for frame,t,j,v in motion.decode(clip)[1]
                            if not t and j in bones]
                actual = rotations(model,data)
                assert actual and any(data[4:8] == donor[key][4:8] and
                                      actual == rotations(i,donor[key])
                                      for i,donor in enumerate(rigs) if key in donor), (model,key)
            count += 1
        for job in range(7):
            available = set(rig)
            end = 16
            for role,key,offset,data in bank:
                if role in (7,job):
                    assert offset >= end
                    end = offset+len(data)
                    available.add(key)
            required = {'bash','b_attackb','nw_atakseq3','ohw_cast','ohw_atakseq1','cyclone1','cyclone2'}
            if job == 0:
                required.update(('ohw_slam','ohw_warcry','dha_quake','dha_whirlwind','ohw_shldbash'))
            if job == 5:
                required.update(('ohw_taunt','ohw_battlecry','ohw_roar','ohw_bloodlust'))
            assert not required-available,(model,job,required-available)
    print(iso.name, count, 'skill clips and', stance_count, 'weapon clips checked across 12 models and 7 classes')


if __name__ == '__main__':
    if not sys.argv[1:]:
        raise SystemExit('Pass one or more verified ISO paths')
    for arg in sys.argv[1:]:
        check(Path(arg))
