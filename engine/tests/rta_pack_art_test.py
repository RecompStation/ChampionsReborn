"""Isolated pack, release, conversion and optional two-disc preview checks."""
import hashlib
import os
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(ROOT/'engine/scripts'),str(ROOT/'ContentEditor')]
import rta_content as content
import rta_pack_art as art

def png():
    def chunk(t,b):
        return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',2,1,8,6,0,0,0))+
            chunk(b'IDAT',zlib.compress(bytes([0,255,0,0,255,0,255,0,255])))+chunk(b'IEND',b''))

def glb(change=None):
    raw=struct.pack('<9f2f6f',0,0,0,10,0,0,0,10,0,0,1,0,0,0,1,2,3)
    obj=dict(asset=dict(version="2.0"),buffers=[dict(byteLength=len(raw))],
             bufferViews=[dict(buffer=0,byteLength=len(raw))],
             accessors=[dict(bufferView=0,componentType=5126,type=t,count=n,byteOffset=offset)
                        for t,n,offset in [('VEC3',3,0),('SCALAR',2,36),('VEC3',2,44)]],
             meshes=[dict(primitives=[dict(attributes=dict(POSITION=0))])],
             nodes=[dict(name='bone_0')],animations=[dict(samplers=[dict(input=1,output=2)],
                 channels=[dict(sampler=0,target=dict(path='translation',node=0))])])
    if change:change(obj)
    data=json.dumps(obj).encode()
    data+=b' '*(-len(data)%4)
    return struct.pack('<4sIII4s',b'glTF',2,28+len(raw)+len(data),len(data),b'JSON')+data+struct.pack('<I4s',len(raw),b'BIN\0')+raw

