"""Portable PCSX2 import regressions. Uses generated cards and temporary progress only."""
import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_pcsx2 as pc

HASH = "b"*64


def campaign(count=1):
    data = bytearray(0x4bc78)
    data[:4] = b"hub\0"
    struct.pack_into("<HHI", data, 0x68, 0x4c30, count, 1)
    struct.pack_into("<I", data, 0x31c, count)
    for i in range(count):
        start = 0x32e+i*0x4c3e
        data[start:start+5] = b"Hero"+bytes([49+i])
        data[start+88] = data[start+89] = 8+i
        struct.pack_into("<4I",data,start+120,55,20,25,35)
        data[start+0x43f0:start+0x43f0+68] = b"\xff"*68
        data[start+0x1330] = 1
        data[start+0x4b08:start+0x4bc8] = b"\xff"*192
        data[start+0x4bbf] = 7
    return bytes(data)


def card(items):
    return pc.mc.make_card(time.localtime(), items=items)


class ImportTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.path = self.folder/"card.ps2"
        self.root = self.folder/"Progress"
        self.enterContext(contextlib.redirect_stderr(io.StringIO()))
        self.enterContext(patch.object(pc, "levels", return_value={b"hub"}))
        self.launch = self.enterContext(patch.object(pc.content, "launch", return_value=(HASH, "", "official")))
        self.files = []
        for region in pc.REGIONS.values():
            base = "/"+region
            self.files.extend([("folder", base), ("file", base+base+"_slot3", campaign(4))])
        self.files.extend([("folder", "/OTHER"), ("file", "/OTHER/unrelated", b"ignore")])
        self.path.write_bytes(card(self.files))

    def scan(self, game="rta", **kwargs):
        return pc.transfer(self.path, game, self.root, None, **kwargs)

    def commit(self, preview, game="rta"):
        key = next(s["key"] for s in preview["slots"] if not s["error"])
        return self.scan(game, source=key, token=preview["token"])

    def test_universal_imports_preserve_both_parties(self):
        import rta_library as lib
        self.root = self.folder/"Reborn"/"Universal"
        with lib.gameplay(HASH, ""):
            for game in pc.REGIONS:
                preview = self.scan(game)
                self.assertFalse(self.root.exists() and game == "rta")
                result = self.commit(preview, game)
                self.assertEqual(lib.pointer(self.root), result["generation"])
            book = lib.read(self.root, lib.pointer(self.root))
            self.assertEqual(len(book["heroes"]), 8)
            self.assertEqual(len(book["runs"]), 2)
            with self.assertRaisesRegex(ValueError, "changed"):
                self.commit(preview, game)

    def test_editions_and_data_only(self):
        raw = self.path.read_bytes()
        for game in pc.REGIONS:
            self.root = self.folder/game/"Progress"
            if game != "rta":
                self.path.write_bytes(b"".join(raw[i:i+512] for i in range(0,len(raw),528)))
            before = self.path.read_bytes()
            view = self.scan(game)
            self.assertFalse(self.root.exists())
            self.assertEqual(sum(bool(r["error"]) for r in view["slots"]), 1)
            selected = next(r for r in view["slots"] if not r["error"])
            self.assertIn("Hero4", selected["heroes"][3])
            self.assertIn("Level 11", selected["heroes"][3])
            self.commit(view, game)
            _, items = pc.destination(self.root, HASH)
            self.assertEqual(len(items), 2)
            self.assertEqual(items[-1], ("file", selected["key"][:-1]+"0", campaign(4)))
            self.assertEqual(before, self.path.read_bytes())

    def test_completed_party_with_named_items(self):
        data = bytearray(campaign(2))
        data[:13] = b"gameComplete\0"
        struct.pack_into("<HH", data, 0x6c, 1, 11)
        for i, base in enumerate((-436, -159)):
            struct.pack_into("<i", data, 0x32e+i*0x4c3e+0x130, base)
        self.path.write_bytes(card([self.files[0], ("file", self.files[1][1], bytes(data))]))
        view = self.scan()
        self.assertIn("Completed campaign", view["slots"][0]["title"])
        self.assertEqual(len(view["slots"][0]["heroes"]), 2)
        result = self.commit(view)
        self.assertIn("choose Import", result["nextStep"])
        self.assertEqual(pc.destination(self.root, HASH)[1][-1][2], bytes(data))
        for base in (-836, -2, 0, 606):
            struct.pack_into("<i", data, 0x32e+0x130, base)
            pc.describe(bytes(data), {b"hub"})
        for base in (-837, -1, 607):
            struct.pack_into("<i", data, 0x32e+0x130, base)
            with self.assertRaisesRegex(ValueError, "inventory"):
                pc.describe(bytes(data), {b"hub"})
        for marker in (b"gameCompleteX", b"gameComplet", b"unknown"):
            bad = marker.ljust(20, b"\0")+campaign()[20:]
            with self.assertRaisesRegex(ValueError, "area"):
                pc.describe(bad, {b"hub"})

    def test_corrupt_cards(self):
        raw = bytearray(self.path.read_bytes())
        raw[512] ^= 1
        self.path.write_bytes(raw)
        with self.assertRaises(ValueError):
            self.scan()
        data = bytearray(b"".join(raw[i:i+512] for i in range(0,len(raw),528)))
        struct.pack_into("<I", data, 9*1024, 0x80000000)
        self.path.write_bytes(data)
        with self.assertRaises(ValueError):
            self.scan()
        self.path.write_bytes(data[:-1])
        with self.assertRaises(ValueError):
            self.scan()
        self.assertFalse(self.root.exists())

    def test_active_class_override(self):
        profile = dict(id="warrior", slot=0, base="warrior", displayName="Warrior", races=2)
        for mask, error in ((2, "Appearance"), (1, "")):
            profile["races"] = mask
            self.launch.return_value = HASH, "1|~"+pc.content.class_row(profile).decode(), "official"
            view = self.scan()
            self.assertIn("Reborn", view["destination"])
            row = next(s for s in view["slots"] if "US" in s["title"])
            if error:
                self.assertIn(error, row["error"])
            else:
                self.assertFalse(row["error"])

    def test_progression_and_equipment(self):
        data=bytearray(campaign(1))
        h=0x32e
        data[h+88]=data[h+89]=1
        struct.pack_into("<I",data,h+144,220)
        struct.pack_into("<I",data,h+0x43f0,0)
        pc.describe(bytes(data),{b"hub"})
        for at,fmt,value in [(88,"B",61),(89,"B",3),(120,"I",56),(236,"B",1),
                             (0x130,"i",235),(0x130+36,"H",37),(0x130+36,"HH",(19,2)),
                             (0x130+36,"HH",(14,2)),(0x130+36,"HH",(15,221)),
                             (0x4b08,"HH",(23,1)),(0x4b08,"HH",(60,2)),(243,"B",21)]:
            with self.subTest(at=at,value=value), self.assertRaises(ValueError):
                bad=bytearray(data)
                struct.pack_into("<"+fmt,bad,h+at,*(value if isinstance(value,tuple) else (value,)))
                pc.describe(bytes(bad),{b"hub"})
        with self.assertRaisesRegex(ValueError,"Appearance"):
            pc.describe(bytes(data),{b"hub"},{0:{"races":2}})

    def test_original_rank_and_hotbar_bounds(self):
        for offset,value in ((0x4b08,102),(0x4b08,0),(0x4460,102),(0x4b0a,21)):
            data=bytearray(campaign())
            struct.pack_into('<HH',data,0x32e+0x4b08,60,1)
            struct.pack_into('<H',data,0x32e+offset,value)
            with self.assertRaises(ValueError):
                pc.describe(bytes(data),{b'hub'})

    def test_invalid_hero_and_changed_source(self):
        preview = self.scan()
        for offset, value in ((0x31c, 5), (0x32e+0x1330, 65), (0x32e+0x130, 607),
                              (0x32e+0x43f0, 5000), (0x32e+0x130+42, 0x5243)):
            bad = bytearray(campaign())
            struct.pack_into("<I", bad, offset, value)
            with self.assertRaises(ValueError):
                pc.describe(bytes(bad), {b"hub"})
        self.path.write_bytes(card(self.files[:2]))
        with self.assertRaisesRegex(ValueError, "changed"):
            self.commit(preview)
        self.assertFalse(self.root.exists())

    def test_interrupted_publication_and_full_card(self):
        first = self.scan()
        with patch.object(Path, "replace", side_effect=OSError("interrupted")):
            with self.assertRaises(OSError):
                self.commit(first)
        self.assertFalse(self.root.exists())
        self.commit(first)
        with self.assertRaisesRegex(ValueError, "changed"):
            self.commit(first)
        original = pc.destination(self.root, HASH)
        second = self.scan()
        with patch.object(Path, "replace", side_effect=OSError("interrupted")):
            with self.assertRaises(OSError):
                self.commit(second)
        self.assertEqual(original, pc.destination(self.root, HASH))
        for _ in range(4):
            self.commit(self.scan())
        self.assertTrue(all(row["error"] for row in self.scan()["slots"]))
        self.assertEqual(len(pc.destination(self.root,HASH)[1]), 6)
        self.assertEqual((self.root/original[0]/"001.sav").read_bytes(), campaign(4))

    def test_modified_isolation(self):
        self.launch.return_value = HASH, "", "modified"
        self.commit(self.scan())
        self.assertFalse(self.root.exists())
        self.assertTrue((self.folder/"Modified"/HASH/"Progress/current").is_file())


if __name__ == "__main__":
    unittest.main()
