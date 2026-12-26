"""Portable save acceptance checks using only synthetic campaigns and temporary profiles."""
import contextlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_library as lib
import rta_saves as saves
import mcformat as mc

P = lib.FIRST
DIGEST = lib.sha(b"1|")


def sample(level=18):
    data = bytearray(lib.SIZE)
    data[:3] = b"hub"
    struct.pack_into("<HHH", data, 0x68, lib.HERO, 1, 1)
    struct.pack_into("<I", data, 0x31c, 1)
    data[P:P+4] = b"Aesa"
    data[P+88] = level
    data[P+0x43f0:P+0x43f0+68] = b"\xff"*68
    struct.pack_into("<i", data, P+228, 500)
    struct.pack_into("<HHHH", data, P+0x4b08, 11, 2, 65535, 65535)
    return bytes(data)


def items(code, slots):
    root = "/"+code
    return [("folder", root), ("file", root+root, bytes(760))]+[
        ("file", root+root+"_slot"+str(i), data) for i, data in enumerate(slots)]


class Library(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.root = self.home/"Reborn/Universal"
        env = patch.dict(os.environ, RTA_CONTENT_HASH=DIGEST, RTA_CONTENT_V1="1|",
                         RTA_LIBRARY_GAME="rta", RTA_LIBRARY_SESSION=lib.identifier(),
                         RTA_LIBRARY_BASE="", RTA_READONLY="0")
        env.start()
        self.addCleanup(env.stop)

    def book(self):
        return lib.read(self.root, lib.pointer(self.root))

    def session(self, game="rta"):
        os.environ.update(RTA_LIBRARY_SESSION=lib.identifier(), RTA_LIBRARY_GAME=game,
                          RTA_LIBRARY_BASE=lib.prepare(self.root))

    def test_import_roster(self):
        book = lib.empty()
        keys = [lib.register(book, sample(i)[P:P+lib.HERO]) for i in range(1,56)]
        book["import"] = keys[-1]
        lib.commit(self.root, book, "")
        version = lib.pointer(self.root)
        for game in ("rta", "rta-eu-101"):
            with patch.dict(os.environ, RTA_LIBRARY_GAME=game):
                rows = lib.import_records(self.root)
                self.assertEqual([r[88] for r in rows], [55]+list(range(1,55)))
                self.assertEqual(len({r[20:32] for r in rows}), 55)
                for r in rows:
                    self.assertEqual(r[36:68], b"None"+bytes(28))
                    self.assertEqual(r[68:], sample(r[88])[P+68:P+lib.HERO])
                self.assertEqual(lib.pointer(self.root), version)

    def test_route_checkpoints(self):
        from con_slots import LOCATIONS, SLOTS
        trial = self.root.parent
        trial.mkdir()
        manifest = trial/"campaign.txt"
        manifest.write_text("".join(f"{slot} {room} 4096 128 1024 1\n"
                                    for room, slot in SLOTS.items()))
        with patch.dict(os.environ, RTA_CON_ASSETS=str(trial), RTA_CON_ROUTE_CHECKPOINTS="1",
                        RTA_CON_CHECKPOINTS="1", RTA_CON_TEST_HUB=""):
            self.session()
            self.assertEqual(len(LOCATIONS),65)
            for location, slot in LOCATIONS.items():
                with self.subTest(location=location):
                    data = slot.encode().ljust(20,b"\0")+sample()[20:]
                    lib.save(self.root,items(lib.US,[data]),con=True)
                    book = self.book()
                    key = book["kelethin_slots"][0]
                    self.assertEqual(len(book["heroes"]),1)
                    self.assertEqual(book["runs"][key]["checkpoint"],location)
                    projected = lib.con_slot(book,key)
                    self.assertEqual(lib.area(projected),slot)
                    self.assertEqual(projected[32:P],data[32:P])
            self.session()
            second = b"hub".ljust(20,b"\0")+sample(7)[20:]
            lib.save(self.root,items(lib.US,[projected,second]),con=True)
            book = self.book()
            first, other = book["kelethin_slots"][:2]
            self.assertEqual(first,key)
            self.assertNotEqual(first,other)
            self.assertEqual(book["runs"][other]["checkpoint"],"kelethin")
            self.assertEqual(lib.area(lib.con_slot(book,first)),slot)
            with patch.dict(os.environ,RTA_CON_ROUTE_CHECKPOINTS=""):
                with self.assertRaises(ValueError):
                    lib.check_con_session(book,self.root)
            with self.assertRaises(ValueError):
                lib.save(self.root,items(lib.US,[b"bad".ljust(20,b"\0")+sample()[20:]]),con=True)
            manifest.write_text("")
            with self.assertRaises(ValueError):
                lib.check_con_session(book,self.root)

    def test_native_checkpoint_round_trip(self):
        for room in ("", *lib.CON_HUBS):
            with self.subTest(room=room), patch.dict(os.environ,RTA_CON_TEST_HUB=room):
                self.root = self.home/(room or "kelethin")/"Universal"
                self.session()
                self.check_round_trip(room)

    def check_round_trip(self,room):
        # Both host levels are named "hub". Never use that name as identity.
        village = bytearray(sample())
        village[0x13418:0x1341c] = b"wood"
        struct.pack_into("<3f",village,P+36,-1268,615,60)
        first = lib.save(self.root,items(lib.US,[bytes(village)]),con=True)
        book = self.book()
        con = book["kelethin_slots"][0]
        hero, = book["runs"][con]["party"]
        self.assertEqual(book["runs"][con]["checkpoint"],room or "hub")
        if room:
            self.assertEqual(book["runs"][con]["entry"],"savepoint")
            with patch.dict(book["runs"][con],entry="unknown"):
                with self.assertRaises(ValueError):
                    lib.con_slot(book,con)
            self.assertEqual(lib.area(lib.decode(book["runs"][con]["world"],lib.SIZE)),room)
        with patch.dict(os.environ,RTA_CON_TEST_HUB="airhub" if room!="airhub" else "elfhub"):
            with self.assertRaises(ValueError):
                lib.card(self.root,first,True,con=True)
            with self.assertRaises(ValueError):
                lib.save(self.root,items(lib.US,[bytes(village)]),con=True)
            self.assertEqual(lib.pointer(self.root),first)
        self.assertFalse(any(book["visible"]))
        with self.assertRaises(ValueError):
            lib.resume(book,con)
        other = bytearray(lib.import_slot(book,hero))
        other[:20] = b"hub"+bytes(17)
        other[0x13418:0x1341c] = b"gate"
        other[P+88] = 24
        struct.pack_into("<3f",other,P+36,457,94,-49)
        self.session("rta-eu-101")
        lib.save(self.root,items(lib.EU,[bytes(other)]))
        book = self.book()
        rta = book["visible"][0]
        self.assertEqual(list(book["heroes"]),[hero])
        self.assertEqual(book["runs"][rta]["party"],[hero])
        slot = lib.split(lib.projection(book,lib.EU,con=True),lib.EU)[1][0]
        self.assertEqual(slot[P+88],24)
        self.assertEqual(slot[P+36:P+68],village[P+36:P+68])
        self.assertEqual(slot[0x13418:0x1341c],b"wood")
        changed = bytearray(slot)
        changed[P+88] = 25
        lib.save(self.root,items(lib.EU,[bytes(changed)]),con=True)
        restored = lib.resume(self.book(),rta)
        self.assertEqual(restored[0x13418:0x1341c],b"gate")
        self.assertEqual(restored[P+36:P+68],other[P+36:P+68])
        self.assertEqual(restored[P+88],25)
        current = lib.pointer(self.root)
        changed[:20] = b"blood1"+bytes(14)
        with self.assertRaises(ValueError):
            lib.save(self.root,items(lib.EU,[bytes(changed)]),con=True)
        self.assertEqual(lib.pointer(self.root),current)
        dest = self.root.parent/"recovered"/"Universal"
        recovered = lib.read(dest,lib.recover(self.root,first,dest))
        self.assertEqual(lib.con_slot(recovered,con)[P+88],18)
        self.assertEqual(lib.pointer(self.root),current)

    def test_migrate_both_regions_and_legacy(self):
        originals = {}
        for code, path, legacy in lib.sources(self.root):
            with patch.dict(os.environ, RTA_CONTENT_HASH="" if legacy else DIGEST):
                generation = saves.publish(path, items(code, [sample()]*5))
            if legacy:
                (path/generation/"format").unlink()
            originals[path] = (generation, (path/generation/"002.sav").read_bytes())
        self.session()
        first = lib.pointer(self.root)
        book = self.book()
        self.assertEqual(len(book["heroes"]), 20)
        self.assertEqual(len(book["runs"]), 20)
        self.assertEqual(lib.prepare(self.root), first)
        self.assertEqual(len(list((self.root/"Backups").glob("*/*/002.sav"))), 4)
        for path, (generation, raw) in originals.items():
            self.assertEqual(lib.pointer(path), generation)
            self.assertEqual((path/generation/"002.sav").read_bytes(), raw)
        view = lib.manage(self.root, "list")
        last = view["runs"][-1]["id"]
        lib.manage(self.root, "continue", last, first)
        self.assertEqual(self.book()["visible"], [last.split("/")[0]]+[None]*4)
        with self.assertRaisesRegex(ValueError, "changed"):
            lib.manage(self.root, "create", "", first)

    def test_regions_and_manual_transfer(self):
        lib.save(self.root, items(lib.US, [sample()]))
        identity = self.book()["runs"][self.book()["visible"][0]]["party"]
        for turn, game in enumerate(["rta-eu-101", "rta", "rta-eu-101", "rta"]):
            dest = self.home/("portable path "+str(turn))/"Reborn/Universal"
            shutil.copytree(self.root, dest)
            self.root = dest
            self.session(game)
            card = saves.load(dest)
            with contextlib.redirect_stdout(io.StringIO()):
                files = []
                self.assertFalse(mc.check_card("RTA", card, files))
            code = lib.REGIONS[game]
            config, slots = lib.split(files, code)
            data = bytearray(slots[0])
            self.assertEqual(data[P+88], 18+turn)
            data[P+88] += 1
            data[P+0x130+36] = turn+1
            data[P+0x4b08+2] = turn+3
            struct.pack_into("<I", data, P+0x1330, 1)
            struct.pack_into("<I", data, P+0x43f0, 0)
            raw = mc.make_card(time.localtime(), items=items(code, [bytes(data)]))
            with contextlib.redirect_stderr(io.StringIO()):
                saves.store(dest, raw)
            book = self.book()
            self.assertEqual(book["runs"][book["visible"][0]]["party"], identity)
            self.assertEqual(lib.resume(book, book["visible"][0]), data)

    def test_two_unfinished_campaigns(self):
        book = lib.empty()
        con = bytearray(sample())
        con[:8] = b"act3\0\0\0\0"
        con[0x13418:0x1341c] = b"flag"
        con[P+36:P+40] = b"gate"
        struct.pack_into("<I", con, P+0x1330, 3)
        struct.pack_into("<I", con, P+0x130, 564)
        struct.pack_into("<I", con, P+0x130+72, 40)
        struct.pack_into("<i", con, P+0x130+144, -564)
        struct.pack_into("<I", con, P+0x43f0, 1)
        first = lib.ingest(book, bytes(con), campaign="sim", layout="us")
        hero = book["runs"][first]["party"][0]
        rta = bytearray(sample())
        rta[P:P+lib.HERO] = lib.tagged(book["heroes"][hero])
        self.assertEqual(struct.unpack_from("<I", rta, P+0x130)[0], 40)
        self.assertEqual(struct.unpack_from("<I", rta, P+0x43f0)[0], 0)
        self.assertEqual(struct.unpack_from("<i", rta, P+0x130+72)[0], -564)
        # Remove the second shared item, then acquire a different quest item.
        struct.pack_into("<I", rta, P+0x130+72, 565)
        rta[P+36:P+68] = bytes(32)
        rta[P+88] = 27
        rta[P+0x4b08+2] = 5
        struct.pack_into("<I", rta, P+228, 100)
        struct.pack_into("<I", rta, P+0x130, 42)
        second = lib.ingest(book, rta)
        book["visible"][0] = second
        lib.commit(self.root, book, "")
        book = self.book()
        with self.assertRaisesRegex(ValueError, "layout"):
            lib.resume(book, first, "sim", "eu")
        restored = bytearray(lib.resume(book, first, "sim", "us"))
        self.assertEqual(restored[P+88], 27)
        self.assertEqual(restored[P+0x4b08+2], 5)
        self.assertEqual(restored[P+36:P+40], b"gate")
        self.assertEqual(restored[0x13418:0x1341c], b"flag")
        self.assertEqual(struct.unpack_from("<I", restored, P+228)[0], 100)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x130)[0], 564)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x130+72)[0], 42)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x1330)[0], 2)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x43f0)[0], 1)
        restored[P+88] = 35
        lib.ingest(book, restored, first, campaign="sim", layout="us")
        lib.commit(self.root, book, lib.pointer(self.root))
        book = self.book()
        rta[P+88] = 35
        self.assertEqual(lib.resume(book, second), rta)

    def test_failed_commit_stale_and_recovery(self):
        good = lib.save(self.root, items(lib.US, [sample()]))
        with patch.object(Path, "replace", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                lib.save(self.root, items(lib.US, [sample(19)]))
        self.assertEqual(lib.pointer(self.root), good)
        lib.save(self.root, items(lib.US, [sample(19)]))
        self.assertEqual(len(self.book()["heroes"]), 1)
        with patch.dict(os.environ, RTA_LIBRARY_SESSION=lib.identifier(), RTA_LIBRARY_BASE=good):
            with self.assertRaisesRegex(ValueError, "Another session"):
                lib.save(self.root, items(lib.US, [sample()]))
        bad = lib.pointer(self.root)
        (self.root/bad/"library.json").write_bytes(b"broken")
        with self.assertRaises(ValueError):
            lib.prepare(self.root)
        destination = self.home/"restored/Universal"
        with patch.dict(os.environ, clear=True):
            v = saves.recover_copy(self.root, good, destination)
        self.assertEqual(len(lib.read(destination, v)["heroes"]), 1)
        self.assertEqual(lib.pointer(self.root), bad)

    def test_unknown_content_and_schema(self):
        version = lib.save(self.root, items(lib.US, [sample()]))
        with patch.dict(os.environ, RTA_CONTENT_HASH=lib.sha(b"missing")):
            with self.assertRaises(ValueError):
                lib.prepare(self.root)
        path = self.root/version
        data = json.loads((path/"library.json").read_bytes())
        data["schema"] = 99
        payload = json.dumps(data).encode()
        (path/"library.json").write_bytes(payload)
        (path/"library.sha256").write_text(lib.sha(payload))
        with self.assertRaisesRegex(ValueError, "Unsupported"):
            lib.prepare(self.root)
        self.assertEqual(lib.pointer(self.root), version)

    def test_lineage_upgrade_preserves_existing_characters(self):
        lib.save(self.root, items(lib.US, [sample(), sample()]))
        book = self.book()
        card = lib.projection(book)
        for entry in book["heroes"].values():
            entry.pop("lineage")
        payload = json.dumps(book).encode()
        old = saves.publish(self.root, card, library=payload)
        upgraded = lib.prepare(self.root)
        self.assertNotEqual(old, upgraded)
        self.assertEqual(lib.prepare(self.root), upgraded)
        self.assertEqual((self.root/old/"library.json").read_bytes(), payload)
        after = self.book()
        self.assertEqual(lib.projection(after), card)
        self.assertEqual(after["runs"], book["runs"])
        for hero, entry in after["heroes"].items():
            self.assertEqual(entry.pop("lineage"), hero)
            self.assertEqual(entry, book["heroes"][hero])

    def test_lineage_survives_nested_duplicates_and_regional_save(self):
        version = lib.save(self.root, items(lib.US, [sample()]))
        founder = next(iter(self.book()["heroes"]))
        current = founder
        for _ in range(2):
            rows = lib.manage(self.root, "list")["runs"]
            selection = next(r["id"] for r in rows if r["id"].endswith("/"+current))
            version = lib.manage(self.root, "duplicate", selection, version)["version"]
            current = self.book()["import"]
        self.session("rta-eu-101")
        slot = bytearray(lib.import_slot(self.book(), current))
        slot[:12] = b"hub"+bytes(9)
        slot[P+88] = 27
        lib.save(self.root, items(lib.EU, [slot]))
        self.session()
        heroes = self.book()["heroes"]
        self.assertEqual(len(heroes), 3)
        for key, entry in heroes.items():
            self.assertEqual(entry["lineage"], founder)
            self.assertEqual(lib.tagged(entry)[88], 27 if key == current else 18)

    def test_native_roster_activation(self):
        version = lib.save(self.root, items(lib.US, [sample(), sample(25)]))
        (self.root/version/"roster.txt").unlink()
        self.session("rta-eu-101")
        version = lib.pointer(self.root)
        self.assertEqual(len((self.root/version/"roster.txt").read_bytes().splitlines()), 2)
        with patch.dict(os.environ, RTA_READONLY="1"):
            with self.assertRaises(ValueError):
                lib.manage(self.root, "duplicate", 1, version, native=True)
        latest = lib.manage(self.root, "new", 1, version, native=True)["version"]
        with self.assertRaisesRegex(ValueError, "changed"):
            lib.manage(self.root, "duplicate", 1, version, native=True)
        book = self.book()
        self.assertEqual(lib.import_slot(book, book["import"])[P+88], 25)
        data = bytearray(lib.import_slot(book, book["import"]))
        data[:12] = b"hub"+bytes(9)
        data[P+88] += 1
        saved = lib.save(self.root, items(lib.EU, [data]))
        self.assertNotEqual(saved, latest)
        self.assertEqual(len(self.book()["heroes"]), 2)
        self.assertEqual(len(self.book()["runs"]), 3)
        lib.manage(self.root, "continue", 1, saved, native=True)
        self.assertEqual(lib.resume(self.book(), self.book()["visible"][0])[P+88], 26)

    def test_branch_one_party_member(self):
        slot = bytearray(sample())
        struct.pack_into("<H", slot, 0x6a, 2)
        struct.pack_into("<I", slot, 0x31c, 2)
        pos = P+lib.STRIDE
        slot[pos:pos+lib.HERO] = sample(29)[P:P+lib.HERO]
        v = lib.save(self.root, items(lib.US, [slot]))
        book = self.book()
        rows = lib.manage(self.root, "list")["runs"]
        self.assertEqual(len(rows), 2)
        lib.manage(self.root, "duplicate", rows[1]["id"], v)
        after = self.book()
        self.assertEqual(book["runs"], after["runs"])
        self.assertEqual(len(after["heroes"]), 3)
        self.assertEqual(lib.import_slot(after, after["import"])[P+88], 29)

    def test_stale_slot_cannot_undo_gains(self):
        book = lib.empty()
        a = lib.ingest(book, sample())
        b = lib.ingest(book, lib.resume(book, a))
        book["visible"][:2] = [a,b]
        lib.commit(self.root, book, "")
        self.session()
        updated, stale = bytearray(lib.resume(book, a)), bytearray(lib.resume(book, b))
        updated[P+88] = 24
        version = lib.save(self.root, items(lib.US, [updated, stale]))
        stale[0x13418] = 1
        with self.assertRaisesRegex(ValueError, "older character"):
            lib.save(self.root, items(lib.US, [updated, stale]))
        self.assertEqual(lib.pointer(self.root), version)
        self.assertEqual(lib.resume(self.book(), b)[P+88], 24)

    def test_new_create_duplicate(self):
        v = lib.save(self.root, items(lib.US, [sample()]))
        first = self.book()["visible"][0]
        selection = lib.manage(self.root, "list")["runs"][0]["id"]
        lib.manage(self.root, "new", selection, v)
        self.session()
        updated = bytearray(lib.split(lib.projection(self.book()), lib.US)[1][0])
        self.assertEqual(lib.area(updated), "gameComplete")
        updated[P+88] = 21
        updated[:12] = b"abc"+bytes(9)
        v = lib.save(self.root, items(lib.US, [updated]))
        book = self.book()
        self.assertEqual(len(book["runs"]), 2)
        self.assertEqual(len(book["heroes"]), 1)
        self.assertEqual(lib.resume(book, first)[:3], b"hub")
        self.assertEqual(lib.resume(book, first)[P+88], 21)
        v = lib.manage(self.root, "duplicate", selection, v)["version"]
        clone = self.book()["import"]
        self.assertNotIn(clone, book["runs"][first]["party"])
        self.assertEqual(len(self.book()["heroes"]), 2)
        lib.manage(self.root, "create", "", v)
        self.assertFalse(any(self.book()["visible"]))
        self.assertEqual(len(self.book()["runs"]), 2)


if __name__ == "__main__":
    unittest.main()