class Assets(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root=Path(tmp.name)/'Content'
        for key in ['Reborn','Base']:
            shutil.copytree(ROOT/'Content'/key if key=='Base' else ROOT/'Tests/Fixtures'/key,self.root/key)
        self.folder=self.root/'Official/vanguard'
        (self.folder/'Assets').mkdir(parents=True)
        self.path=self.folder/'manifest.json'
        self.doc=json.loads((ROOT/'Tests/Fixtures/packs/vanguard/manifest.json').read_bytes())
        self.doc['assets']={}
        for key,raw,ext in [('texture',png(),'png'),('weapon',glb(),'glb')]:
            filename=hashlib.sha256(raw).hexdigest()+'.'+ext
            (self.folder/'Assets'/filename).write_bytes(raw)
            self.doc['assets']['vanguard.'+key]=dict(kind=key,file=filename)
        self.links={'model':'vanguard.weapon','texture':'vanguard.texture'}
        self.doc['bindings']={'vanguard.dawnstrike':self.links}
        self.path.write_text(json.dumps(self.doc))

    @unittest.skipUnless('--native' in sys.argv,'optional native compiler')
    def test_runtime(self):
        for key,path in [('nova','Tests/Fixtures/packs/nova'),('spellblade','Tests/Fixtures/packs/spellblade')]:
            doc=json.loads((ROOT/path/'manifest.json').read_bytes())
            folder=self.root/'Official'/key
            shutil.copytree(self.folder/'Assets',folder/'Assets')
            image=dict(self.doc['assets']['vanguard.texture'])
            image['kind']='icon' if key=='nova' else 'portrait'
            doc['assets']={key+'.image':image}
            if key=='nova':
                doc['assets']['nova.sparks']=dict(kind='particle',emitters=[
                    dict(color='#FF8822',count=3,speed=3,life=1,rise=2,size=1)])
                doc['assets']['nova.anim']=dict(self.doc['assets']['vanguard.weapon'],kind='animation')
                doc['bindings']={'nova.flame_nova':dict(cast='nova.sparks',icon='nova.image',animation='nova.anim')}
            else:doc['bindings']={'spellblade.spellblade':dict(portrait='spellblade.image')}
            (folder/'manifest.json').write_text(json.dumps(doc))
        compiler=ROOT/'engine/tools/portable/llvm-mingw/bin/clang++.exe'
        exe=self.root.parent/'check.exe'
        subprocess.run([compiler,'-std=c++20','-static','-I',ROOT/'engine/runtime/include',
                        ROOT/'engine/tests/pack_art.cpp','-o',exe],check=True)
        progress=self.root.parent/'save/Progress'
        for game in content.GAMES:
            _,payload,status,names=content.launch(self.root,game,progress,None,with_names=True)
            self.assertEqual(status,'official')
            env=dict(os.environ,RTA_SAVES=str(progress),RTA_CONTENT_V1=payload,RTA_ITEM_NAMES=names,
                     RTA_READONLY='0',RTA_NATIVE_PARTY='',RTA_LOBBY_LIBRARY='')
            subprocess.run([exe],check=True,timeout=10,env=env)
            # Native Party isolates the card but shares art with the import library.
            with tempfile.TemporaryDirectory() as scratch:
                subprocess.run([exe],check=True,timeout=10,env=dict(env,RTA_SAVES=scratch,
                               RTA_READONLY='1',RTA_NATIVE_PARTY='8',RTA_LOBBY_LIBRARY=str(progress)))
                self.assertFalse(list(Path(scratch).iterdir()))

    def test_loader(self):
        digest,pak,loader=content.distribution(self.root)
        art_data=art.bundle(self.root,content.inputs(self.root,'rta'))
        self.assertIn(b'vanguard.dawnstrike/model',art_data)
        (self.root/'Reborn.pak').write_bytes(pak)
        self.links.clear()
        self.path.write_text(json.dumps(self.doc))
        self.assertEqual(content.distribution(self.root)[:2],(digest,pak))
        env={'__name__':'frozen'}
        exec(compile(loader,'rta_content.py','exec'),env)
        progress=self.root.parent/'save/Progress'
        for game in content.GAMES:
            self.assertEqual(env['launch'](self.root,game,progress,None)[2],'official')
            self.assertEqual((progress.parent/'Reborn.assets').read_bytes(),art_data)
            content.launch(self.root,game,progress,None)
            self.assertEqual((progress.parent/'Reborn.assets').read_bytes(),b'RBA1')

    def test_test_only(self):
        target=self.root/'Expansions/vanguard'
        target.parent.mkdir()
        self.folder.rename(target)
        self.assertEqual(art.bundle(self.root,content.inputs(self.root,'rta',bundled=True)),b'RBA1')
        progress=self.root.parent/'save/Progress'
        digest,_,status=content.launch(self.root,'rta',progress,None)
        self.assertEqual(status,'modified')
        self.assertTrue((progress.parent/'Modified'/digest/'Reborn.assets').is_file())

    def test_invalid_rig_and_tracks(self):
        for change in (lambda x:x['meshes'][0]['primitives'][0]['attributes'].update(JOINTS_0=0),
                       lambda x:x['meshes'][0]['primitives'][0].update(targets=[{}]),
                       lambda x:x['accessors'][0].update(bufferView=-1)):
            with self.assertRaises(ValueError):art.glb(glb(change),False)
        for change in (lambda x:x['nodes'][0].update(name='bone_64'),
                       lambda x:x['animations'][0]['channels'].append(x['animations'][0]['channels'][0])):
            with self.assertRaises(ValueError):art.glb(glb(change),True)
        with self.assertRaises(ValueError):art.cook(dict(kind='animation',event=2),glb())

    def test_rejections(self):
        self.links['model']='vanguard.texture'
        with self.assertRaisesRegex(ValueError,'compatible'):
            art.library(dict(folder=self.folder,doc=self.doc))
        self.links['model']='vanguard.weapon'
        file=self.doc['assets']['vanguard.texture']
        (self.folder/'Assets'/file['file']).write_bytes(b'wrong')
        with self.assertRaisesRegex(ValueError,'Reimport'):
            content.distribution(self.root)
        with self.assertRaises(ValueError):
            art.source(self.folder,dict(kind='texture',file='../invalid.png'))

    def test_normals(self):
        def normals(obj):
            obj['accessors'].append(dict(bufferView=0,componentType=5126,type='VEC3',count=3,byteOffset=12))
            obj['meshes'][0]['primitives'][0]['attributes']['NORMAL']=3
        mesh=art.cook(dict(kind='armor',roll=90),glb(normals))
        self.assertEqual(len(mesh),112)
        strip=next(art.replacement(mesh,1,1))
        for got,want in zip(strip['normals'],[(0,1,0),(-1,0,0),(-1,0,0)]):
            for a,b in zip(got,want):self.assertAlmostEqual(a,b)
        old=art.cook(dict(kind='armor'),glb())
        self.assertEqual(next(art.replacement(old,1,1))['normals'],[(0,0,1)]*3)
        self.assertEqual(art.packed_normal((1,1,0),(2,0,0,0,0,1,0,0,0,0,1,0,5,6,7,1)),(57,114,0))
        with self.assertRaises(ValueError):art.packed_normal((0,0,0))
        with self.assertRaises(ValueError):art.packed_normal((0,float('nan'),0))

    def test_types(self):
        self.assertEqual(len(art.cook(dict(kind='animation'),glb())),96)
        for role in ('weapon','armor','shield','creature'):
            self.assertEqual(len(art.cook(dict(kind=role),glb())),112)
        for role in ('texture','portrait','icon'):
            self.assertEqual(art.cook(dict(kind=role),png())[48:52],bytes([255,0,0,255]))
        e=dict(color='#ffffff',count=3,speed=3,life=.5,rise=2,size=1)
        self.assertEqual(len(art.cook(dict(kind='particle',emitters=[e,e]),b'')),88)
        with self.assertRaises(ValueError):art.cook(dict(kind='particle',emitters=[e]*9),b'')

    @unittest.skipUnless('--discs' in sys.argv,'optional local discs')
    def test_previews(self):
        import preview
        exe=ROOT/'ContentEditor/out/RebornPreview.exe'
        overrides={k:dict(asset=self.doc['assets'][v],folder=self.folder) for k,v in self.links.items()}
        # CON donors can share the ISO directory with the two RTA hosts.
        profiles=json.loads((ROOT/'engine/profiles.json').read_bytes())
        sizes={p['size'] for p in profiles if p['game'] in content.GAMES}
        discs=[p for p in (ROOT/'isos').glob('*.iso') if p.stat().st_size in sizes]
        self.assertTrue(discs,'--discs requires a local ISO')
        for iso in discs:
            lib=preview.Library(iso)
            try:
                for item,worn,fields in [('warmace',True,overrides),('warmace',False,overrides),
                    ('cloth1armor1',True,{'texture':overrides['texture']}),('pet:11',True,overrides)]:
                    info,data=lib.scene(item,'bm',0,worn,fields)
                    self.assertIsInstance(info['key'],str)
                    buf=struct.pack('<I',len(data))+data+struct.pack('<fff',.2,.1,.85)
                    result=subprocess.run([exe],input=buf,capture_output=True,timeout=15)
                    self.assertEqual(result.returncode,0,(info,result.stderr))
                    self.assertEqual(len(result.stdout),640*640*4)
            finally:lib.disc.file.close()

if __name__=='__main__':
    unittest.main(argv=sys.argv[:1])
