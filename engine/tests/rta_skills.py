"""Compiler and native adapter regressions. Use --native after building both editions."""
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ENGINE=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ENGINE/'scripts'))
import rta_content as c

native='--native' in sys.argv
if native:
    sys.argv.remove('--native')


mixed_con_rooms='--mixed-con-rooms' in sys.argv
con_rooms=mixed_con_rooms or '--con-rooms' in sys.argv
if mixed_con_rooms:
    sys.argv.remove('--mixed-con-rooms')
if '--con-rooms' in sys.argv:
    sys.argv.remove('--con-rooms')
rooms=con_rooms or '--rooms' in sys.argv
if '--rooms' in sys.argv:
    sys.argv.remove('--rooms')


GROUP=[{"creature":11,"count":2,"limit":2,"health":150,"damage":125,"seconds":5,"guard":15,"scaling":2,"level":4,"formation":1,"behavior":0,"arrival":3,"departure":2,"size":95},{"creature":90,"count":1,"limit":1,"health":125,"damage":110,"seconds":7,"guard":0,"scaling":1,"level":1,"formation":2,"behavior":1,"arrival":4,"departure":2,"size":130}]


def effect(kind='damagePercent',event='learned',amount=10,**kw):
    return dict(dict(kind=kind,event=event,amount=amount,growth=0,chance=100,below=100,duration=90,radius=12),**kw)


