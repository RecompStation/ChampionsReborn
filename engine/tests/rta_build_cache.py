"""Exercise staged upgrades without a compiler, game data or user saves."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_build as cache


class Incremental(unittest.TestCase):
    def test_campaign_cache_does_not_retranslate_rta(self):
        changed={"scripts/rta_build.py","scripts/con_cache.py","scripts/rta_con_select.py","scripts/update_cleanup.py"}
        self.assertFalse(cache.translation_changed(changed))
        self.assertTrue(cache.translation_changed(changed | {"scripts/rta_profile.py"}))

    def test_staged_library_reuse(self):
        import struct
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            engine = base/".updates"/("b"*32)/"engine"
            src = base/"engine"/"games"/"rta"
            dst = engine/"games"/"rta"
            src.mkdir(parents=True)
            dst.mkdir(parents=True)
            (dst/"native.idx").write_bytes(bytes(53))
            p = src/"native.pack"
            digest = "A"*64
            p.write_bytes(cache.CONTENT_FORMAT + bytes.fromhex(digest) + struct.pack("<QII",57,1,0) +
                          b"a"+struct.pack("<QQII",1,56,1,0))
            info = p.stat()
            cache.write_json(src/"native.pack.json", dict(disc=digest,format=cache.CONTENT_FORMAT.decode(),
                             full=False,clips=3,metadata=1,size=info.st_size,modified=info.st_mtime_ns))
            with patch.object(cache,"ENGINE",engine), patch.dict(cache.os.environ,{"RTA_FULL_CONTENT":"0","RTA_CONTENT":"1"}):
                cache.import_content(None,dict(game="rta",sha256=digest))
            linked = dst/"native.pack"
            self.assertTrue(p.samefile(linked))
            self.assertFalse(cache.content_valid(linked,"B"*64))
            linked.unlink()
            linked.write_bytes(p.read_bytes()[:-1])
            self.assertFalse(cache.content_valid(linked,digest))
            self.assertTrue(cache.content_valid(p,digest))

    def test_bundle(self):
        import rta_components as kit
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in kit.FILES:
                (folder/name).write_bytes(b"test")
            bundle = folder/"bundle"
            kit.store(bundle, "native", folder, folder/kit.LIB)
            self.assertTrue(kit.valid(bundle, "native"))
            self.assertFalse(kit.valid(bundle, "other"))
            (bundle/kit.LIB).write_bytes(b"damage")
            self.assertFalse(kit.valid(bundle, "native"))

    def test_disc_switch(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            profiles = [{"size":1, "sha256":letter*64} for letter in "AB"]
            with patch.object(cache.rta_profile, "identify", side_effect=profiles) as identify, \
                 patch.object(cache.rta_profile, "catalog", return_value=profiles):
                for letter in "AB":
                    (root/letter).write_bytes(letter.encode())
                for i in (0,1,0,1):
                    self.assertEqual(cache.select_profile(root/"AB"[i],root,False),profiles[i])
                self.assertEqual(identify.call_count,2)

    def test_unknown_vu_image(self):
        import rta_vu
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root/"elf").write_bytes(b"short")
            for game in (*rta_vu.OFFSETS,"unknown"):
                self.assertFalse(rta_vu.recover(game,root/"elf",root))
            self.assertFalse(list(root.glob("vu*")))

    def test_iso_recheck(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            iso = root/"game.iso"
            iso.write_bytes(b"abc")
            profile = {"size":3, "sha256":"B"*64}
            with patch.object(cache.rta_profile, "catalog", return_value=[profile]), \
                    patch.object(cache.rta_profile, "identify", return_value=profile) as identify:
                cache.select_profile(iso,root,False)
                cache.select_profile(iso,root,False)
                identify.assert_called_once_with(iso)
                cache.select_profile(iso,root,True)
                iso.write_bytes(b"modified")
                cache.select_profile(iso,root,False)
                self.assertEqual(identify.call_count,3)

    def test_prune(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            live, stale, other, source = [root/("b-"+c*8) for c in "abcd"]
            for tree in (live, stale, other, source):
                tree.mkdir()
                if tree != other:
                    cache.write_json(tree/cache.OWNER, {"dir": tree.name})
            iso = source/"game.iso"
            iso.write_bytes(b"iso")
            pointer = root/"rta-eu-101.json"
            pointer.write_text("{")
            cache.prune_cache(root, iso)
            self.assertTrue(stale.exists())
            cache.write_json(pointer, {"dir": live.name})
            cache.prune_cache(root, iso)
            self.assertFalse(stale.exists())
            self.assertTrue(live.exists() and other.exists() and iso.exists())

    def test_native_index(self):
        import rta_index
        with tempfile.TemporaryDirectory() as temp, patch.object(rta_index.rta_assets, "Disc") as disc:
            folder = Path(temp)
            iso = folder/"game.iso"
            index = folder/"native.idx"
            rta_index.index(iso, folder, "aa"*32)
            first = index.read_bytes()
            self.assertEqual(first, rta_index.MAGIC + bytes.fromhex("aa"*32) + bytes(12))
            rta_index.index(iso, folder, "aa"*32)
            self.assertEqual(disc.call_count, 1)
            index.write_bytes(first[:-1])
            rta_index.index(iso, folder, "aa"*32)
            self.assertEqual(index.read_bytes(), first)
            rta_index.index(iso, folder, "bb"*32)
            self.assertEqual(disc.call_count, 3)
            self.assertEqual(index.read_bytes()[8:40], bytes.fromhex("bb"*32))

    @patch("rta_index.rta_assets.Disc")
    def test_upgrade(self, disc):
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp)
            stage = base/".updates"/("a"*32)
            iso = base/"game.iso"
            iso.write_bytes(b"iso")
            profile = {"game":"rta", "boot":"BOOT", "sha256":"A"*64, "label":"Test"}
            calls = []

            def compile_game(args, cwd, env, check):
                calls.append((cwd, env.get("RTA_REUSE")))
                disc = cwd/"games/rta/disc"
                native = cwd/"build/native-rta"
                generated = cwd/"generated/rta"
                for folder in (disc, native, generated):
                    folder.mkdir(parents=True, exist_ok=True)
                for path in (disc/"BOOT", disc/"SYSTEM.CNF", native/"build.ninja", generated/"units.hpp"):
                    path.touch()
                exe = native/cache.RUNNER
                exe.write_bytes((cwd/"host/test.cpp").read_bytes())
                exe.chmod(0o755)

            for root in (base, stage):
                (root/"engine/host").mkdir(parents=True)
                for name in ("profiles.json","CMakeLists.txt","host/test.cpp"):
                    (root/"engine"/name).write_bytes(b"old")
            runner = Path("engine/build/native-rta")/cache.RUNNER
            with patch.object(cache, "ENGINE", base/"engine"), patch.object(cache,"WINDOWS",False), \
                    patch.object(cache, "select_profile", return_value=profile), \
                    patch.object(cache.rta_profile, "verify_boot"), \
                    patch.object(subprocess, "run", side_effect=compile_game) as run:
                cache.build(iso)
                self.assertTrue((base/"engine/games/rta/native.idx").is_file())
                work = calls[0][0]
                stamp = (work/"host/test.cpp").stat().st_mtime_ns
                cache.ENGINE = stage/"engine"
                cache.build(iso)
                self.assertEqual(calls, [(work,None), (work,"1")])
                self.assertEqual(stamp,(work/"host/test.cpp").stat().st_mtime_ns)
                (stage/"engine/host/test.cpp").write_bytes(b"new")
                cache.build(iso)
                self.assertEqual(calls[-1], (work,"1"))
                self.assertEqual((stage/runner).read_bytes(),b"new")
                self.assertEqual((base/runner).read_bytes(),b"old")
                (stage/"engine/profiles.json").write_bytes(b"changed")
                cache.build(iso)
                self.assertEqual(calls[-1], (work,None))
                (work/cache.OWNER).unlink()  # existing installation
                with patch.object(subprocess, "run", side_effect=subprocess.CalledProcessError(1,"build")):
                    with self.assertRaises(subprocess.CalledProcessError):
                        cache.build(iso,clean=True)
                self.assertEqual(list(work.parent.glob("b-*")), [work])
                cache.build(iso,clean=True)
                self.assertFalse(work.exists())
                self.assertNotEqual(calls[-1][0],work)
                fresh = calls[-1][0]
                (fresh/"generated/rta/units.hpp").write_bytes(b"corrupt")
                cache.build(iso)
                self.assertNotEqual(calls[-1][0],fresh)
                self.assertFalse(fresh.exists())
                run.side_effect = subprocess.CalledProcessError(1,"build")
                with self.assertRaises(subprocess.CalledProcessError):
                    cache.build(iso)
                self.assertEqual((stage/runner).read_bytes(),b"new")
                self.assertEqual((base/runner).read_bytes(),b"old")


if __name__ == "__main__":
    unittest.main()
