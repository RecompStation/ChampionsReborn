"""Audit the locally converted Sandbox skill clips. Pass one or more ISO paths."""
from pathlib import Path
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
import rta_motion as motion


def check(iso):
    # Check both body archives used for player and menu rendering.
    for bodies in motion.models(iso,['select','select2'],'_bodyv1.vif'):
        assert len(bodies) == 12
        rotations = list(motion.bow_rotations(bodies))
        assert all(len(r)==9 and any(r) for r in rotations)
        missing = set()
        for key,body in bodies.items():
            start = body[0x22]*16
            if not any(body[start+5*52:start+6*52]):
                missing.add(key)
                hand = body[start+52:start+104]
                assert len(hand)==52 and 0 < int.from_bytes(hand[:4],'little') < 64
                assert any(hand[40:])
        assert missing == {'im','hem','em','ef'},missing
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
