"""Offline update tests against the actual release archives."""
import hashlib
import json
import sys
import os
import subprocess
import importlib.util
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parent
OUTPUT = ROOT/"engine/build/release-preview" if os.environ.get("CHAMPIONS_PREPARE_ONLY")=="1" else ROOT
spec = importlib.util.spec_from_file_location("updates", ROOT/"Linux/updates.py")
updates = importlib.util.module_from_spec(spec)
spec.loader.exec_module(updates)
tag = "v"+(ROOT/"VERSION").read_text().strip()
data = (OUTPUT/updates.ASSET).read_bytes()
info = dict(tag_name=tag, draft=False, prerelease=False, assets=[
    dict(name="Champions-Setup.zip"), dict(name=updates.ASSET, digest="sha256:"+hashlib.sha256(data).hexdigest())])


class Updates(unittest.TestCase):
    def test_selection(self):
        self.assertEqual(updates.select_release(info,"v0.0.0")[0],tag)
        for local in (tag,"v99999.0.0"):
            self.assertIsNone(updates.select_release(info,local))
        self.assertGreater(updates.version("v1.10.0"),updates.version("v1.9.0"))
        for props in (dict(draft=True), dict(prerelease=True), dict(tag_name="v1.2.3-beta")):
            self.assertIsNone(updates.select_release(dict(info,**props),"v0.0.0"))
        with self.assertRaises(ValueError):
            updates.select_release(dict(info,assets=[]),"v0.0.0")

    def test_player_entry_points(self):
        # Build scripts and the Linux bridge are internal dependencies.
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as win, tarfile.open(OUTPUT/updates.ASSET) as linux:
            prefix = "Champions-Reborn/"
            endings = (".exe", ".cmd", ".bat", ".sh")
            self.assertEqual([n for n in win.namelist() if "/" not in n and n.lower().endswith(endings)],
                             ["ChampionsReborn.exe"])
            self.assertEqual([n for n in linux.getnames() if n.startswith(prefix) and
                              n.count("/") == 1 and n.lower().endswith(endings)], [prefix+"Champions.sh"])
            self.assertEqual(win.read("ChampionsReborn.exe")[:2], b"MZ")
            self.assertTrue(linux.getmember(prefix+"Champions.sh").mode & 0o100)
            self.assertLessEqual((OUTPUT/updates.ASSET).stat().st_size,updates.MAX_SETUP_BYTES)
            self.assertLessEqual((OUTPUT/"Champions-Setup.zip").stat().st_size,updates.MAX_SETUP_BYTES)
            art = sorted((ROOT/"Launcher/Art").glob("*.png"))
            self.assertTrue(art)
            for path in art:
                self.assertEqual(linux.extractfile(prefix+"Launcher/Art/"+path.name).read(),path.read_bytes())
            for name in ("Linux/launcher.py", "Linux/desktop.py", "Linux/scenery.py", "Linux/tools.sh"):
                self.assertGreater(linux.getmember(prefix+name).size, 0)
            source = "Launcher/OnlineRoom.cs"
            self.assertEqual(win.read(source).replace(b"\r\n", b"\n"), linux.extractfile(prefix+source).read())

    def test_linux_portable(self):
        with tarfile.open(OUTPUT/updates.ASSET,"r:gz") as archive:
            prefix = "Champions-Reborn/Linux/"
            bridge = archive.getmember(prefix+"Bridge")
            self.assertTrue(bridge.mode & 0o100)
            self.assertEqual(archive.extractfile(bridge).read(4), b"\x7fELF")
            lines = archive.extractfile(prefix+"tools.lock").read().decode().splitlines()
            self.assertEqual(lines[0], "@EXPLICIT")
            self.assertGreater(len(lines), 1)
            for line in lines[1:]:
                self.assertRegex(line, r"^https://conda\.anaconda\.org/conda-forge/(linux-64|noarch)/[^/]+#[0-9a-f]{64}$")
            for notice in ("LICENSE.TXT", "THIRD-PARTY-NOTICES.TXT"):
                self.assertGreater(archive.getmember(prefix+"dotnet/"+notice).size, 0)

    def test_licenses(self):
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as windows, tarfile.open(OUTPUT/updates.ASSET,"r:gz") as linux:
            for name in ("LICENSE", "engine/LICENSE", "engine/runtime/src/ipu/NOTICE"):
                expected = (ROOT/name).read_bytes()
                self.assertEqual(windows.read(name), expected)
                self.assertEqual(linux.extractfile("Champions-Reborn/"+name).read(), expected)

    def test_project_config(self):
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as win, tarfile.open(OUTPUT/updates.ASSET) as linux:
            for name in ("project.json","rooms.url.txt"):
                path=ROOT/name
                self.assertEqual(path.is_file(), name in win.namelist())
                self.assertEqual(path.is_file(), "Champions-Reborn/"+name in linux.getnames())
                if path.is_file():
                    self.assertEqual(path.read_bytes(),win.read(name))
                    self.assertEqual(path.read_bytes(),linux.extractfile("Champions-Reborn/"+name).read())

    def test_unconfigured_updates_never_fetch(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(updates,"fetch") as fetch:
            root=Path(tmp)
            config=root/"project.json"
            for repo in ("", "RecompStation/ChampionsReborn", "../other", "org/repo?x", "org/repo/path"):
                config.write_text(json.dumps(dict(projectId="fork",projectName="Test",updateRepository=repo)))
                with self.assertRaises(ValueError):
                    updates.install_release(root,root,None)
            config.unlink()
            with self.assertRaises(ValueError):
                updates.install_release(root,root,None)
            config.write_text(json.dumps(dict(projectId="fork",projectName="Test",updateRepository="org/repo")))
            (root/".git").mkdir()
            with self.assertRaises(ValueError):
                updates.install_release(root,root,None)
            fetch.assert_not_called()

    def test_wrong_project_before_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            (root/"project.json").write_text(json.dumps(dict(projectId="fixture-fork",projectName="Fork",updateRepository="test/fork")))
            (root/"VERSION").write_text("0.0.0")
            iso=root/"test.iso"
            iso.touch()
            with patch.object(updates,"fetch",side_effect=[json.dumps(info),data]) as fetch, patch.object(updates.subprocess,"run") as run:
                with self.assertRaisesRegex(ValueError,"different project"):
                    updates.install_release(root,root,iso)
                run.assert_not_called()
                self.assertFalse((root/".updates/current").exists())
                self.assertIn("/repos/test/fork/",fetch.call_args_list[0].args[0])
                self.assertIn("/test/fork/releases/",fetch.call_args_list[1].args[0])

    def test_fork_preflight(self):
        sys.path.insert(0,str(ROOT/"Linux"))
        try:
            from project_package import settings
            with tempfile.TemporaryDirectory() as tmp:
                root=Path(tmp)
                self.assertEqual(settings(root),[])
                (root/"rooms.url.txt").write_text("wss://rooms.example.org/rooms")
                with self.assertRaises(ValueError):settings(root)
                (root/".git").mkdir()
                config=root/"project.json"
                config.write_text(json.dumps(dict(projectId="fork",projectName="Test",updateRepository="org/repo")))
                with patch.object(subprocess,"run") as git:
                    git.return_value.stdout="https://github.com/another/project.git"
                    with self.assertRaises(ValueError):settings(root)
                    git.return_value.stdout="git@github.com:org/repo.git"
                    self.assertEqual(settings(root),["project.json","rooms.url.txt"])
        finally:
            sys.path.pop(0)

    def test_setup_dependencies(self):
        # Both setups build from source on a cache miss. Catch new modules
        # and headers omitted from the shared hand-maintained manifest.
        required = {"VERSION", "CHANGELOG.md", "Launcher/ConRegions.delta",
                    "engine/host/main.cpp", "engine/host/campaign_lump.hpp"}
        for folder, pattern in (("engine/runtime/include/ps2", "rta_*.hpp"),
                                ("engine/scripts", "con_*.py"), ("engine/scripts", "rta_*.py")):
            required.update(p.relative_to(ROOT).as_posix() for p in (ROOT/folder).glob(pattern))
        required.discard("engine/scripts/rta_content.py")  # Generated loader checked below.
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as win, tarfile.open(OUTPUT/updates.ASSET) as linux:
            for name in sorted(required):
                expected = (ROOT/name).read_bytes()
                self.assertEqual(win.read(name), expected, name)
                if name.endswith((".py", ".md")):
                    expected = expected.replace(b"\r\n", b"\n")
                self.assertEqual(linux.extractfile("Champions-Reborn/"+name).read(), expected, name)

    def test_content_integrity(self):
        sys.path.insert(0,str(ROOT/"engine/scripts"))
        try:
            import rta_content as content
        finally:
            sys.path.pop(0)
        reference, expected, loader = content.distribution(ROOT/"Content")
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as win, tarfile.open(OUTPUT/updates.ASSET) as linux:
            prefix = "Champions-Reborn/"
            for names, read, script in (
                (win.namelist(), win.read, loader),
                ([p[len(prefix):] for p in linux.getnames()],
                 lambda path: linux.extractfile(prefix+path).read(), loader.replace(b"\r\n",b"\n"))):
                self.assertEqual([p for p in names if p.startswith("Content/")],["Content/Reborn.pak"])
                pack = read("Content/Reborn.pak")
                self.assertEqual(pack,expected)
                self.assertEqual(content.gameplay_hash(content.decode_pack(pack)),reference)
                self.assertEqual(read("engine/scripts/rta_content.py"),script)
                with tempfile.TemporaryDirectory() as directory:
                    root = Path(directory)
                    runner = root/"loader.py"
                    runner.write_bytes(script)
                    for module in ("rta_skill_trees.py","rta_pack_art.py"):
                        (root/module).write_bytes(read("engine/scripts/"+module))
                    binary = root/"test-runtime"
                    binary.write_bytes(b"RTA_CONTENT_V1 RTA_ITEMS_V1 RTA_SHOPS_V3 RTA_CLASSES_V2 "
                                       b"RTA_UNASSIGNED_V1 RTA_GROUPS_V1 RTA_LINKS_V1 RTA_RULES_V2 "
                                       b"RTA_RULES_V1 RTA_RANKS_V1 RTA_COMPANIONS_V2 RTA_RECIPES_V1 "
                                       b"RTA_PASSIVES_V1 RTA_SKILL_CAP128_V2 RTA_TREES_V1 RTA_SKILLS_V2")
                    target = root/"Reborn.pak"
                    for game in ("rta","rta-eu-101"):
                        for payload,status in [(pack,"official"),(content.encode_pack(b"1|test.gold,1,2"),"modified"),
                                               (pack[:-1],None),(None,None)]:
                            if payload is None:
                                target.unlink()
                            else:
                                target.write_bytes(payload)
                            result = subprocess.run([sys.executable,"-I","-B",runner,root,game,root/"Progress",binary],
                                                    capture_output=True,text=True)
                            if status:
                                self.assertEqual(result.returncode,0,result.stderr)
                                self.assertEqual(result.stdout.split()[2],status)
                                if status=='official':
                                    gameplay,names=content.split_names(content.decode_pack(pack))
                                    self.assertEqual(result.stdout.split(),[reference,gameplay.decode(),status]+([names] if names else []))
                            else:
                                self.assertNotEqual(result.returncode,0)
                                self.assertIn("Repair content packs",result.stderr)
                                subprocess.run([sys.executable,"-I","-B",runner,"--repair",root,reference],
                                               capture_output=True,check=True)
                                self.assertEqual(target.read_bytes(),pack)

    def test_shared_engine_payload(self):
        # The two installers must both support a clean compile without
        # relying on an older installation to supply missing headers.
        headers = (ROOT/"engine/runtime/include").rglob("*.hpp")
        paths = [p.relative_to(ROOT).as_posix() for p in headers]
        paths += ["engine/tests/renderer.cpp", "engine/tests/frame_audit.py",
                  "engine/scripts/rta_saves.py","engine/scripts/rta_campaigns.py",
                  "engine/scripts/rta_assets.py","engine/tools/native_assets.cpp"]
        for pattern in ("scripts/con_*.py","tools/campaign_*.hpp"):
            paths.extend(p.relative_to(ROOT).as_posix() for p in (ROOT/"engine").glob(pattern))
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as win, tarfile.open(OUTPUT/updates.ASSET) as linux:
            for name in paths:
                expected = (ROOT/name).read_bytes()
                self.assertEqual(win.read(name), expected, name)
                self.assertEqual(linux.extractfile("Champions-Reborn/"+name).read(),
                                 expected.replace(b"\r\n", b"\n") if name.endswith(".py") else expected, name)

    def test_windows(self):
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as z:
            self.assertEqual(z.read("ChampionsReborn.exe"),(OUTPUT/"Launcher/release/ChampionsReborn.exe").read_bytes())
            for path in ["VERSION","Launcher/Updates.cs","Build-RTA.ps1"]:
                self.assertEqual(z.read(path),(ROOT/path).read_bytes())

    def test_linux_rebuild_commands(self):
        import os
        import sys
        with tempfile.TemporaryDirectory() as tmp, patch.object(sys, "path", sys.path.copy()), \
                patch.dict(sys.modules, {"updates": updates}), patch.dict(os.environ, {"XDG_DATA_HOME":tmp}):
            root = Path(tmp)/"stage"
            updates.unpack(OUTPUT/updates.ASSET, root)
            spec = importlib.util.spec_from_file_location("launcher", root/"Linux/launcher.py")
            launcher = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(launcher)
            iso = root/"test.iso"
            iso.touch()
            exe = root/"engine/build/native-rta/ps2run"
            exe.parent.mkdir(parents=True)
            exe.touch()
            exe.chmod(0o755)
            self.assertTrue((root/"engine/scripts/rta_build.py").is_file())
            for flag, extra in [("--rebuild", []), ("--clean-rebuild", ["--clean"])]:
                with patch.object(launcher,"detect",return_value=launcher.rta_profile.catalog()[0]), \
                        patch.object(sys,"argv",["launcher.py",str(iso),"--build-only",flag]), \
                        patch.object(os,"umask"), patch.object(launcher.subprocess,"run") as command:
                    self.assertEqual(launcher.main(),0)
                    command.assert_called_once()
                    self.assertEqual(command.call_args.args,([sys.executable,"-I","scripts/rta_build.py",
                                                           str(iso.resolve()),*extra],))
                    kwargs=command.call_args.kwargs
                    self.assertEqual(kwargs["cwd"],root/"engine")
                    self.assertIs(kwargs["check"],True)
                    self.assertEqual(kwargs["env"]["RTA_FULL_CONTENT"],"1" if extra else "0")
                    (launcher.DATA/"full-content.txt").write_text("1")

    def test_unsafe_tar(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp)/"bad.tar.gz"
            with tarfile.open(archive,"w:gz") as out:
                out.addfile(tarfile.TarInfo("Champions-Reborn/../escape"))
            with self.assertRaises(ValueError):
                updates.unpack(archive,Path(tmp)/"stage")

    @unittest.skipUnless((updates.project(ROOT) or ("",""))[1],"Offline package has no update source")
    def test_install(self):
        import json
        def build(args,check):
            folder=Path(args[0]).parent
            self.assertIn('--build-only',args)
            self.assertEqual((folder/'Linux/updates.py').read_bytes(),(ROOT/'Linux/updates.py').read_bytes().replace(b'\r\n',b'\n'))
            exe=folder/"engine/build/native-rta/ps2run"
            exe.parent.mkdir(parents=True, exist_ok=True)
            exe.touch()
            exe.chmod(0o700)
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            (root/"VERSION").write_text("0.0.0")
            (root/"project.json").write_bytes((ROOT/"project.json").read_bytes())
            marker=root/".updates/current"
            marker.parent.mkdir()
            marker.write_text("previous")
            iso=root/"test.iso"
            iso.touch()
            for package,action in [(b"damaged",build),(data,OSError("failed build")),(data,build)]:
                with patch.object(updates,"fetch",side_effect=[json.dumps(info),package]),patch.object(updates.subprocess,"run",side_effect=action):
                    if package!=data or action!=build:
                        with self.assertRaises((ValueError,OSError)):
                            updates.install_release(root,root,iso)
                        self.assertEqual(marker.read_text(),"previous")
                    else:
                        folder=updates.install_release(root,root,iso)
                        self.assertEqual(marker.read_text(),folder.name)
                        self.assertTrue(iso.exists())


if __name__ == "__main__":
    unittest.main()