class Skills(unittest.TestCase):
    def setUp(self):
        # Fixtures allocate slots starting at 103. Local promoted packs may already own them.
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root=Path(tmp.name)/'Content'
        fixtures=ENGINE.parent/'Tests/Fixtures'
        shutil.copytree(ENGINE.parent/'Content/Base',self.root/'Base')
        shutil.copytree(fixtures/'Reborn',self.root/'Reborn')
        shutil.copytree(fixtures/'packs/nova',self.root/'Official/nova')
        self.sources=dict(c.inputs(self.root,'rta',bundled=True))
        self.nova=json.loads(self.sources['nova'])
        self.skill=self.nova['skills'][0]

    def build(self):
        return c.compile_packs({**self.sources,'nova':json.dumps(self.nova).encode()}.items())

    def combat_fixture(self):
        s=self.skill
        s['rules']=[
            dict(action='explosion',event='onHit',visual='embers',amount=20,growth=5,radius=4,repeats=2,delay=2,sustain="stationary"),
            dict(action='mana',event='onHit',requires='previousSuccess',amount=3),
            dict(action='damagePercent',event='learned',weapon='sword',amount=50),
            dict(action='explosion',event='onContact',origin='caster',sustain='holdButton',repeats=3,delay=1,upkeep=2),
            dict(action='criticalChance',event='onCast',duration=3,amount=100),
            dict(action='freeze',event='onCritical',duration=2,radius=0),
            dict(action='manaSteal',event='learned',amount=10,weapon='dualWield'),
            dict(action='blockChance',event='learned',amount=100,weapon='shield')]
        s.update(shape='bolt',travel=dict(aim='straight',count=3,spread=90,lifetime=20,
                      castFx='gold',flightFx='frost',hitFx='nature',lingerFx='arcane',lingerTicks=112))
        return self.build()

    def test_legacy_rule_bytes(self):
        s=self.skill
        s.update(rules=[dict(event='onHit',action='explosion')],travel=dict(origin='nearestEnemy'))
        baseline=self.build()
        self.assertIn(b':1,',baseline)
        s['travel'].update(facing='unchanged',castFx='none',flightFx='automatic',arc=90)
        s['rules'][0].update(recipient='self',footprint='circle',delivery='instant')
        self.assertEqual(self.build(),baseline)
        self.assertEqual(c.decode_pack(c.encode_pack(baseline)),baseline)
        for extra in [dict(arc=True),dict(trail='bogus'),dict(recipient='allies'),dict(unknown=None)]:
            s['rules']=[extra]
            with self.assertRaises(ValueError):self.build()

    def test_directed_effects(self):
        s=self.skill
        rule=dict(event='onCast',action='damagePercent',origin='caster',footprint='cone',arc=65,change='decrease')
        s.update(rules=[rule],travel=dict(facing='weakestEnemy',aimRange=15,castFx='gold',lingerFx='arcane'))
        for target in c.RULE_FIELDS['recipient'][1:]:
            rule.update(recipient=target)
            blob=self.build()
            self.assertIn(b':2,',blob)
            self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        for invalid in [dict(action='manaRegen'),dict(arc=0),dict(event='learned'),dict(recipient='typo')]:
            s['rules']=[rule|invalid]
            with self.assertRaises(ValueError):self.build()
        rule.update(origin='nearestEnemy',delivery='projectile',trail='frost',afterFx='gold')
        s.update(template='native',native=11,rules=[rule])
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        s.update(companions=GROUP)
        s['travel']['origin']='nearestEnemy'
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        s['travel']['flightFx']='gold'
        with self.assertRaises(ValueError):self.build()

    def test_all_rule_actions(self):
        for i,action in enumerate(c.RULE_FIELDS['action']):
            with self.subTest(action=action):
                event='learned' if 10<=i<=24 or i>=28 else 'onHit'
                self.skill.update(template='trait',rules=[dict(action=action,event=event)],
                                  rankDescription='{rule1} per trigger.')
                blob=self.build()
                self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.skill.update(rules=[dict(event='periodic',action='heal',interval=0)])
        with self.assertRaises(ValueError):self.build()

    def test_combat_rules(self):
        blob=self.combat_fixture()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        for change in [dict(interval=-1),dict(event='learned'),dict(requires='previousSuccess'),dict(delay=0),dict(radius=1000)]:
            r=self.skill['rules'][0]
            self.skill['rules'][0]=dict(r,**change)
            with self.assertRaises(ValueError):self.build()
            self.skill['rules'][0]=r
        self.skill['travel']['aim']='seek'
        with self.assertRaises(ValueError):self.build()
        del self.skill['travel']
        self.skill.update(template='trait',rules=[dict(event='onHit')])
        del self.skill['shape']
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)

    def spellblade(self):
        return json.loads((ENGINE.parent/'Tests/Fixtures/packs/spellblade/manifest.json').read_bytes())

    def class_pack(self,pack):
        blob=c.compile_packs({**self.sources,'spellblade':json.dumps(pack).encode()}.items())
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        return c.split_names(blob)

    def specialization_pack(self):
        nova=json.loads(self.sources['nova'])
        nova['specializations']=[dict(id='nova.ember',slot=1,displayName='Ember',description='Uses fire.',**{'class':'wizard'}),
                                 dict(id='nova.frost',slot=255,displayName='Frost',**{'class':'wizard'})]
        for slot,tree in enumerate(('ember','frost'),103):
            nova['skills'].append(dict(nova['skills'][0],id='nova.'+tree+'_skill',slot=slot,tree='nova.'+tree))
        return nova

    def test_shared_specialization_settings(self):
        self.nova=self.specialization_pack()
        self.nova['specializationLevel']=30
        other=self.spellblade()
        other['specializationLevel']=25
        other['specializations']=[dict(id='spellblade.arcane',slot=5,displayName='Arcane',**{'class':'cleric'})]
        other['skillTrees']['spellblade.arcane']={'s103':{}}
        self.sources['nova']=json.dumps(self.nova).encode()
        with self.assertRaisesRegex(ValueError,'agree'):self.class_pack(other)
        other['specializationLevel']=30
        core,_=self.class_pack(other)
        self.assertIn(b't,261,103,',core)
        self.assertIn(b't,257,103,',core)
        del other['requires']['nova']
        with self.assertRaises(ValueError):self.class_pack(other)
        # An otherwise valid individual page must not overflow the shared spell book.
        rows=[(257,i,17,25,0) for i in range(102,142)]
        with self.assertRaisesRegex(ValueError,'47 learned spells'):
            c.trees.validate(rows,set(range(102,142)),{}, {257:4})

    def test_multiple_specialization_nodes(self):
        self.nova=self.specialization_pack()
        for slot in range(105,109):
            source=self.nova['skills'][1+slot%2]
            self.nova['skills'].append(dict(source,id=f'nova.test_{slot}',slot=slot))
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        core,names=c.split_names(blob)
        self.assertEqual(core.count(b't,257,'),3)
        self.assertEqual(core.count(b't,511,'),3)
        self.assertIn(b'Frost'.hex(),names)

    def test_specialization_points(self):
        self.nova=self.specialization_pack()
        original=self.build()
        self.nova['specializationPoints']={'30':1}
        self.assertEqual(self.build(),original)
        self.nova['specializationPoints']={'30':2,'32':0,'35':3}
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.assertIn(b'nova.ember,2,2,0,0,0,3',blob)
        for bad in ({'29':2},{'61':1},{'30':-1},{'31':True},{'32':21},[1]):
            self.nova['specializationPoints']=bad
            with self.assertRaises(ValueError):self.build()

    def test_specializations(self):
        self.nova=self.specialization_pack()
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        core,names=c.split_names(blob)
        c.validate_gameplay(core)
        self.assertIn(b'z,1,4,30,,,nova.ember',core)
        self.assertIn(b't,511,104,',core)
        self.assertNotIn(b't,4,104,',core)
        self.assertIn(b'Ember'.hex(),names)
        base=c.saved_items(core.decode())
        self.nova['specializations'][0]['displayName']='Heat'
        self.assertEqual(c.split_names(self.build())[0],core)
        self.nova['specializationLevel']=21
        lower=c.saved_items(c.split_names(self.build())[0].decode())
        self.assertTrue(c.compatible_items(base,lower))
        self.assertFalse(c.compatible_items(lower,base))
        for level in [0,True,61]:
            self.nova['specializationLevel']=level
            with self.assertRaises(ValueError):self.build()
        for bad in [{'slot':255},{'slot':0},{'class':'missing'},{'id':'other.broken'}]:
            self.nova=self.specialization_pack()
            self.nova['specializations'][0].update(bad)
            with self.assertRaises(ValueError):self.build()
        self.nova=self.specialization_pack()
        self.nova['skills'][1]['tree']=['wizard','nova.ember']
        with self.assertRaises(ValueError):self.build()
        self.nova=self.specialization_pack()
        self.nova['skills'][1]['tree']='all'
        with self.assertRaises(ValueError):self.build()
        # Custom class with an external donor skill. The class tree is untouched.
        pack=self.spellblade()
        pack['specializations']=[dict(id='spellblade.path',slot=11,displayName='Path',**{'class':'spellblade.spellblade'})]
        pack['skillTrees']['spellblade.path']={'a311':{}}
        compiled,_=self.class_pack(pack)
        self.assertIn(b'z,11,8,30,',compiled)
        self.assertIn(b't,267,311,',compiled)
        self.assertNotIn(b't,8,311,',compiled)

    def test_class_registry(self):
        pack=self.spellblade()
        p=pack['classes'][0]
        data,_=self.class_pack(pack)
        c.validate_gameplay(data)
        renamed,labels=self.class_pack(dict(pack,classes=[dict(p,displayName='Mystic',icon=0,description='')]))
        self.assertEqual(data,renamed)
        self.assertIn('Mystic'.encode().hex(),labels)
        identities=c.saved_items(data.decode())
        self.assertEqual(identities['class:spellblade.spellblade'],('8','0'))
        for change in [dict(slot=7),dict(slot=256),dict(base='unknown'),dict(races=0),
                       dict(starter=103),dict(strength=100),dict(weapon=10),dict(damage=-1)]:
            with self.subTest(change=change),self.assertRaises(ValueError):
                self.class_pack(dict(pack,classes=[dict(p,**change)]))
        with self.assertRaises(ValueError):self.class_pack(dict(pack,classes=[p,p]))
        moved,_=self.class_pack(dict(pack,classes=[dict(p,slot=15)]))
        self.assertFalse(c.compatible_items(identities,c.saved_items(moved.decode())))
        pack['classOverrides']={'warrior':dict(displayName='Knight',health=20)}
        newer,_=self.class_pack(pack)
        self.assertTrue(c.compatible_items(identities,c.saved_items(newer.decode())))
        pack['classes']+=[dict(id='spellblade.job'+str(i),slot=i,base=job,displayName='Test')
                          for i,job in enumerate(c.trees.CLASS_IDS,9)]
        self.class_pack(pack)

    def test_class_equipment_and_assignments(self):
        pack=self.spellblade()
        item=dict(id='spellblade.mail',type='armor',base='chainmail1',rarity='rare',
                  lootBP=100,shopBP=0,requirements={'level':10},classMask=384)
        pack['definitions']=[item]
        pack['classOverrides']={'shadowKnight':dict(displayName='Night Guard',mana=10)}
        pack['skills']=[dict(self.skill,id='spellblade.arc',slot=103,tree='spellblade.spellblade')]
        data,_=self.class_pack(pack)
        c.validate_gameplay(data)
        self.assertIn(b't,8,103,',data)
        for invalid in (128,256,640,65536):
            item['classMask']=invalid
            with self.assertRaises(ValueError):self.class_pack(pack)

    def starting_pack(self):
        pack=self.spellblade()
        profile=pack['classes'][0]
        profile['weapon']='reborn.emberfang'
        for field,base in zip(c.START_SLOTS,[127,235,236,237,238,239]):
            uid='spellblade.'+field
            pack['definitions'].append(dict(id=uid,type=c.family(base),base=c.BASES[base],
                rarity='rare',lootBP=0,shopBP=0,classMask=127,effects={'strength':1}))
            profile[field]=uid
        pack['classOverrides']={'warrior':dict(displayName='Warrior',**{f:profile[f] for f in c.KIT_FIELDS})}
        return pack

    def test_starting_variants(self):
        pack=self.starting_pack()
        data,_=self.class_pack(pack)
        c.validate_gameplay(data)
        profiles=[r for r in data.split(b'~')[1].split(b';') if r.startswith(b'c,')]
        self.assertEqual(len(profiles),2)
        for row in profiles:
            p=c.parse_class(row)
            self.assertEqual([p[k] for k in c.KIT_FIELDS],[15,127,235,236,237,238,239])
            self.assertEqual([(int(v)-64)//96 for v in row.split(b',')[-7:]],list(range(7)))
        for field,value in [('chest','spellblade.helmet'),('shield','missing.id'),('weapon',607)]:
            with self.subTest(field=field),self.assertRaises(ValueError):
                self.class_pack(dict(pack,classes=[dict(pack['classes'][0],**{field:value})]))
        pack['definitions'][0]['classMask']=2
        with self.assertRaisesRegex(ValueError,'excludes'):self.class_pack(pack)
        pack['definitions'][0]['classMask']=127
        pack['definitions'][0]['requirements']={'level':10}
        with self.assertRaisesRegex(ValueError,'level 1'):self.class_pack(pack)

    def test_extended_classes_and_starting_gear(self):
        pack=self.spellblade()
        for i in [*range(9,22),255]:
            pack['classes'].append(dict(id='spellblade.class'+str(i),slot=i,base=c.trees.CLASS_IDS[i%7],
                displayName='Knight',weapon=15,shield=127,chest=235,boots=236,gloves=237,helmet=238,leggings=239))
        item=dict(id='spellblade.mail',type='armor',base='chainmail1',rarity='rare',
                  lootBP=100,shopBP=0,requirements={'level':10},classMask=128,classSlots=[18,255])
        pack['definitions']=[item]
        data,_=self.class_pack(pack)
        self.assertIn(b't,255,',data)
        c.validate_gameplay(data)
        for field,value in [('chest',238),('gloves',10),('weapon',607),('helmet',414),('shield',15)]:
            with self.subTest(field=field),self.assertRaises(ValueError):
                self.class_pack(dict(pack,classes=pack['classes'][:-1]+[dict(pack['classes'][-1],**{field:value})]))
        item['classSlots']=[99]
        with self.assertRaises(ValueError):self.class_pack(pack)

    def test_class_save(self):
        import rta_saves as saves,struct
        data,_=self.class_pack(self.spellblade())
        plan=saves.refund_plan(data.decode(),c.hashlib.sha256(data).hexdigest())
        card=bytearray(0x4bc78)
        struct.pack_into('<HH',card,0x68,0x4c30,1)
        struct.pack_into('<I',card,0x31c,1)
        hero=memoryview(card)[0x32e:]
        hero[0]=65
        hero[88]=1
        struct.pack_into('<I',hero,19500,0x434c5308)
        struct.pack_into('<HHI',hero,0x4b08,102,1,0xffffffff)
        hero[19499]=1
        self.assertEqual(saves.refund_slot(card,plan),card)
        old=bytearray(card)
        start=0x32e
        old[start+19499]=0
        struct.pack_into('<II',old,start+0x4460,23,1)
        struct.pack_into('<H',old,start+0x4460+104,65535)
        old[start+0x4440+208:start+0x4440+216]=b'newstyle'
        upgraded=bytearray(saves.refund_slot(old,plan))
        self.assertEqual(upgraded[start+0x4440+104:start+0x4440+112],b'newstyle')
        self.assertEqual(upgraded[start+0x4440+208:start+0x4440+216],b'newstyle')
        malformed=bytearray(upgraded)
        malformed[start+0x4440+104:start+0x4440+112]=bytes(8)
        self.assertEqual(saves.refund_slot(malformed,plan),upgraded)
        self.assertEqual(struct.unpack_from('<II',upgraded,start+0x4460),(23,1))
        self.assertEqual(struct.unpack_from('<II',upgraded,start+0x4460+104),(102,1))
        struct.pack_into('<H',upgraded,start+0x4460+104,65535)
        self.assertEqual(saves.refund_slot(upgraded,plan),upgraded)
        from unittest.mock import patch
        import rta_pcsx2
        with patch.dict(os.environ,RTA_CONTENT_V1=data.decode(),RTA_CONTENT_HASH=c.hashlib.sha256(data).hexdigest()):
            for region in rta_pcsx2.REGIONS.values():
                folder='/'+region
                root=self.root.parent/region
                path=folder+folder+'_slot0'
                saves.publish(root,[('folder',folder),('file',path,bytes(card))])
                entries=[]
                self.assertFalse(saves.mc.check_card('RTA',saves.load(root),entries))
                self.assertIn(('file',path,bytes(card)),entries)
        with self.assertRaises(ValueError):saves.refund_slot(card,{})
        hero[80]=1
        with self.assertRaises(ValueError):saves.refund_slot(card,plan)

    def test_rank_actions(self):
        for action,k,d in [('fireRing','power',dict(shape='chain',status='slow')),
                          ('passiveStrength','power',{}),
                          ('trait','effect1',dict(effects=[effect('strength')])),
                          ('native','stat0',dict(native=55,columns=[dict(index=0,base=17,growth100=100)]))]:
            with self.subTest(template=action):
                rule=dict(mode='linear',base=12,growth=-1,cap=20)
                self.nova['skills']=[dict(self.skill,template=action,progression={k:rule},
                                         rankDescription='Rank {rank} has {'+k+'}.',**d)]
                blob=self.build()
                self.assertEqual(c.rank_value(rule,10,1),3)
                self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.nova['skills']=[dict(self.skill,rankDescription='{targets}')]
        with self.assertRaises(ValueError):self.build()

    def test_rank_curves(self):
        self.skill.update(template='native',native=11,companions=GROUP,
            description="Call {count} {creature} and {count2} {creature2}.",
            rankDescription="{level} / {level2} at {rank}, {damage}% damage.",
            progression=dict(level=dict(mode='caster',offset=-2,cap=40),
                damage=dict(mode='linear',base=110,growth=5,cap=140),
                health=dict(mode='table',values=list(range(100,110))),
                count=dict(mode='fixed',base=1)))
        blob=self.build()
        c.validate_gameplay(c.split_names(blob)[0])
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.skill['rankDescription']='Mana {mana}.'
        self.assertEqual(c.gameplay_hash(self.build()),c.gameplay_hash(blob))
        self.skill['progression']['count']['base']=2
        self.assertNotEqual(c.gameplay_hash(self.build()),c.gameplay_hash(blob))
        for key,rule in [('count',dict(mode='table',values=[1]*9+[3])),
                         ('health',dict(mode='table',values=[1])),
                         ('damage',dict(mode='caster',offset=1,cap=60)),
                         ('level',dict(mode='linear',base=2,growth=-1,cap=10)),
                         ('radius',dict(mode='fixed',base=3))]:
            old=self.skill['progression'].get(key)
            self.skill['progression'][key]=rule
            with self.assertRaises(ValueError):self.build()
            if old:self.skill['progression'][key]=old
            else:del self.skill['progression'][key]
        for line in ['{unknown}','{radius}','{effect1}','{level','%d','{creature3}']:
            self.skill['rankDescription']=line
            with self.assertRaises(ValueError):self.build()

    def test_pack(self):
        blob=self.build()
        raw=c.encode_pack(blob)
        self.assertEqual(c.decode_pack(raw),blob)
        with self.assertRaises(ValueError):
            c.decode_pack(raw[:-1]+bytes([raw[-1]^1]))
        digest=c.gameplay_hash(blob)
        self.skill['displayName']='Other Name'
        self.assertEqual(c.gameplay_hash(self.build()),digest)
        self.skill['cooldown']+=1
        self.assertNotEqual(c.gameplay_hash(self.build()),digest)
        self.assertEqual(c.saved_items(c.split_names(blob)[0].decode())['skill:nova.flame_nova'],('102','10'))

    def test_effects(self):
        before=c.gameplay_hash(self.build())
        for icon in c.SKILL_ICONS:
            self.skill.update(icon=icon,description='Frost burst!')
            payload=self.build()
            self.assertEqual(payload,c.decode_pack(c.encode_pack(payload)))
            self.assertEqual(before,c.gameplay_hash(payload))
        self.skill.update(element='cold',sound='frost',particle='frost',status='freeze',
                          bonus=5,drain=15,stacking='extend',stacks=2)
        for shape in c.SKILL_CHOICES['shape']:
            self.skill['shape']=shape
            blob=self.build()
            self.assertEqual(blob,c.decode_pack(c.encode_pack(blob)))
            self.assertNotEqual(c.gameplay_hash(blob),before)
        for key,bad in [('icon',2),('shape','bad'),('speed',0),('duration',601),('description','%s'),
                        ('chance',101),('template','heal'),('status','bad'),('element',None)]:
            with self.subTest(key=key):
                self.nova['skills']=[dict(self.skill,**{key:bad})]
                with self.assertRaises(ValueError):self.build()

    def test_trees(self):
        original=c.gameplay_hash(self.build())
        saved=c.saved_items(c.split_names(self.build())[0].decode())
        for job in [*c.trees.TREES,'all']:
            self.skill['tree']=job
            blob=self.build()
            self.assertEqual(blob,c.decode_pack(c.encode_pack(blob)))
            self.assertEqual(original==c.gameplay_hash(blob),job=='wizard')
            self.assertEqual(saved.items()<=c.saved_items(c.split_names(blob)[0].decode()).items(),job in ('wizard','all'))
        self.nova['skillTrees']={'cleric':{'n2':{'parent':'s102'}}}
        self.assertIn(b't,1,2,237,121,104',self.build())
        self.nova['skillTrees']={'warrior':{'s102':{'replace':'n4'},'n7':{'parent':'s102','x':235,'y':211}}}
        self.assertIn(b't,0,7,235,211,104',self.build())
        for change in [{'n0':{'parent':'n1'}},{'s102':{'x':17,'y':24}},{'s102':{'parent':'s103'}},
                       {'s102':{'replace':'n20'}},{'n2':{'x':999,'y':100}}]:
            self.nova['skillTrees']['warrior']=change
            with self.assertRaises(ValueError):self.build()

    def test_shared_class_assignments(self):
        published=self.build()
        def identities(blob):
            c.validate_gameplay(c.split_names(blob)[0])
            return c.saved_items(c.split_names(blob)[0].decode())
        original=identities(published)
        self.skill['tree']=['wizard']
        self.assertEqual(published,self.build())
        self.skill['tree']=['wizard','warrior']
        shared=self.build()
        self.assertTrue(original.items()<=identities(shared).items())
        self.assertFalse(identities(shared).items()<=original.items())
        self.assertEqual({k:v for k,v in identities(shared).items() if k.startswith('learn:')},
                         {'learn:0:nova.flame_nova':'102','learn:4:nova.flame_nova':'102'})
        self.skill['tree'].reverse()
        self.assertEqual(shared,self.build())
        from unittest.mock import patch
        with patch.object(c.trees,'TREES',dict(reversed(list(c.trees.TREES.items())))):
            self.assertEqual(shared,self.build())
        self.nova['skillTrees']={'warrior':{'s102':{'replace':'n4','parent':'n0'}},
                                 'wizard':{'s102':{'x':17,'y':1300,'parent':'n1'}}}
        plan=c.trees.layout([self.nova])
        self.assertEqual([(j,p) for j,i,x,y,p in plan if i==102],[(0,2),(4,3)])
        self.assertEqual(identities(shared),identities(self.build()))
        self.skill['tree']='warrior'
        with self.assertRaisesRegex(ValueError,'wizard'):self.build()
        self.nova.pop('skillTrees')
        self.skill['tree']='all'
        all_classes=self.build()
        self.skill['tree']=list(reversed(c.trees.CLASS_IDS))
        self.assertEqual(all_classes,self.build())
        for invalid in [[],['all'],['wizard','wizard'],['wizard','unknown'],[1],None,{},'Wizard']:
            self.skill['tree']=invalid
            with self.assertRaisesRegex(ValueError,'class'):self.build()

    def test_borrow_skill_on_native_tree(self):
        other=dict(id='borrow',schema=1,version=1,requires={'reborn':1,'nova':1},
                   definitions=[],labels={},skillTrees={'warrior':{'s102':{}}})
        def compile_tree():
            return c.compile_packs({**self.sources,'borrow':json.dumps(other).encode()}.items())
        self.assertIn(b't,0,102,',compile_tree())
        del other['requires']['nova']
        with self.assertRaises(ValueError):compile_tree()

    def test_removed_skills(self):
        self.skill['tree']='none'
        self.nova['skillTrees']={'warrior':{'n7':{'removed':True},'n9':{'parent':'n4'},'n13':{'parent':'n4'}}}
        payload=self.build()
        self.assertIn(b't,7,102,0,0,0',payload)
        self.assertNotIn(b't,0,7,',payload)
        self.assertIn(b't,0,9,178,306,6',payload)
        self.assertEqual(c.decode_pack(c.encode_pack(payload)),payload)
        core=c.split_names(payload)[0]
        c.validate_gameplay(core)
        self.assertNotIn('learn:4:nova.flame_nova',c.saved_items(core.decode()))
        del self.nova['skillTrees']['warrior']['n9']
        with self.assertRaises(ValueError):self.build()
        self.nova['skillTrees']={'warrior':{'n9':{'removed':True,'x':17}}}
        with self.assertRaises(ValueError):self.build()

    def test_inherited_prerequisites(self):
        self.skill['tree']='warrior'
        changes={'n9':dict(parent=['n7','n1'],match='all')}
        self.nova['skillTrees']={'warrior':changes}
        for ancestor in ('n1','n4'):
            changes['n9']['parent']=['n7',ancestor]
            with self.assertRaisesRegex(ValueError,'already requires'):self.build()
        # An alternative path to Critical Hit makes Slashing meaningful again.
        changes['n7']=dict(parent=['n4','n2'],match='any')
        changes['n9']['parent']=['n7','n1']
        self.build()
        changes['n7']['match']='all'
        with self.assertRaisesRegex(ValueError,'already requires'):self.build()

    def test_multiple_prerequisites(self):
        self.skill['tree']='warrior'
        parents=['n0','s102','n1']
        edit=dict(parent=parents,match='all')
        self.nova['skillTrees']={'warrior':{'n3':edit,'s102':dict(x=127,y=24)}}
        all_of=self.build()
        self.assertIn(b't,0,3,127,121,373,0,1,102',all_of)
        self.assertEqual(c.decode_pack(c.encode_pack(all_of)),all_of)
        c.validate_gameplay(c.split_names(all_of)[0])
        parents.reverse()
        self.assertEqual(self.build(),all_of)
        edit['match']='any'
        any_of=self.build()
        self.assertIn(b't,0,3,127,121,372,0,1,102',any_of)
        self.assertNotEqual(c.gameplay_hash(any_of),c.gameplay_hash(all_of))
        self.assertEqual(c.saved_items(c.split_names(all_of)[0].decode()),
                         c.saved_items(c.split_names(any_of)[0].decode()))
        edit.update(match='grouped',groups={'n0':1,'n1':1})
        mixed=self.build()
        self.assertIn(b't,0,3,127,121,374,512,513,102',mixed)
        self.assertEqual(c.decode_pack(c.encode_pack(mixed)),mixed)
        c.validate_gameplay(c.split_names(mixed)[0])
        for invalid in [{'n2':1},{'n0':True},{'n1':47},None]:
            edit['groups']=invalid
            with self.assertRaises(ValueError):self.build()
        del edit['groups']
        edit['match']='any'
        for refs in [[],['n0','n0'],['n3','n1'],['n0','n6'],['unknown'],[None],'n0']:
            edit['parent']=refs
            with self.assertRaises(ValueError):self.build()
        edit.update(parent=parents,match='oops')
        with self.assertRaises(ValueError):self.build()
        # Replacing a weapon mastery carries its inherited either-link along.
        self.nova['skillTrees']={'warrior':{'s102':{'replace':'n0'}}}
        self.assertIn(b't,0,3,127,121,372,1,102',self.build())

    def test_tree_cache_validation(self):
        for plan in [[(0,0,17,24,0),(0,1,18,25,0)],
                     [(0,0,17,24,1)],[(0,0,17,24,3),(0,1,17,105,2)]]:
            with self.assertRaises(ValueError):c.trees.validate(plan,set())

    def test_editor_skill_review(self):
        import importlib.util
        spec=importlib.util.spec_from_file_location('editor_compiler',ENGINE.parent/'ContentEditor/compiler.py')
        editor=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(editor)
        self.skill.update(tree=['warrior','wizard'],level=59,maxRank=5,template='native',native=46,
                          effects=[effect(),effect(),effect('damageReduction'),effect('vulnerability')])
        self.nova['skillTrees']={'warrior':{'s102':{'replace':'n4','parent':'n0'}}}
        report=editor.validate(json.dumps(self.nova).encode(),content=self.root)
        notes=report['warnings']
        self.assertIn(('Skills',self.skill['id']),[(i['page'],i['key']) for i in report['issues']])
        self.assertIn(('Trees','warrior'),[(i['page'],i['key']) for i in report['issues']])
        for phrase in ('level 60','bow and arrows','duplicate triggers','incoming damage','prerequisite path'):
            self.assertTrue(any(phrase in n for n in notes),notes)
        gear={'type':'weapon','base':'shortbow','classMask':1}
        messages=editor.skill_warnings([self.nova,dict(definitions=[gear])],self.nova)
        self.assertTrue(any('wizard excluded by all custom bows' in m for m in messages))
        gear['classMask']=17
        self.assertFalse(any('excluded' in m for m in editor.skill_warnings([self.nova,dict(definitions=[gear])],self.nova)))
        fresh=json.loads(self.sources['nova'])['skills'][0]
        for shape in c.SKILL_CHOICES['shape']:
            skill=dict(fresh,shape=shape,status='slow',element='cold',radius=4,range=16)
            preview=editor.rank_preview({'skill':skill})
            self.assertNotIn('problem',preview)
            self.assertIn('slow',preview['details'])
            line=preview['line'].format_map(preview['rows'][0])
            self.assertIn('16 ft' if shape in ('chain','bolt') else '4 ft',line)

    def test_capacity(self):
        jobs=tuple(c.trees.TREES)
        self.nova['skills']=[dict(self.skill,tree=jobs[i%7],slot=i+102,id='nova.test'+str(i)) for i in range(128)]
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.nova['skills'].append(dict(self.skill,slot=230,id='nova.overflow'))
        with self.assertRaises(ValueError):self.build()
        self.nova['skills']=[dict(self.skill,slot=i+102,id='nova.test'+str(i)) for i in range(28)]
        with self.assertRaises(ValueError):self.build()

    def test_passives(self):
        for job,nodes in c.trees.TREES.items():
            for ref,node in c.trees.DONORS.items():
                if node[1]:continue
                self.nova['skillTrees']={job:{'a'+str(ref):{}}}
                if any(n[:2]==node[:2] for n in nodes):
                    with self.assertRaises(ValueError):self.build()
                else:
                    blob=self.build()
                    self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.nova.pop('skillTrees')
        self.skill.update(template='passiveStrength',tree='all',power=2,perRank=1)
        self.build()
        self.skill.update(power=200)
        with self.assertRaises(ValueError):self.build()

    def test_library(self):
        for change in [{},{'replace':'n3'}]:
            self.nova['skillTrees']={'wizard':{'a234':change}}
            blob=self.build()
            self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        for key in ['a234','a999']:
            self.nova['skillTrees']={'warrior':{key:{}}}
            with self.assertRaises(ValueError):self.build()

    def test_invalid(self):
        for field,value in [('slot',103),('tree','unknown'),('template','unknown'),('maxRank',21),
                            ('radius',0),('power',True),('cooldown',-1),('mana',1000),('displayName','!')]:
            with self.subTest(field=field):
                self.nova['skills']=[dict(self.skill,**{field:value})]
                with self.assertRaises(ValueError):
                    self.build()
        self.nova['skills']=[self.skill,dict(self.skill,id='nova.another')]
        with self.assertRaises(ValueError):
            self.build()

    @unittest.skipUnless(rooms,"Use --rooms with both installed editions")
    def test_room_specializations(self):
        # Unlock early only in this disposable pack so a fresh guest can choose.
        self.nova=self.specialization_pack()
        self.nova['specializationLevel']=1
        for spec in self.nova['specializations']:spec['class']='shaman'
        data,names=c.split_names(self.build())
        env=dict(os.environ,RTA_DISC_SPEC='1',RTA_CONTENT_HASH=c.gameplay_hash(self.build()),
                 RTA_CONTENT_V1=data.decode(),RTA_ITEM_NAMES=names,PS2_NO_LOG_COPY='1')
        with tempfile.TemporaryDirectory(dir=ENGINE/'build') as build:
            subprocess.run(['dotnet','build','--no-restore','-c','Release','Tests/RoomTests','-o',build],
                           cwd=ENGINE.parent,check=True,timeout=120)
            for flags in ([[],['--eu-host','--eu-guest','--con-eu']] if con_rooms else [['--eu-guest'],['--eu-host']]):
                with self.subTest(flags=flags):
                    mode=['--native-con','--con-smoke'] if con_rooms else []
                    subprocess.run(['dotnet',str(Path(build)/'RoomTests.dll'),'--game','--party-pair',
                                    '--launcher-defaults',*mode,*flags],env=env,cwd=ENGINE.parent,check=True,timeout=480)

    @unittest.skipUnless(rooms,"Use --rooms with both installed editions")
    def test_room_casts(self):
        self.room_casts(False)

    @unittest.skipUnless(rooms,"Use --rooms with both installed editions")
    def test_room_companions(self):
        self.room_casts(True)

    def room_casts(self,summons):
        self.skill.update(tree=['warrior','cleric','shadowKnight','ranger','wizard','berserker','shaman'],element='cold',particle='frost',icon=58,sound='frost',status='freeze')
        for i in range(103,116):
            self.nova['skills'].append(dict(self.skill,tree='ranger',slot=i,id='nova.extra'+str(i)))
        self.skill['effects']=[effect('damageReduction','partyAura',10),effect('burn','waveHit',2)]
        if summons:
            self.skill.clear()
            self.skill.update(json.loads(self.sources['nova'])['skills'][0],template='native',tree=list(c.trees.CLASS_IDS),native=11,
                              mana=1,companions=[dict(p,seconds=1,count=1) for p in GROUP],
                              rankDescription='{count} {creature}, {count2} {creature2}.',
                              progression=dict(level=dict(mode='linear',base=4,growth=2,cap=40),
                                               damage=dict(mode='fixed',base=125)))
        else:
            self.skill.update(shape='bolt',travel=dict(aim='straight',count=3,spread=75,castFx='gold',
                              flightFx='frost',hitFx='arcane',lingerFx='nature',lingerTicks=90))
            self.skill['rules']=[dict(event='onHit',action='explosion',origin='struckEnemy',amount=8,visual='embers',radius=5),
                dict(event='onCast',action='damagePercent',recipient='party',origin='caster',amount=5,duration=60,stacking='stack',stacks=2)]
            self.skill['progression']=dict(radius=dict(mode='linear',base=8,growth=1,cap=16),
                                           power=dict(mode='linear',base=35,growth=7,cap=90))
        self.nova['skillOverrides']={'2':[dict(index=0,base=22,growth100=300)]}
        data,names=c.split_names(self.build())
        env=dict(os.environ,RTA_DISC_SKILLS='1',RTA_DISC_SUMS='1',RTA_DISC_NOVA='1',
                 RTA_CONTENT_HASH=c.gameplay_hash(self.build()),RTA_CONTENT_V1=data.decode(),
                 RTA_ITEM_NAMES=names)
        pairs=[['--eu-host'],['--eu-guest']]
        command=['dotnet','run','--no-restore','-c','Release','--project','Tests/RoomTests','--']
        if con_rooms:
            pairs=[['--native-con'],['--native-con','--eu-host','--eu-guest','--con-eu']]
            if mixed_con_rooms:
                # Prepared US RTA/EU CON and EU RTA/US CON directories, respectively.
                for key in ('RTA_TEST_CON_HOST','RTA_TEST_CON_GUEST'):
                    self.assertTrue(os.getenv(key), key)
                pairs=[['--native-con','--con-eu-host','--eu-guest']]
            # Multiple regional suites can have a running apphost. Keep
            # the test binary private and reuse it for the second pair.
            build=self.enterContext(tempfile.TemporaryDirectory(dir=ENGINE/'build'))
            subprocess.run(['dotnet','build','--no-restore','-c','Release','Tests/RoomTests','-o',build],
                           cwd=ENGINE.parent,check=True,timeout=120)
            command=['dotnet',str(Path(build)/'RoomTests.dll')]
        for flags in pairs:
            with self.subTest(flags=flags):
                result=subprocess.run([*command,'--game','--party-pair','--launcher-defaults',*flags],
                        cwd=ENGINE.parent,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                        text=True,errors='replace',timeout=600)
                self.assertEqual(result.returncode,0,result.stdout[-3000:])
                if summons:
                    spawned=re.findall(r'\[P([12])\] \[pets\] spawned 102 seat ([01]) id (11|90) .*?active 1',result.stdout)
                    for peer in '12':
                        for seat in '01':
                            for creature in ('11','90'):
                                self.assertIn((peer,seat,creature),spawned,result.stdout[-1400:])
                casts=re.findall(r'\[P([12])\] \[skills\] cast 102 seat ([01]) tick (\d+) rank 1',result.stdout)
                for seat in '01':
                    timeline=[[int(t) for player,s,t in casts if player==p and s==seat] for p in '12']
                    self.assertEqual(*timeline)
                    self.assertGreaterEqual(len(timeline[0]),2)
                    self.assertTrue(all(b-a>=90 for a,b in zip(timeline[0],timeline[0][1:])))

    def test_action_catalogue(self):
        spells={n[0] for nodes in c.trees.TREES.values() for n in nodes if n[1]}
        self.assertEqual(set(c.NATIVE_SKILLS)|c.FIXED_SKILLS,spells)
        self.assertFalse(set(c.NATIVE_SKILLS)&c.FIXED_SKILLS)
        for native in c.NATIVE_SKILLS:
            self.skill.update(template='native',native=native,columns=[dict(index=0,base=25,growth100=250)])
            blob=self.build()
            self.assertEqual(blob,c.decode_pack(c.encode_pack(blob)))
        self.skill['native']=2
        with self.assertRaises(ValueError):self.build()

    def test_skill_lab(self):
        path=ENGINE.parent/'Tests/Fixtures/packs/skill-lab/manifest.json'
        for game in ('rta','rta-eu-101'):
            sources=dict(c.inputs(self.root,game,bundled=True))
            sources['skill_lab']=path.read_bytes()
            blob=c.compile_packs(sources.items())
            self.assertEqual(blob,c.decode_pack(c.encode_pack(blob)))
            pack=json.loads(sources['skill_lab'])
            self.assertFalse({'skillOverrides','skillBonuses'} & pack.keys())
            edits=pack['skillTrees']['warrior']
            self.assertEqual(edits['s103']['parent'],'n1')
            self.assertEqual(edits['n4']['parent'],'s103')

    def test_launcher_skill_cache(self):
        for section in ('Expansions','Official'):
            pack=self.root/section/'companions'
            pack.mkdir(parents=True)
            for pets in (None,[GROUP[0]],GROUP):
                skill=dict(self.skill,template='native',native=11,slot=103,id='companions.guard',tree='warrior')
                if pets:
                    skill['companions']=pets
                    skill['travel']=dict(origin='nearestEnemy',aimRange=12,castFx='nature')
                    skill['rankDescription']='Summon {count} level {level} {creature}.'
                    skill['progression']=dict(level=dict(mode='caster',offset=2,cap=60))
                manifest=dict(schema=1,id='companions',version=1,requires={'reborn':1},
                              definitions=[],labels={},skills=[skill])
                (pack/'manifest.json').write_text(json.dumps(manifest))
                progress=self.root.parent/'Progress'
                first=c.launch(self.root,'rta',progress,None,with_names=True)
                self.assertIn('companions.guard',first[1])
                self.assertIn('!11,0,0',first[1])
                self.assertEqual('^' in first[1],bool(pets))
                self.assertEqual(first[2],'official' if section=='Official' else 'modified')
                self.assertEqual(first,c.launch(self.root,'rta-eu-101',progress,None,with_names=True))
            (pack/'manifest.json').unlink()
        for invalid in (b'1|a!1',b'1|~a^1',b'1|~a!1^bad',b'1|~a!1^1^2',b'1|~a!'):
            with self.assertRaisesRegex(ValueError,'Invalid gameplay cache'):
                c.validate_gameplay(invalid)

    def test_companion_example(self):
        example=(ENGINE.parent/'Tests/Fixtures/packs/companions/manifest.json').read_bytes()
        blob=c.compile_packs({**self.sources,'companions':example}.items())
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.assertEqual(c.saved_items(c.split_names(blob)[0].decode())['skill:companions.grave_guard'],('103','10'))

    def test_creature_roster(self):
        hashes=set()
        for creature in (11,90,*range(101,137)):
            self.skill.update(template='native',native=90 if creature==90 else 11,
                              companions=[dict(GROUP[0],creature=creature)])
            blob=self.build()
            self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
            hashes.add(c.gameplay_hash(blob))
        self.assertEqual(len(hashes),38)

    def test_companions(self):
        self.skill.update(template='native',native=11,companions=GROUP)
        blob=self.build()
        self.assertEqual(c.decode_pack(c.encode_pack(blob)),blob)
        self.skill['companions']=[dict(GROUP[0],damage=175)]
        self.assertNotEqual(c.gameplay_hash(blob),c.gameplay_hash(self.build()))
        for invalid in [[],GROUP*2,[GROUP[1]],[GROUP[0]]*2,[dict(GROUP[0],limit=6),GROUP[1]],
                        *([dict(GROUP[0],**{k:v})] for k,v in [('creature',14),('count',3),('guard',91),
                            ('health',0),('scaling',3),('seconds',-1),('behavior',9),('formation',True)])]:
            self.skill['companions']=invalid
            with self.assertRaises(ValueError):self.build()
        self.skill.update(companions=GROUP,template='trait',effects=[effect()])
        del self.skill['native']
        with self.assertRaises(ValueError):self.build()

    def test_composites(self):
        for kind,(cap,events) in c.EFFECT_RULES.items():
            for event in events:
                self.skill['effects']=[effect(kind,c.EFFECT_EVENTS[event],1)]
                blob=self.build()
                self.assertEqual(blob,c.decode_pack(c.encode_pack(blob)))
        self.skill.update(template='trait',effects=[effect('damagePercent',below=30),effect('criticalChance'),effect('vulnerability')])
        before=self.build()
        self.nova['skillOverrides']={'2':[dict(index=0,base=25,growth100=300)]}
        self.nova['skillBonuses']={'1000':{'effects':[effect('heal','onCast')]}}
        with self.assertRaises(ValueError):self.build()
        self.nova['skillBonuses']={'1000':{'effects':[effect()]},'60':{'effects':[effect()]}}
        after=self.build()
        self.assertNotEqual(c.gameplay_hash(before),c.gameplay_hash(after))
        self.assertEqual(c.saved_items(c.split_names(before)[0].decode()),c.saved_items(c.split_names(after)[0].decode()))
        self.assertEqual(after,c.decode_pack(c.encode_pack(after)))
        for invalid in [[],[effect()]*9,[effect('bonusDamage','onCast')],[effect('guard')],[effect('freeze','waveHit',1)],
                        [effect('dodgeChance',amount=96)],[effect('criticalChance',growth=50)],[effect(below=0)]]:
            self.skill['effects']=invalid
            with self.assertRaises(ValueError):self.build()

    def test_templates(self):
        for i,t in enumerate(c.SKILL_TYPES[1:9],1):
            self.nova['skills'].append(dict(self.skill,id='nova.test'+str(i),slot=102+i,template=t))
        blob=self.build()
        self.assertEqual(blob,c.decode_pack(c.encode_pack(blob)))
        self.nova['skills'].reverse()
        self.assertEqual(blob,self.build())
        if not native:
            return
        next(s for s in self.nova['skills'] if s['slot']==103)['tree']='all'
        next(s for s in self.nova['skills'] if s['slot']==104)['tree']=['ranger','wizard']
        self.skill.update(element='cold',particle='frost',description='A cold wave',icon=58,
                          bonus=5,drain=20,status='freeze',duration=12,stacks=2,stacking='extend')
        self.nova['skills'].append(dict(self.skill,id='nova.echo',slot=111,template='native',native=11,
            columns=[dict(index=0,base=17,growth100=250)],effects=[effect('heal','onCast',5)],
            element='fire',particle='flame',bonus=0,drain=0,status='none',duration=90,stacks=1,stacking='refresh'))
        self.nova['skills'].append(dict(self.nova['skills'][-1],slot=112,id='nova.trait',template='trait',
            effects=[effect('damagePercent',below=75,amount=25),effect('damageReduction','partyAura',20),effect('burn','onDamage',4)]))
        del self.nova['skills'][-1]['native'],self.nova['skills'][-1]['columns']
        self.nova['skills'].append(dict(json.loads(self.sources['nova'])['skills'][0],slot=113,id='nova.pack',
                                        template='native',native=11,companions=GROUP,
                                        travel=dict(origin='forward',aimRange=8),
                                        rankDescription='{count} {creature} Lv {level}, {damage}% damage. Mana {mana}.',
                                        progression=dict(level=dict(mode='caster',offset=-16,cap=40),
                                            mana=dict(mode='linear',base=12,growth=2,cap=18),
                                            damage=dict(mode='table',values=list(range(125,135))),
                                            enchant=dict(mode='fixed',base=80))))
        self.nova['skillOverrides']={'2':[dict(index=0,base=33,growth100=200)]}
        self.nova['skillBonuses']={'60':{'effects':[effect(amount=15)]},'1000':{'effects':[effect(amount=5)]}}
        data,labels=c.split_names(self.build())
        env=dict(os.environ,RTA_CONTENT_V1=data.decode(),RTA_ITEM_NAMES=labels)
        self.nova=json.loads(self.sources['nova'])
        self.nova['skills'][0]['tree']='none'
        self.nova['skillTrees']={'warrior':{'n9':{'removed':True}}}
        parked,titles=c.split_names(self.build())
        del self.nova['skillTrees']
        jobs=list(c.trees.TREES)
        self.nova['skills']=[dict(self.nova['skills'][0],id='nova.audit'+str(n),slot=i+102,
            tree=jobs[i%7],native=n,template='native') for i,n in enumerate(sorted(c.NATIVE_SKILLS))]
        audit,names=c.split_names(self.build())
        self.nova=json.loads(self.sources['nova'])
        self.skill=self.nova['skills'][0]
        combat,combatNames=c.split_names(self.combat_fixture())
        cc=ENGINE/'tools/portable/llvm-mingw/bin/clang++.exe'
        with tempfile.TemporaryDirectory() as tmp:
            for game in ('rta','rta-eu-101'):
                target=Path(tmp)/'test.exe'
                subprocess.run([cc if cc.is_file() else 'c++','-std=c++20','-O2','-static',
                    '-I',ENGINE/'runtime/include','-I',ENGINE/'generated'/game,
                    Path(__file__).with_name('rta_specialization_menu.cpp'),'-o',target],check=True)
                subprocess.run([target],check=True,timeout=10)
                subprocess.run([cc if cc.is_file() else 'c++','-std=c++20','-O2','-static',
                    '-I',ENGINE/'runtime/include','-I',ENGINE/'generated'/game,
                    Path(__file__).with_suffix('.cpp'),'-o',target],check=True)
                subprocess.run([target],env=dict(env,RTA_RULE_TEST='1',RTA_CONTENT_V1=combat.decode(),
                    RTA_ITEM_NAMES=combatNames),check=True,timeout=10)
                subprocess.run([target],env=env,check=True,timeout=10)
                self.nova=self.specialization_pack()
                self.nova["specializationPoints"]={"30":2,"32":0,"35":3}
                spec,spec_names=c.split_names(self.build())
                subprocess.run([target],env=dict(env,RTA_SPEC_TEST='1',RTA_CONTENT_V1=spec.decode(),
                    RTA_ITEM_NAMES=spec_names),check=True,timeout=10)
                pack=self.starting_pack()
                pack["classes"].append(dict(id="spellblade.high",displayName="High",base="cleric",slot=217,weapon=15,shield=127))
                pack["skillTrees"]["spellblade.high"]={"s102":{}}
                classes,labels=self.class_pack(pack)
                subprocess.run([target],env=dict(env,RTA_CLASS_TEST='1',RTA_CONTENT_V1=classes.decode(),
                    RTA_ITEM_NAMES=labels),check=True,timeout=10)
                subprocess.run([target],env=dict(env,RTA_REMOVAL_TEST='1',RTA_CONTENT_V1=parked.decode(),
                    RTA_ITEM_NAMES=titles),check=True,timeout=10)
                ram=ENGINE/'games'/game/'explore_ram.bin'
                if ram.is_file():
                    subprocess.run([target],check=True,timeout=10,env=dict(env,RTA_ACTION_AUDIT=str(ram),
                        RTA_CONTENT_V1=combat.decode(),RTA_ITEM_NAMES=combatNames))
                    subprocess.run([target],check=True,timeout=10,env=dict(env,RTA_ACTION_AUDIT=str(ram),
                        RTA_CONTENT_V1=audit.decode(),RTA_ITEM_NAMES=names))


if __name__=='__main__':
    unittest.main()
