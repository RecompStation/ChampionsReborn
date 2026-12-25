"""Run without discs, or pass both CON ISO paths for the four-pair matrix."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_campaigns as c

IMAGES = []


class Campaigns(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)/"Campaigns"
        self.root.mkdir()
        self.disc = self.root.parent/"disc.path"
        self.disc.write_bytes(b"RTA")

    def tearDown(self):
        self.assertEqual(self.disc.read_bytes(), b"RTA")

    def test_optional(self):
        for data in (b"", b"bad", b'{"schema":2}', b'{"schema":1,"profile":"con-us","path":null}'):
            (self.root/"con.json").write_bytes(data)
            for host in ("rta","rta-eu-101"):
                reg = c.registry(self.root, host)
                self.assertEqual(reg["rta"], dict(profile=host, playable=True))
                self.assertFalse(reg["con"]["profile"])
                self.assertFalse(reg["con"]["playable"])
        with self.assertRaises(ValueError):
            c.register(self.root, self.disc)
        self.assertEqual((self.root/"con.json").read_bytes(), data)

    def test_moved_and_damaged(self):
        iso = self.root.parent/"test.iso"
        iso.write_bytes(b"fixture")
        record = dict(schema=1, profile="con-us", path=str(iso), stamp=c.stamp(iso), checksum="bad")
        (self.root/"con.json").write_text(json.dumps(record))
        c.atomic(c.cache_path(self.root, "con-us"), b"broken")
        with self.assertRaisesRegex(ValueError, "Damaged"):
            c.load(self.root)
        iso.rename(iso.with_suffix(".moved"))
        self.assertFalse(c.registry(self.root, "rta")["con"]["profile"])

    def test_discs(self):
        if not IMAGES:
            self.skipTest("Pass both CON disc paths for native data checks")
        profiles = set()
        worlds = None
        for iso in IMAGES:
            profile = c.register(self.root, iso)
            profiles.add(profile)
            resolver = c.Resolver(self.root)
            index = resolver.index
            if worlds is not None:
                self.assertEqual(worlds, set(index["worlds"]))
            worlds = set(index["worlds"])
            self.assertEqual(len(worlds), 58)
            for host in ("rta","rta-eu-101"):
                reg = c.registry(self.root, host)
                self.assertEqual(reg["rta"]["profile"], host)
                self.assertEqual(reg["con"]["profile"], profile)
                self.assertFalse(reg["con"]["playable"])
            layers = set()
            for entries in index["worlds"].values():
                for archive, member, bank in entries:
                    outer = index["archives"][archive][0]
                    for layer, _, _ in index["files"][outer]:
                        layers.add(layer)
                        self.assertTrue(resolver.read(archive, member, layer=layer))
                    self.assertIn(bank, index["files"])
            self.assertEqual(layers, {0,1})
            if profile == "con-eu":
                self.assertEqual(index["worlds"]["faydark1"][0][1], "gaydark1.world")
                self.assertEqual(len(index["worlds"]["actintro"]), 2)
            else:
                path = "bg/data/actintro.gob"
                self.assertEqual(resolver.read(path, layer=0), resolver.read(path, layer=1))
            with self.assertRaises(KeyError):
                resolver.read("kelethin.lmp","kelethin.world")
            with self.assertRaises(ValueError):
                c.register(self.root, self.disc)
            self.assertEqual(c.load(self.root)[1]["profile"], profile)
        self.assertEqual(profiles, set(c.PROFILES))


if __name__ == "__main__":
    IMAGES = list(map(Path, sys.argv[1:]))
    unittest.main(argv=sys.argv[:1])
