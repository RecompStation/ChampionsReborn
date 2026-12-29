"""Portable framework tests with no player data or ISO dependency."""
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'engine/tests'))
sys.path.insert(0, str(ROOT/'engine/scripts'))
import rta_content as content
import rta_saves as saves


class Framework(unittest.TestCase):
    def test_empty_pack_directories(self):
        expected=list(content.inputs(self.root,'rta'))
        for section in ('Official','Expansions'):
            folder=self.root/section/'customskills'
            folder.mkdir(parents=True)
            for bundled in (False,True):
                self.assertEqual(list(content.inputs(self.root,'rta',bundled=bundled)),expected)
            (folder/'notes.txt').write_text('preserve')
            with self.assertRaisesRegex(ValueError,'Missing manifest.json.*customskills'):
                list(content.inputs(self.root,'rta'))
            (folder/'notes.txt').unlink()
        self.manifest.unlink()
        with self.assertRaisesRegex(ValueError,'Missing manifest.json.*Reborn'):
            list(content.inputs(self.root,'rta'))

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name)
        self.progress = self.path/'Reborn/Progress'
        self.root = self.path/'Content'
        for pack in ('Base','Reborn'):
            shutil.copytree(ROOT/'Content'/pack if pack=='Base' else ROOT/'Tests/Fixtures'/pack, self.root/pack)
        self.manifest = self.root/'Reborn/manifest.json'
        self.pack = json.loads(self.manifest.read_bytes())
        # Pin legacy migration tests to the published merchant fingerprint.
        for item in self.pack['definitions']:
            if item['id']=='reborn.emberfang':
                item['rarity']='rare'
        self.manifest.write_text(json.dumps(self.pack))
        self.rule = dict(id='reborn.test',event='pickup',stat='gold',add=3,basisPoints=500)
        self.pack.pop('merchants',None)
        self.pack['definitions'] = [self.rule]
        self.enter_env = patch.dict(os.environ, RTA_CONTENT_HASH='')
        self.enter_env.start()
        self.addCleanup(self.enter_env.stop)

    def compile(self, game='rta'):
        self.manifest.write_text(json.dumps(self.pack))
        return content.prepare(self.root,game,self.progress)

    def test_regions_cache_and_cosmetics(self):
        digest, blob = self.compile()
        self.assertEqual(blob, '1|reborn.test,3,500')
        target = self.progress.parent/'ContentCache'/(digest+'.bin')
        stamp = target.stat().st_mtime_ns
        self.pack['labels'] = {'reborn.test':{'en':'Gold','fr':'Or'}}
        self.assertEqual(self.compile('rta-eu-101'), (digest,blob))
        self.assertEqual(target.stat().st_mtime_ns, stamp)
        target.write_bytes(b'bad')
        self.compile()
        self.assertEqual(target.read_bytes(),blob.encode())
        self.rule['add'] += 1
        self.assertNotEqual(self.compile()[0],digest)
        with self.assertRaises(ValueError):
            self.compile('unknown')

    def test_weapons(self):
        source = json.loads(self.manifest.read_bytes())
        self.pack = source
        digest, blob = self.compile()
        self.assertIn('reborn.emberfang,15,2,3000,2500,8,21,2,5',blob)
        self.assertEqual(len(blob.split('|')[2].split(';')),6)
        source['definitions'].reverse()
        self.assertEqual(self.compile('rta-eu-101'),(digest,blob))
        self.assertEqual(content.decode_pack(content.encode_pack(blob.encode())),blob.encode())
        old = content.hashlib.sha256(b'1|').hexdigest()
        with patch.dict(os.environ,RTA_CONTENT_HASH=old):
            generation = saves.publish(self.progress,[])
        with patch.dict(os.environ,RTA_CONTENT_HASH=digest):
            saves.load(self.progress)
            saves.publish(self.progress,[])
        content.validate(self.progress/generation,old)
        item = source['definitions'][0]
        for bad in [dict(base='arrows'),dict(rarity='unknown'),dict(shopBP=True),
                    dict(max=51),dict(min=0),dict(element='unknown'),dict(damage=-1)]:
            source['definitions'][0] = dict(item,**bad)
            with self.assertRaises(ValueError):
                self.compile()
        source['definitions'][0] = item
        for changes in [{},dict(damage=2,lootBP=10000)]:
            source['definitions'].append(dict(item,id='reborn.other',**changes))
            with self.assertRaises(ValueError):
                self.compile()
            source['definitions'].pop()

    def test_price(self):
        self.pack = json.loads(self.manifest.read_bytes())
        original,blob = self.compile()
        weapon = self.pack['definitions'][0]
        for price in (0,1,123,9999999):
            weapon['price'] = price
            digest,data = self.compile()
            self.assertNotEqual(original,digest)
            self.assertEqual(self.compile('rta-eu-101'),(digest,data))
            self.assertEqual(content.decode_pack(content.encode_pack(data.encode())),data.encode())
        for bad in (-1,10000000,None,True,'0',1.5):
            weapon['price'] = bad
            with self.assertRaises(ValueError):
                self.compile()
        del weapon['price']
        self.assertEqual(self.compile(),(original,blob))

    def test_merchants(self):
        self.pack = json.loads(self.manifest.read_bytes())
        digest,blob = self.compile()
        old = blob.rsplit('|',1)[0].encode()
        self.assertEqual(content.decode_pack(content.encode_pack(old)),old)
        with patch.dict(os.environ,RTA_CONTENT_HASH=content.hashlib.sha256(old).hexdigest()):
            saves.publish(self.progress,[])
        with patch.dict(os.environ,RTA_CONTENT_HASH=digest):
            saves.load(self.progress)
        data = content.encode_pack(blob.encode())[:-32]
        broken = data[:-1]+b'\x05'
        with self.assertRaises(ValueError):
            content.decode_pack(broken+content.hashlib.sha256(broken).digest())
        first = dict(item='reborn.emberfang',chance=100,quantity=1)
        second = dict(item='reborn.briar',chance=25,quantity=2)
        self.pack['merchants'] = dict(hub=[first,second],hub2=[second])
        self.progress = self.path/'Modified/Progress'
        combined = self.compile()
        self.assertNotEqual(combined[0],digest)
        self.pack['merchants']['hub'].reverse()
        self.assertEqual(self.compile('rta-eu-101'),combined)
        for bad in [dict(chance=True),dict(chance=101),dict(chance=0),dict(quantity=0),
                    dict(quantity=3),dict(item='reborn.unknown'),dict(item='reborn.briar')]:
            self.pack['merchants'] = dict(hub=[dict(first,**bad),second])
            with self.assertRaises(ValueError):
                self.compile()
        self.pack['merchants'] = dict(unknown=[first])
        with self.assertRaises(ValueError):
            self.compile()

    def test_combined_pack_and_binary_limits(self):
        source = json.loads(self.manifest.read_bytes())
        source['definitions'].append(self.rule)
        self.pack = source
        digest,blob = self.compile()
        self.assertTrue(blob.startswith('1|reborn.test,3,500|reborn.briar,'))
        packed = content.encode_pack(blob.encode())
        self.assertEqual(content.decode_pack(packed),blob.encode())
        # A recomputed trailer cannot make an invalid affix or truncated row valid.
        data = packed[:-32]
        for broken in (data[:-1],data+b'x',data.replace(b'reborn.briar',b'reborn..riar')):
            with self.assertRaises(ValueError):
                content.decode_pack(broken+content.hashlib.sha256(broken).digest())
        binary = self.path/'old-runner'
        binary.write_bytes(b'RTA_CONTENT_V1')
        with self.assertRaisesRegex(ValueError,'Rebuild'):
            content.prepare(self.root,'rta',self.progress,binary)

    def test_local_catalogues(self):
        import struct
        from rta_items import catalogue_image
        tables=[]
        for disc,base in [('rta/disc/SLUS_209.73',0x3f7650),('rta-eu-101/disc/SLES_530.39',0x3f8f50)]:
            path=ROOT/'engine/games'/disc
            if not path.exists():
                self.skipTest('Requires local builds of both supported discs')
            data,position=catalogue_image(path)
            keys=[]
            for i in range(607):
                if content.family(i):
                    self.assertEqual(data[position(base+i*64+29)],content.inventory_bag(i))
                    self.assertEqual(struct.unpack_from('<H',data,position(base+i*64+12))[0],
                                     40 if 61<=i<=68 else content.stack_size(i))
                address=struct.unpack_from('<I',data,position(base+i*64))[0]
                p=position(address)
                keys.append(data[p:p+128].split(bytes(1))[0])
            for i,key in enumerate(content.BASES):
                if key is not None:
                    self.assertEqual(keys[i],key.encode())
            tables.append(keys)
        self.assertEqual(*tables)

    def test_extra_armor(self):
        indices=[*range(450,470),*range(529,549)]
        self.pack['definitions']=[dict(id=f'reborn.gear_{i}',base=content.BASES[i],
            type='armor',rarity='rare',effects=dict(health=5),lootBP=100,shopBP=100) for i in indices]
        _,blob=self.compile()
        self.assertEqual([int(row.split(',')[1]) for row in blob.split('|')[2].split(';')],indices)
        self.assertEqual(content.decode_pack(content.encode_pack(blob.encode())),blob.encode())
        with self.assertRaisesRegex(ValueError,'Too many extra items'):
            content.merchant_rows([(0,0,100,3),(0,1,100,2)],{'a':[175],'b':[529]})
        for index in range(563,606):
            self.assertIsNone(content.family(index))

    def test_palette_and_common(self):
        item=dict(id='reborn.blade',type='weapon',base='shortsword',rarity='common',
                  displayName='Plain Blade',lootBP=100,shopBP=0)
        for attrs in [dict(effects=dict(strength=2)),dict(damage=2,element='fire',min=1,max=2)]:
            self.pack['definitions']=[dict(item,**attrs)]
            self.pack.pop('rarityColors',None)
            digest,plain=self.compile()
            self.assertEqual(plain.split(',')[2],'7')
            self.pack['rarityColors']={'common':'#00aaff','unique':'#FFFFFF'}
            self.assertEqual(self.compile('rta-eu-101'),(digest,plain))
            blob=content.compile_packs(content.inputs(self.root,'rta'))
            self.assertEqual(content.decode_pack(content.encode_pack(blob)),blob)
            self.assertEqual(content.split_names(blob),(plain.encode(),'Plain Blade'.encode().hex()+'#00AAFF'))
            self.assertEqual(content.gameplay_hash(blob),digest)
        for bad in [None, [], {'other':'#123456'}, {'rare':4}, {'common':'#xyzxyz'}, {'rare':'#FFFF'}]:
            self.pack['rarityColors']=bad
            with self.assertRaises(ValueError):
                self.compile()

    def test_weapon_stats_and_element(self):
        weapon=dict(id='reborn.blade',type='weapon',base='shortsword',rarity='rare',
                    lootBP=0,shopBP=0,effects=dict(strength=3,damage=8),requirements=dict(level=4))
        self.pack['definitions']=[weapon]
        self.pack['merchants']=dict(hub=[dict(item='reborn.blade',chance=100,quantity=1)])
        plain=self.compile()[1]
        for name,code in content.ELEMENTS.items():
            self.pack['definitions']=[dict(weapon,element=name,min=2,max=5)]
            mixed=self.compile()[1]
            self.assertEqual(mixed.split('|')[2],plain.split('|')[2]+f',{code},2,5')
            self.assertEqual(content.decode_pack(content.encode_pack(mixed.encode())),mixed.encode())
        for bad in [dict(min=0),dict(max=1),dict(max=51),dict(min=True),dict(element='none'),
                    dict(type='shield',base='shield1'),dict(requirements=dict(level=1,strength=2))]:
            self.pack['definitions']=[{**weapon,'element':'fire','min':2,'max':5,**bad}]
            with self.assertRaises(ValueError):
                self.compile()

    def test_armor_classes(self):
        item=dict(id='reborn.mail',type='armor',base='chainmail1',rarity='rare',
                  lootBP=100,shopBP=0,requirements={'level':10})
        self.pack['definitions']=[item]
        legacy=self.compile()[1]
        for mask in (1,17,64,127):
            item['classMask']=mask
            blob=self.compile()[1]
            self.assertEqual(blob.split('|')[2],legacy.split('|')[2]+','+str(mask))
            self.assertEqual(content.decode_pack(content.encode_pack(blob.encode())),blob.encode())
        for mask in (0,128,-1,True,'1',None):
            item['classMask']=mask
            with self.assertRaises(ValueError):
                self.compile()
        item['classMask']=1
        item['requirements']['class']=3
        with self.assertRaises(ValueError):
            self.compile()
        del item['requirements']['class']
        item.update(type='jewelry',base='ring')
        with self.assertRaises(ValueError):
            self.compile()

    def test_named_gear(self):
        item=dict(id='reborn.blade',type='weapon',base='shortsword',rarity='rare',
                  lootBP=0,shopBP=0,classMask=17,element='cold',min=1,max=3,effects=dict(strength=4))
        self.pack['definitions']=[item]
        self.pack['merchants']=dict(hub=[dict(item=item['id'],chance=100,quantity=1)])
        plain=self.compile()[1]
        for title in ("Knight's Watch, Mk II","Ice | Fire; II","a"*40):
            item['displayName']=title
            self.assertEqual(self.compile()[1],plain)
            blob=content.compile_packs(content.inputs(self.root,'rta')).decode()
            self.assertEqual(blob,plain.replace(item['id'],item['id']+'.'+title.encode().hex()))
            self.assertEqual(content.decode_pack(content.encode_pack(blob.encode())),blob.encode())
        for invalid in ('','abc\n','a'*41,True,'  '):
            item['displayName']=invalid
            with self.assertRaises(ValueError):
                self.compile()

    def test_display_name_reuses_progress(self):
        item=dict(id='reborn.sword',type='weapon',base='shortsword',rarity='rare',
                  classMask=127,lootBP=0,shopBP=0,effects=dict(strength=4))
        self.pack['definitions']=[item,dict(item,id='reborn.axe')]
        self.pack['merchants']=dict(hub=[dict(item=item['id'],chance=100,quantity=1)])
        digest,payload=self.compile()
        with patch.dict(os.environ,RTA_CONTENT_HASH=digest):
            generation=saves.publish(self.progress,[])
        def launch(game='rta'):
            return content.launch(self.root,game,self.progress,None,digest,with_names=True)
        for title in ("The First Sword","The Second Sword",None):
            if title:
                item['displayName']=title
            else:
                del item['displayName']
            self.manifest.write_text(json.dumps(self.pack))
            names='-,'+title.encode().hex() if title else ''
            expected=(digest,payload,'official',names)
            self.assertEqual(launch(),expected)
            self.assertEqual(launch('rta-eu-101'),expected)  # warm cache
            reference,pack,_=content.distribution(self.root)
            self.assertEqual(reference,digest)
            (self.root/'Reborn.pak').write_bytes(pack)
            with patch.object(content,'RELEASE_HASH',digest):
                self.assertEqual(launch(),expected)
            self.assertEqual((self.progress/'current').read_text(),generation)
        item['classMask']=17
        self.manifest.write_text(json.dumps(self.pack))
        changed,_,status,_=launch()
        self.assertNotEqual(changed,digest)
        self.assertEqual(status,'modified')
        modified=self.progress.parent/'Modified'/changed/'Progress'
        with patch.dict(os.environ,RTA_CONTENT_HASH=changed):
            saved=saves.publish(modified,[])
        item['displayName']="New Blade"
        self.manifest.write_text(json.dumps(self.pack))
        self.assertEqual(launch()[0],changed)
        self.assertEqual((modified/'current').read_text(),saved)
        item['effects']=dict(strength=5)
        self.manifest.write_text(json.dumps(self.pack))
        self.assertNotEqual(launch()[0],changed)

    def test_enhancements(self):
        for indices in (range(330,414),range(470,529)):
            self.pack['definitions']=[dict(id=f'reborn.gem_{i}',base=content.BASES[i],
                type='enhancement',rarity='rare',price=150,lootBP=100,shopBP=100) for i in indices]
            self.pack['merchants']=dict(hub=[dict(item=f'reborn.gem_{indices[0]}',chance=100,quantity=1)])
            _,blob=self.compile()
            self.assertEqual([int(row.split(',')[1]) for row in blob.split('|')[2].split(';')],list(indices))
            self.assertEqual(content.decode_pack(content.encode_pack(blob.encode())),blob.encode())
        original=self.pack['definitions'][0]
        for key,value in [('effects',dict(health=5)),('requirements',dict(level=3)),('rarity','set')]:
            self.pack['definitions'][0]={**original,key:value}
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.compile()

    def test_projectiles(self):
        indices=[10,*range(122,127),*range(414,434),606]
        self.pack['definitions']=[dict(id=f'reborn.gear_{i}',base=content.BASES[i],
            type=content.family(i),rarity='rare',requirements=dict(level=1),
            lootBP=100,shopBP=100) for i in indices]
        offers=[dict(item=f'reborn.gear_{i}',chance=100,quantity=1) for i in (10,122,414,606)]
        self.pack['merchants']=dict(hub=offers)
        _,blob=self.compile()
        pack=content.encode_pack(blob.encode())
        self.assertEqual(pack[4],6)
        self.assertEqual(content.decode_pack(pack),blob.encode())
        self.assertIn(',100,1,20;',blob)
        self.assertIn(',100,1,40;',blob)
        offers[0]['stackSize']=7
        self.assertIn(',100,1,7;',self.compile()[1])
        for i,n in [(0,0),(0,21),(0,True),(1,2),(2,41),(3,2)]:
            offers[i]['stackSize']=n
            with self.assertRaises(ValueError):
                self.compile()
            del offers[i]['stackSize']

    def test_extra_weapons_and_shields(self):
        indices=[*range(434,450),*range(549,563)]
        self.pack['definitions']=[dict(id=f'reborn.gear_{i}',base=content.BASES[i],
            type='shield' if i<549 else 'weapon',rarity='rare',effects=dict(health=5),
            lootBP=100,shopBP=100) for i in indices]
        _,blob=self.compile()
        self.assertEqual([int(row.split(',')[1]) for row in blob.split('|')[2].split(';')],indices)
        self.assertEqual(content.decode_pack(content.encode_pack(blob.encode())),blob.encode())
        for i in range(549,563):
            self.pack['definitions']=[dict(id='reborn.blade',base=content.BASES[i],type='weapon',
                rarity='rare',damage=1,element='fire',min=1,max=2,lootBP=100,shopBP=0)]
            _,blob=self.compile()
            encoded=content.encode_pack(blob.encode())
            self.assertEqual(encoded[4],5)
            self.assertEqual(content.decode_pack(encoded),blob.encode())
        content.merchant_rows([(0,0,100,4),(0,1,100,4)],{'a':[434],'b':[549]})

    def test_item_capacity(self):
        self.pack['definitions'] = [dict(id=f'reborn.row_{i}',type='weapon',base='spear',
            rarity='legendary',lootBP=50,shopBP=50,effects=dict(damage=10)) for i in range(96)]
        _,blob = self.compile()
        self.assertEqual(content.decode_pack(content.encode_pack(blob.encode())),blob.encode())
        self.pack['definitions'].append(dict(self.pack['definitions'][0],id='reborn.overflow'))
        with self.assertRaises(ValueError):
            self.compile()

    def test_set_names_and_thresholds(self):
        demo = json.loads((ROOT/'Tests/Fixtures/packs/vanguard/manifest.json').read_bytes())
        folder = self.root/'Expansions/vanguard'
        folder.mkdir(parents=True)
        def build():
            (folder/'manifest.json').write_text(json.dumps(demo))
            return content.compile_packs(content.inputs(self.root,'rta'))
        group=demo['sets']['vanguard.warden']
        old=build()
        self.assertIn('Warden'.encode().hex(),content.split_names(old)[1])
        group['displayName']="Warden's Oath"
        named=build()
        self.assertNotEqual(old,named)
        self.assertEqual(content.gameplay_hash(old),content.gameplay_hash(named))
        member=next(i for i in demo['definitions'] if i.get('set')=='vanguard.warden')
        member['displayName']="New Name"
        group['additionalBonuses']=[dict(pieces=3,stat='strength',amount=8),
                                    dict(pieces=2,stat='dexterity',amount=2)]
        multi=build()
        self.assertNotEqual(content.gameplay_hash(old),content.gameplay_hash(multi))
        self.assertEqual(content.decode_pack(content.encode_pack(multi)),multi)
        group['additionalBonuses'].reverse()
        self.assertEqual(multi,build())
        weapon=demo['definitions'][0]
        weapon.update(set='vanguard.warden',element='fire',min=2,max=4,classMask=3)
        del weapon['requirements']['strength']
        combined=build()
        self.assertEqual(content.decode_pack(content.encode_pack(combined)),combined)
        self.assertIn(b',21,2,4,3,2,10,6,3,7,8',combined)
        del weapon['set']
        for change in [dict(displayName=' '),dict(displayName='a'*41),
                       dict(additionalBonuses=[dict(pieces=2,stat='stamina',amount=2)]),
                       dict(additionalBonuses=[dict(pieces=4,stat='strength',amount=2)]),
                       dict(additionalBonuses=[dict(pieces=3,stat='strength',amount=True)])]:
            demo['sets']['vanguard.warden']=dict(group,**change)
            with self.assertRaises(ValueError):
                build()

    def test_vanguard(self):
        demo = json.loads((ROOT/'Tests/Fixtures/packs/vanguard/manifest.json').read_bytes())
        folder = self.root/'Expansions/vanguard'
        folder.mkdir(parents=True)
        def build(game='rta'):
            (folder/'manifest.json').write_text(json.dumps(demo))
            return content.compile_packs(content.inputs(self.root,game))
        data = build()
        self.assertEqual(data,build('rta-eu-101'))
        self.assertEqual(len(data.split(b'|')[2].split(b';')),13)
        encoded = content.encode_pack(data)
        self.assertEqual(encoded[4],5)
        self.assertEqual(content.decode_pack(encoded),data)
        for n in range(len(encoded)-32):
            prefix = encoded[:n]
            # Truncation on a complete offer boundary can still be a valid pack.
            if n>=len(encoded)-32-8*4 and (len(encoded)-32-n)%4==0:
                continue
            with self.assertRaises(ValueError):
                content.decode_pack(prefix+content.hashlib.sha256(prefix).digest())
        demo['definitions'].reverse()
        self.assertEqual(build(),data)
        boots = demo['definitions'][0]
        for bad in [dict(base='ring'),dict(effects={'damage':51}),dict(requirements={'class':7}),
                    dict(requirements={'class':False}),dict(lootAreas=['hub','hub']),
                    dict(set='vanguard.missing'),dict(effects={'health':1,'mana':1,'armor':1,'damage':1})]:
            demo['definitions'][0] = dict(boots,**bad)
            with self.assertRaises(ValueError):
                build()
        demo['definitions'][0] = dict(boots,requirements={'class':0})
        self.assertIn(b',19,1,65535,0',build())
        demo['sets']['vanguard.warden']['pieces']=4
        with self.assertRaises(ValueError):
            build()

    def test_no_disc_retranslation(self):
        import rta_build
        self.assertFalse(rta_build.translation_changed({'scripts/rta_content.py'}))
        self.assertTrue(rta_build.translation_changed({'scripts/rta_simulation.py'}))

    def test_cached_launch(self):
        first = self.compile()
        with patch.object(content,'compile_packs',side_effect=AssertionError):
            self.assertEqual(first,self.compile())
        cache = self.progress.parent/'ContentCache'
        (cache/'current').write_bytes(b'x'*129)
        self.assertEqual(first,self.compile())

    def test_expansions_and_hooks(self):
        import rta_simulation
        profiles = json.loads((ROOT/'engine/profiles.json').read_bytes())
        hooks = {p['game']:p['hooks'] for p in profiles}
        self.assertEqual(hooks['rta']['goldPickup'],content.GAMES['rta'])
        self.assertEqual(rta_simulation.EVENTS[content.GAMES['rta-eu-101']], 'goldPickup')
        expansion = self.root/'Expansions'/'trial'
        expansion.mkdir(parents=True)
        manifest = dict(self.pack,id='trial',requires={'reborn':1},
                        definitions=[dict(self.rule,id='trial.bonus')])
        (expansion/'manifest.json').write_text(json.dumps(manifest))
        self.assertIn('trial.bonus',self.compile()[1])
        self.pack['requires'] = {'trial':1}
        with self.assertRaises(ValueError):
            self.compile()

    def test_pack_repair(self):
        digest, pack, source = content.distribution(self.root)
        loader = {"__name__":"packaged"}
        exec(compile(source, "rta_content.py", "exec"), loader)
        repair = loader["repair"]
        target = self.root/"Reborn.pak"
        self.assertIn("repaired", repair(self.root, digest))
        self.assertEqual(target.read_bytes(), pack)
        self.assertIn("already", repair(self.root))
        self.assertFalse((self.path/"Content Backups").exists())
        for old in (b"corrupt", content.encode_pack(b"1|trial.other,1,0")):
            target.write_bytes(old)
            with self.assertRaises(ValueError):
                repair(self.root, "0"*64)
            self.assertEqual(target.read_bytes(), old)
            repair(self.root, digest)
            self.assertIn(old, [p.read_bytes() for p in (self.path/"Content Backups").glob("*/Reborn.pak")])
            for game in content.GAMES:
                self.assertEqual(loader["launch"](self.root,game,self.progress,None)[2],"official")
        loader["REPAIR_PACK"] = content.encode_pack(b"1|trial.other,1,0")
        with self.assertRaises(ValueError):
            repair(self.root)
        self.assertEqual(target.read_bytes(), pack)

    def test_editor_sample_switches(self):
        import runpy
        compiler = runpy.run_path(str(ROOT/'ContentEditor/compiler.py'))
        root = self.path/'sandbox'
        shutil.copytree(ROOT/'Tests/Fixtures/packs', root/'Expansions/_samples')
        for name in ('Base', 'Reborn'):
            shutil.copytree(ROOT/'Content'/name, root/name)
        def switch(key, enabled):
            compiler['toggle_sample'](dict(id=key, enable=enabled), root)
        baseline = list(content.inputs(root, 'rta'))
        rows = list(compiler['samples'](root))
        self.assertNotIn('reborn', [row['id'] for row in rows])
        def preview(key):
            return next(row for row in compiler['test_packs'](root)['rows'] if row['id']==key)
        self.assertIn('requires nova',preview('spellbook')['blocked'])
        self.assertFalse(compiler['test_packs'](root)['modified'])
        self.assertEqual(baseline,list(content.inputs(root,'rta')))
        switch('nova', True)
        self.assertTrue(compiler['test_packs'](root)['modified'])
        for row in rows:
            key = row['id']
            if key == 'nova':
                continue
            switch(key, True)
            self.assertIn(key, dict(content.inputs(root, 'rta-eu-101')))
            self.assertEqual(baseline, list(content.inputs(root, 'rta', bundled=True)))
            if key == 'spellbook':
                self.assertIn('requires nova',preview('nova')['blocked'])
                self.assertIn('already used by spellbook',preview('companions')['blocked'])
                with self.assertRaises(ValueError):
                    switch('nova', False)
                with self.assertRaises(ValueError):
                    switch('companions', True)
                self.assertFalse((root/'Expansions/companions/manifest.json').exists())
            switch(key, False)
        active = root/'Expansions/nova'
        (active/'draft.txt').write_bytes(b'edited')
        switch('nova', False)
        self.assertEqual(baseline, list(content.inputs(root, 'rta')))
        switch('nova', True)
        self.assertEqual((active/'draft.txt').read_bytes(), b'edited')
        self.assertFalse((root/'Expansions/_samples/nova/draft.txt').exists())
        # Directly installed drafts can be parked and restored without a sample.
        (root/'Expansions/_samples/nova').rename(self.path/'detached')
        switch('nova', False)
        self.assertTrue(preview('nova')['saved'])
        switch('nova', True)
        self.assertEqual((active/'draft.txt').read_bytes(), b'edited')
        with self.assertRaises(ValueError):
            switch('../Reborn', False)

    def test_checkout_repair(self):
        sample = self.root/"Expansions/_samples/draft/manifest.json"
        sample.parent.mkdir(parents=True)
        sample.write_bytes(b"unfinished draft")
        self.assertEqual(list(content.inputs(self.root,"rta")), list(content.inputs(self.root,"rta",bundled=True)))
        rows = list(content.inputs(self.root, "rta", bundled=True))
        digest = content.distribution(self.root)[0]
        self.manifest.write_bytes(b"edited")
        extra = self.root/"Expansions"/"trial"
        extra.mkdir(parents=True)
        (extra/"manifest.json").write_bytes(b"test")
        with patch.object(content, "committed_manifests", return_value=rows):
            with patch.object(Path, "rename", side_effect=OSError("locked")):
                with self.assertRaises(OSError):
                    content.repair(self.root, digest)
            self.assertEqual(self.manifest.read_bytes(), b"edited")
            self.assertTrue(extra.exists())
            content.repair(self.root, digest)
            self.assertFalse(extra.exists())
            self.assertEqual(sample.read_bytes(), b"unfinished draft")
            self.assertEqual(list(content.inputs(self.root,"rta")), rows)
            self.assertIn("already", content.repair(self.root, digest))
            backup = next((self.path/"Content Backups").glob("*/Expansions/trial/manifest.json"))
            self.assertEqual(backup.read_bytes(), b"test")
            self.assertFalse(self.progress.exists())

    def test_official_promotion_and_repair(self):
        import runpy
        validate=runpy.run_path(str(ROOT/'ContentEditor/compiler.py'))['validate']
        base=content.distribution(self.root)[0]
        trial=self.root/'Expansions/vanguard'
        trial.mkdir(parents=True)
        data=(ROOT/'Tests/Fixtures/packs/vanguard/manifest.json').read_bytes()
        (trial/'manifest.json').write_bytes(data)
        self.assertEqual(content.launch(self.root,'rta',self.progress,None)[2],'modified')
        self.assertEqual(content.distribution(self.root)[0],base)
        self.assertTrue(validate(data,'promote',self.root)['compatible'])
        official=self.root/'Official/vanguard'
        official.parent.mkdir()
        trial.rename(official)
        digest,pack,loader=content.distribution(self.root)
        self.assertNotEqual(digest,base)
        self.assertIn(b'vanguard.wardens_coat',content.decode_pack(pack))
        for game in content.GAMES:
            self.assertEqual(content.launch(self.root,game,self.progress,None)[::2],(digest,'official'))
        self.assertTrue(validate(data,'demote',self.root)['compatible'])
        extra=self.root/'Expansions/dependent'
        extra.mkdir()
        dependency=json.dumps(dict(schema=1,id='dependent',version=1,requires={'vanguard':1},
                                   labels={},definitions=[])).encode()
        (extra/'manifest.json').write_bytes(dependency)
        extra.rename(self.root/'Official/dependent')
        with self.assertRaisesRegex(ValueError,'requires vanguard'):
            validate(data,'demote',self.root)
        (self.root/'Official/dependent').rename(extra)
        rows=list(content.inputs(self.root,'rta',bundled=True))
        official.rename(trial)
        with self.assertRaisesRegex(ValueError,'requires vanguard'):
            validate(dependency,'promote',self.root)
        with patch.object(content,'committed_manifests',return_value=rows):
            content.repair(self.root,digest)
        self.assertEqual((official/'manifest.json').read_bytes(),data)
        self.assertFalse(trial.exists())
        self.assertEqual(content.distribution(self.root)[1],pack)

    def test_shared_skill_save_upgrade(self):
        target=self.root/'Official/nova'
        shutil.copytree(ROOT/'Tests/Fixtures/packs/nova',target)
        path=target/'manifest.json'
        before=content.distribution(self.root)[0]
        content.record_release(self.root,before)
        # A learned Wizard skill and its shortcut must survive an additive change.
        import struct
        hero=bytearray(0x4c30)
        struct.pack_into('<I',hero,80,4)
        struct.pack_into('<HHH',hero,0x4b08,102,3,65535)
        struct.pack_into('<H',hero,0x4460,102)
        with patch.dict(os.environ,RTA_CONTENT_HASH=before):
            generation=saves.publish(self.progress,[('folder','/RTA'),('file','/RTA/data',bytes(hero))])
        pack=json.loads(path.read_bytes())
        pack['skills'][0]['tree']=['wizard','warrior']
        path.write_text(json.dumps(pack))
        after,blob,script=content.distribution(self.root)
        self.assertNotEqual(before,after)
        loader={'__name__':'packaged'}
        exec(compile(script,'rta_content.py','exec'),loader)
        self.assertIn(before,loader['SAVE_UPGRADES'])
        (self.root/'Reborn.pak').write_bytes(blob)
        for game in ('rta','rta-eu-101'):
            self.assertEqual(loader['launch'](self.root,game,self.progress,None)[0],after)
        self.assertEqual((self.progress/generation/'001.sav').read_bytes(),bytes(hero))
        pack['skills'][0]['tree']='warrior'
        path.write_text(json.dumps(pack))
        removed=content.compile_packs(content.inputs(self.root,'rta',bundled=True))
        self.assertIn(before,content.compatible_releases(self.root,removed))
        pack['skills'][0]['id']='nova.different'
        path.write_text(json.dumps(pack))
        changed=content.compile_packs(content.inputs(self.root,'rta',bundled=True))
        self.assertNotIn(before,content.compatible_releases(self.root,changed))

    def test_refund_previous_imported_passive(self):
        # Removing an imported Shaman passive must clear its reserved slot only
        # when the prior tree actually contained that ability.
        donor=next(i for i,row in content.trees.DONORS.items() if row[:2]==[512,0])
        self.pack['skillTrees']={'warrior':{'a'+str(donor):{'x':17,'y':900}}}
        self.manifest.write_text(json.dumps(self.pack))
        old,_,_=content.launch(self.root,'rta',self.progress,None)
        content.record_release(self.root,old)
        with patch.dict(os.environ,RTA_CONTENT_HASH=old):
            version=saves.publish(self.progress,[])
        del self.pack['skillTrees']
        self.manifest.write_text(json.dumps(self.pack))
        digest,game,_=content.launch(self.root,'rta',self.progress,None)
        self.assertEqual(saves.refund_plan(game,digest),{})
        self.assertEqual(saves.refund_plan(game,digest,self.progress/version)[0][1],{239+42})
        loader={'__name__':'packaged'}
        exec(compile(content.distribution(self.root)[2],'rta_content.py','exec'),loader)
        self.assertIn((0,donor),loader['OLD_DONORS'][old])

    def test_retired_official_content(self):
        import struct, types
        for pack in ('nova','vanguard'):
            shutil.copytree(ROOT/'Tests/Fixtures/packs'/pack,self.root/'Official'/pack)
        before,game,_=content.launch(self.root,'rta',self.progress,None)
        content.record_release(self.root,before)
        ids=content.saved_items(game)
        data=bytearray(0x4bc78)
        struct.pack_into('<HH',data,104,19504,1)
        data[0x31c]=1
        hero=memoryview(data)[0x32e:][:19504]
        hero[0]=65;hero[80]=4;hero[88]=10
        struct.pack_into('<HHH',hero,0x4b08,102,3,65535)
        struct.pack_into('<H',hero,0x4460,102)
        _,blade,bonus,element,low,high=ids['reborn.emberfang']
        _,coat,tag,*_=ids['vanguard.wardens_coat']
        for group,base in enumerate((blade,coat,coat)):
            item=0x130+4616*group
            hero[item+4608]=1
            struct.pack_into('<IH',hero,item,base,40)
            if not group:
                struct.pack_into('<8H',hero,item+36,35,bonus,0,0x5242,element,low,high,0)
            else:
                struct.pack_into('<4H',hero,item+36,10,6,tag,0x5243 if group==1 else 0)
        with patch.dict(os.environ,RTA_CONTENT_HASH=before):
            version=saves.publish(self.progress,[('folder','/RTA'),('file','/RTA/RTA_slot0',bytes(data))])
        for pack in ('nova','vanguard'):
            shutil.rmtree(self.root/'Official'/pack)
        self.compile()
        digest,current,_=content.launch(self.root,'rta',self.progress,None)
        dev=saves.refund_plan(current,digest,self.progress/version)
        loader={'__name__':'packaged'}
        exec(compile(content.distribution(self.root)[2],'rta_content.py','exec'),loader)
        self.assertIn(before,loader['SAVE_UPGRADES'])
        self.assertEqual(loader['SAVE_RETIREMENTS'][before],dev['retired'])
        shutil.rmtree(self.progress.parent/'ContentCache')
        with patch.object(saves,'rta_content',types.SimpleNamespace(**loader)), patch.dict(
                os.environ,RTA_CONTENT_HASH=digest,RTA_CONTENT_V1=current):
            original=(self.progress/version/'001.sav').read_bytes()
            saves.store(self.progress,saves.load(self.progress))
            def read_card():
                entries=[]
                self.assertFalse(saves.mc.check_card('RTA',saves.load(self.progress),entries))
                return entries
            items=read_card()
            updated=items[1][2]
            hero[232]=3
            hero[0x4460:0x4462]=bytes([255])*2
            hero[0x4b08:0x4b0c]=bytes([255])*4
            hero[0x130+42:0x130+44]=bytes(2)
            hero[0x130+4616+40:0x130+4616+44]=bytes(4)
            self.assertEqual(updated,bytes(data))
            self.assertNotEqual(original,updated)
            self.assertEqual((self.progress/('before-upgrade-'+before)).read_text(),version)
            # Force normal rotation past the original generation.
            for _ in range(10):
                saves.publish(self.progress,items)
            saves.store(self.progress,saves.load(self.progress))
            self.assertEqual(read_card(),items)
            self.assertEqual((self.progress/version/'001.sav').read_bytes(),original)

    def test_retired_starter_and_moved_skill(self):
        import struct
        old='1|~nova.a,,0,102,1,10;nova.b,,0,103,1,10'
        new='1|~nova.b,,0,102,1,10'
        moves,tags,_=content.retirement(old,new)
        data=bytearray(0x4bc78)
        struct.pack_into('<HH',data,104,19504,1)
        data[0x31c]=1
        hero=memoryview(data)[0x32e:][:19504]
        hero[0]=65;hero[88]=20
        struct.pack_into('<HHHHH',hero,0x4b08,102,3,103,5,65535)
        struct.pack_into('<H',hero,0x4460,103)
        plan={'retired':(moves,tags,{0:102})}
        result=saves.refund_slot(data,plan)[0x32e:]
        self.assertEqual(result[232],2)
        self.assertEqual(struct.unpack_from('<HHH',result,0x4b08),(102,5,65535))
        self.assertEqual(result[0x4460],102)
        with self.assertRaisesRegex(ValueError,'Unknown campaign layout'):
            saves.refund_slot(b'broken',plan)

    def test_skill_refund_load(self):
        import struct, hashlib
        # Warrior loses Slashing, Slam, Critical Hit and a custom skill.
        # The Wizard still has the custom skill. The hotbar holds both skills.
        game='1|~nova.example,,0,102,1,10;t,0,0,17,24,0;t,4,0,17,24,0;t,4,102,237,24,0'
        digest=hashlib.sha256(game.encode()).hexdigest()
        data=bytearray(0x4bc78)
        struct.pack_into('<HH',data,0x68,0x4c30,2)
        data[0x31c]=2
        for seat,job in enumerate([0,4]):
            hero=memoryview(data)[0x32e+seat*0x4c3e:][:0x4c30]
            hero[0]=65;hero[80]=job;hero[88]=30
            struct.pack_into('<I',hero,232,5)
            struct.pack_into('<HHHHHHHHH',hero,0x4b08,61,3,60,2,53,4,102,2,65535)
            hero[241]=3 if not seat else 0
            struct.pack_into('<H',hero,0x4460,102)
            struct.pack_into('<H',hero,0x4460+104,60)
        slot=bytes(data)
        plan=saves.refund_plan(game,digest)
        after=saves.refund_slot(slot,plan)
        hero=after[0x32e:]
        self.assertEqual(struct.unpack_from('<I',hero,232)[0],5+2+4+2+3)
        self.assertEqual(hero[241],0)
        self.assertEqual(struct.unpack_from('<HHH',hero,0x4b08),(60,2,65535))
        self.assertEqual(struct.unpack_from('<H',hero,0x4460)[0],65535)
        self.assertEqual(struct.unpack_from('<H',hero,0x4460+104)[0],60)
        self.assertEqual(after[0x32e+0x4c3e:],slot[0x32e+0x4c3e:])
        self.assertEqual(saves.refund_slot(after,plan),after)
        with patch.dict(os.environ,RTA_CONTENT_HASH=digest,RTA_CONTENT_V1=game):
            version=saves.publish(self.progress,[('folder','/RTA'),('file','/RTA/RTA_slot0',slot)])
            with patch.object(saves.mc,'make_card',side_effect=lambda now,items,prefix:items):
                self.assertEqual(saves.load(self.progress)[1][2],after)
                saves.publish(self.progress,saves.load(self.progress))
                self.assertEqual(saves.load(self.progress)[1][2],after)
            self.assertEqual((self.progress/version/'001.sav').read_bytes(),slot)

    def test_official_save_upgrades(self):
        original=content.distribution(self.root)[0]
        content.record_release(self.root,original)
        with patch.dict(os.environ,RTA_CONTENT_HASH=original):
            generation=saves.publish(self.progress,[('folder','/RTA'),('file','/RTA/data',b'hero')])
        official=self.root/'Official/vanguard'
        official.mkdir()
        shutil.copyfile(ROOT/'Tests/Fixtures/packs/vanguard/manifest.json',official/'manifest.json')
        upgraded,pack,script=content.distribution(self.root)
        self.assertEqual(content.launch(self.root,'rta',self.progress,None)[2],'official')
        self.assertEqual((self.progress/'current').read_text(),generation)
        loader={'__name__':'packaged'}
        exec(compile(script,'rta_content.py','exec'),loader)
        self.assertIn(original,loader['SAVE_UPGRADES'])
        (self.root/'Reborn.pak').write_bytes(pack)
        self.assertEqual(loader['launch'](self.root,'rta',self.progress,None)[0],upgraded)
        with patch.dict(os.environ,RTA_CONTENT_HASH=upgraded),patch.object(saves,'rta_content',type('Loader',(),loader)):
            saves.load(self.progress)
            latest=saves.publish(self.progress,[('folder','/RTA'),('file','/RTA/data',b'hero')])
        self.assertEqual((self.progress/latest/'001.sav').read_bytes(),b'hero')
        content.validate(self.progress/latest,upgraded)
        content.validate(self.progress/generation,original)
        with self.assertRaises(ValueError):
            loader['validate'](self.progress/latest,original)
        with self.assertRaises(ValueError):
            content.record_release(self.root,original)
        content.record_release(self.root,upgraded)
        self.assertEqual(content.distribution(self.root)[2],script)
        # Adding another pack keeps both releases eligible, even if one was skipped.
        more=self.root/'Official/extra'
        more.mkdir()
        (more/'manifest.json').write_text(json.dumps(dict(schema=1,id='extra',version=1,requires={},
            labels={},definitions=[dict(self.rule,id='extra.gold')])))
        current=content.compile_packs(content.inputs(self.root,'rta',bundled=True))
        self.assertEqual(set(content.compatible_releases(self.root,current)),{original,upgraded})
        broken=json.loads(self.manifest.read_bytes())
        broken['definitions'][0]['damage']+=1
        self.manifest.write_text(json.dumps(broken))
        with self.assertRaisesRegex(ValueError,'Different Reborn gameplay'):
            content.launch(self.root,'rta',self.progress,None)

    def test_development_launcher_refreshes_official_content(self):
        # Use one checkout and cache throughout, with no release build between edits.
        folder=self.root/'Official/trial'
        folder.mkdir(parents=True)
        manifest=folder/'manifest.json'
        rule=dict(self.rule,id='trial.gold')
        def update():
            manifest.write_text(json.dumps(dict(schema=1,id='trial',version=1,requires={},
                                                 labels={},definitions=[rule])))
        update()
        first,_,status=content.launch(self.root,'rta',self.progress,None)
        self.assertEqual(status,'official')
        rule['add']+=1
        update()
        for game in content.GAMES:
            current,_,status=content.launch(self.root,game,self.progress,None)
            self.assertEqual(status,'official')
            self.assertNotEqual(first,current)
            self.assertEqual(content.launch(self.root,game,self.progress,None,first)[2],'modified')
        (self.root/'Expansions').mkdir()
        folder.rename(self.root/'Expansions/trial')
        self.assertEqual(content.launch(self.root,'rta',self.progress,None)[2],'modified')

    def test_local_official_cache(self):
        old=content.launch(self.root,'rta',self.progress,None)[0]
        with patch.dict(os.environ,RTA_CONTENT_HASH=old):
            generation=saves.publish(self.progress,[])
        trial=self.root/'Expansions/vanguard'
        trial.mkdir(parents=True)
        shutil.copyfile(ROOT/'Tests/Fixtures/packs/vanguard/manifest.json',trial/'manifest.json')
        modified=content.launch(self.root,'rta',self.progress,None)[0]
        self.assertFalse((self.progress.parent/'ContentCache'/('official-'+modified+'.bin')).exists())
        (self.root/'Official').mkdir()
        trial.rename(self.root/'Official/vanguard')
        self.assertEqual(content.launch(self.root,'rta',self.progress,None)[2],'official')
        self.assertEqual((self.progress/'current').read_text(),generation)
        isolated=self.progress.parent/'Modified'/modified/'Progress'/generation
        shutil.copytree(self.progress/generation,isolated)
        with self.assertRaises(ValueError):
            content.validate(isolated,modified,content_root=self.root)

    def test_distribution(self):
        self.compile()
        base = content.distribution(self.root)
        expansion = self.root/'Expansions'/'local'
        expansion.mkdir(parents=True)
        (expansion/'manifest.json').write_text('invalid local test')
        self.assertEqual(content.distribution(self.root),base)
        digest, pack, script = base
        self.assertIn(digest.encode(),script)
        self.assertEqual(content.decode_pack(pack), b'1|reborn.test,3,500')
        target = self.root/'Reborn.pak'
        with patch.object(content,'RELEASE_HASH',digest):
            for game in content.GAMES:
                target.write_bytes(pack)
                self.assertEqual(content.launch(self.root,game,self.progress,None)[2],'official')
                target.write_bytes(content.encode_pack(b'1|trial.other,1,0'))
                self.assertEqual(content.launch(self.root,game,self.progress,None)[2],'modified')
                target.unlink()
                with self.assertRaisesRegex(ValueError,'Restore'):
                    content.launch(self.root,game,self.progress,None)
                for bad in [b'',pack[:-1],pack+b'x',b'X'+pack[1:],bytes(5000)]:
                    target.write_bytes(bad)
                    with self.assertRaisesRegex(ValueError,'Restore'):
                        content.launch(self.root,game,self.progress,None)

    def test_reject_invalid_rows_even_with_valid_trailer(self):
        for blob in [b'1|test.x,10001,0', b'1|test.x,1,-10001',b'1|bad id,1,0',
                     b'1|z.x,1,0;a.y,0,0', b'1|a.x,1,0;a.x,1,0']:
            with self.assertRaises(ValueError):
                content.decode_pack(content.encode_pack(blob))

    def test_modified_progress(self):
        official, pack, _ = content.distribution(self.root)
        with patch.object(content,'RELEASE_HASH',official):
            target = self.root/'Reborn.pak'
            target.write_bytes(content.encode_pack(b'1|test.a,7,0'))
            with patch.dict(os.environ,RTA_CONTENT_HASH=official):
                original = saves.publish(self.progress,[])
            digest, _, status = content.launch(self.root,'rta',self.progress,None)
            self.assertEqual(status,'modified')
            modified = self.progress.parent/'Modified'/digest/'Progress'
            with patch.dict(os.environ,RTA_CONTENT_HASH=digest):
                saves.publish(modified,[])
            self.assertEqual(content.launch(self.root,'rta',self.progress,None)[2],'modified')
            target.write_bytes(pack)
            self.assertEqual(content.launch(self.root,'rta',self.progress,None)[2],'official')
            self.assertEqual((self.progress/'current').read_text(),original)

    def test_order(self):
        rules = self.pack['definitions']
        rules.append(dict(self.rule,id='reborn.abc'))
        first = self.compile()
        rules.reverse()
        self.assertEqual(first,self.compile())

    def test_manifest(self):
        for bad in [{'add':True},{'stat':'xp'},{'basisPoints':10001},{'id':'other.bad'},{'script':'unsafe'}]:
            self.pack['definitions'] = [dict(self.rule,**bad)]
            with self.assertRaises(ValueError):
                self.compile()
        self.pack['definitions'] = [self.rule,self.rule]
        with self.assertRaises(ValueError):
            self.compile()
        self.pack['definitions'] = []
        for bad in [{'base':2},{'unknown':1},{'reborn':1}]:
            self.pack['requires'] = bad
            with self.assertRaises(ValueError):
                self.compile()

    def test_migration(self):
        source = self.path/'Progress'
        items = [('folder','/RTA'),('file','/RTA/data',b'save')]
        orig = saves.publish(source,items)
        digest, _ = self.compile()
        gen = saves.migrate_original(source,self.progress,digest)
        self.assertEqual((source/'current').read_text(),orig)
        self.assertEqual((self.progress/gen/'001.sav').read_bytes(),b'save')
        with self.assertRaises(FileExistsError):
            saves.migrate_original(source,self.progress,digest)
        with patch.dict(os.environ,RTA_CONTENT_HASH=digest):
            saves.load(self.progress)
            gen = saves.publish(self.progress,items)
            saves.load(self.progress)
        self.rule['add'] += 1
        with self.assertRaises(ValueError):
            self.compile()
        with self.assertRaises(ValueError):
            saves.publish(self.progress,items)
        self.assertEqual((self.progress/'current').read_text(),gen)
        saves.load(source)
        with patch.dict(os.environ,RTA_CONTENT_HASH=digest):
            (self.progress/gen/'content.json').unlink()
            with self.assertRaises(ValueError):
                saves.load(self.progress)
            with self.assertRaises(ValueError):
                saves.publish(self.progress,items)
            self.assertEqual((self.progress/'current').read_text(),gen)


if __name__ == '__main__':
    unittest.main()
