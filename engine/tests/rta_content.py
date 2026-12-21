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
sys.path.insert(0, str(ROOT/'engine/scripts'))
import rta_content as content
import rta_saves as saves


class Framework(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name)
        self.progress = self.path/'Reborn/Progress'
        self.root = self.path/'Content'
        for pack in ('Base','Reborn'):
            shutil.copytree(ROOT/'Content'/pack, self.root/pack)
        self.manifest = self.root/'Reborn/manifest.json'
        self.pack = json.loads(self.manifest.read_bytes())
        self.rule = dict(id='reborn.test',event='pickup',stat='gold',add=3,basisPoints=500)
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
