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

    def test_upgrade(self):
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
