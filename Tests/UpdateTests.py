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

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT/"engine/build/release-preview" if os.environ.get("CHAMPIONS_PREPARE_ONLY")=="1" else ROOT
spec = importlib.util.spec_from_file_location("updates", ROOT/"Linux/updates.py")
updates = importlib.util.module_from_spec(spec)
spec.loader.exec_module(updates)
tag = "v"+(ROOT/"VERSION").read_text().strip()
data = (OUTPUT/updates.ASSET).read_bytes()
info = dict(tag_name=tag, draft=False, prerelease=False, assets=[
    dict(name="Champions-Setup.zip"), dict(name=updates.ASSET, digest="sha256:"+hashlib.sha256(data).hexdigest())])


class TrialCleanup(unittest.TestCase):
    def test_cleanup_scope(self):
        sys.path.insert(0, str(ROOT/"engine/tests"))
        try:
            from trial_artifacts import trial_directory
        finally:
            sys.path.pop(0)
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp)
            fixture = build/"kelethin-playtest"
            fixture.mkdir()
            with trial_directory(build, "kelethin-") as success:
                (success/"capture").touch()
            self.assertFalse(success.exists())
            with self.assertRaises(AssertionError):
                with trial_directory(build, "kelethin-") as failed:
                    (failed/"run.log").touch()
                    raise AssertionError("simulated failure")
            with trial_directory(build, "travel-", keep=True) as kept:
                (kept/"run.log").touch()
            with trial_directory(build, "road-", preserve=("Universal",)) as road:
                (road/"Universal").mkdir()
                (road/"Universal/current").touch()
                (road/"capture").touch()
            self.assertTrue((road/"Universal/current").exists())
            self.assertFalse((road/"capture").exists())
            self.assertTrue(fixture.exists())
            self.assertTrue((failed/"run.log").exists())
            self.assertTrue((kept/"run.log").exists())


class UpdateRetention(unittest.TestCase):
    def setUp(self):
        sys.path.insert(0,str(ROOT/"engine/scripts"))
        try:
            import update_cleanup
            self.policy = update_cleanup
        finally:
            sys.path.pop(0)
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        (self.base/"project.json").write_bytes((ROOT/"project.json").read_bytes())
        self.folder = self.base/".updates"
        self.folder.mkdir()

    def stage(self, number, windows=True, complete=True):
        path = self.folder/f"{number:032x}"
        path.mkdir()
        (path/"project.json").write_bytes((self.base/"project.json").read_bytes())
        (path/"VERSION").write_text(f"0.4.{number}")
        (path/("ChampionsReborn.exe" if windows else "Champions.sh")).touch()
        if complete:
            build = path/"engine/build/native-rta-eu-101"
            build.mkdir(parents=True)
            (build/("ps2run.exe" if windows else "ps2run")).touch()
        return path

    def test_legacy_windows(self):
        stages = [self.stage(i) for i in range(1,8)]
        current = stages[-1]
        (self.folder/"current").write_text(current.name)
        shared = self.base/".rta-build/native.pack"
        shared.parent.mkdir()
        shared.write_bytes(b"shared")
        os.link(shared,stages[0]/"engine/native.pack")
        self.policy.cleanup(current,True)
        self.policy.cleanup(current,True)
        self.assertEqual([s for s in stages if s.exists()],stages[-2:])
        self.assertEqual(shared.read_bytes(),b"shared")

    def test_recorded_linux_and_failed_attempt(self):
        old,previous,unused,current = [self.stage(i,False) for i in (1,2,3,4)]
        (self.folder/"current").write_text(current.name)
        (current/".previous").write_text(previous.name)
        interrupted = self.folder/("e"*32)
        interrupted.mkdir()
        (interrupted/".pending").write_text(current.name)
        (interrupted/"download.tar.gz").touch()
        self.policy.cleanup(current,False)
        self.assertFalse(any(p.exists() for p in (old,unused,interrupted)))
        self.assertTrue(previous.exists() and current.exists())

    def test_defer_and_retry(self):
        old,previous,current = [self.stage(i) for i in (1,9,11)]
        failed = self.stage(10,complete=False)
        (self.folder/"current").write_text(current.name)
        source = old/"engine/build/con-assets/rta/con-us/current"
        source.parent.mkdir(parents=True)
        source.touch()
        self.policy.cleanup(previous,True)
        self.assertTrue(failed.exists())
        self.policy.cleanup(current,True)
        self.assertTrue(source.exists() and previous.exists())
        self.assertFalse(failed.exists())
        shared = self.base/".rta-build/con-assets/rta/con-us/current"
        shared.parent.mkdir(parents=True)
        shared.touch()
        with patch.object(self.policy,"in_use",return_value=True):
            self.policy.cleanup(current,True)
        self.assertTrue(old.exists())
        self.policy.cleanup(current,True)
        self.assertFalse(old.exists())
        self.assertTrue(shared.exists() and previous.exists())

    def test_skip_unknown_or_unsafe(self):
        user,foreign,unknown,old,previous,current = [self.stage(i) for i in range(6)]
        (user/"engine/user.iso").touch()
        (foreign/"project.json").write_text("{}")
        (unknown/"custom").mkdir()
        (self.folder/"current").write_text(current.name)
        (current/".previous").write_text("../outside")
        self.policy.cleanup(current,True)
        self.assertTrue(old.exists())
        (current/".previous").write_text(previous.name)
        self.policy.cleanup(current,True)
        self.assertFalse(old.exists())
        self.assertTrue(all(p.exists() for p in (user,foreign,unknown,previous,current)))

    def test_first_install_and_failed_first_update(self):
        (self.base/"Champions.sh").touch()
        (self.base/"VERSION").write_text("0.4.1")
        failed = self.stage(2,False,False)
        (failed/".pending").write_text("-")
        unrelated = self.stage(3,False)
        self.policy.cleanup(self.base,False)
        self.assertFalse(failed.exists())
        self.assertTrue(unrelated.exists())
        self.assertTrue((self.base/"Champions.sh").exists())

    def test_missing_build_or_changed_pointer(self):
        old,previous,current = [self.stage(i) for i in (1,2,3)]
        marker = self.folder/"current"
        marker.write_text(current.name)
        def change_active(stage):
            marker.write_text(old.name)
            return True
        with patch.object(self.policy,"safe_tree",side_effect=change_active):
            self.policy.cleanup(current,True)
        self.assertTrue(old.exists())
        marker.write_text(current.name)
        (current/"engine/build/native-rta-eu-101/ps2run.exe").unlink()
        self.policy.cleanup(current,True)
        self.assertTrue(old.exists() and previous.exists())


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
            # Linux uses the exact 128px PNG from the Windows multi-size icon.
            icon = (ROOT/"engine/assets/champions-window.png").read_bytes()
            self.assertTrue(icon in (ROOT/"engine/assets/champions-reborn.ico").read_bytes())
            self.assertTrue(icon in win.read("ChampionsReborn.exe"))
            self.assertEqual(linux.extractfile(prefix+"engine/assets/champions-window.png").read(), icon)
            self.assertTrue(linux.getmember(prefix+"Champions.sh").mode & 0o100)
            self.assertLessEqual((OUTPUT/updates.ASSET).stat().st_size,updates.MAX_SETUP_BYTES)
            self.assertLessEqual((OUTPUT/"Champions-Setup.zip").stat().st_size,updates.MAX_SETUP_BYTES)
            art = sorted((ROOT/"Launcher/Art").glob("*.png"))
            self.assertTrue(art)
            for path in art:
                self.assertEqual(linux.extractfile(prefix+"Launcher/Art/"+path.name).read(),path.read_bytes())
            for name in ("Linux/launcher.py", "Linux/desktop.py", "Linux/scenery.py", "Linux/patch_notes.py", "Linux/tools.sh"):
                self.assertGreater(linux.getmember(prefix+name).size, 0)
            source = "Launcher/OnlineRoom.cs"
            self.assertEqual(win.read(source).replace(b"\r\n", b"\n"), linux.extractfile(prefix+source).read())

    def test_linux_patch_notes(self):
        from unittest.mock import Mock
        with tarfile.open(OUTPUT/updates.ASSET) as archive:
            source=archive.extractfile("Champions-Reborn/Linux/patch_notes.py").read()
        ns={}
        with patch.dict(sys.modules,{"tkinter":Mock(),"scenery":Mock(),"updates":updates}):
            exec(compile(source,"Linux/patch_notes.py","exec"),ns)
        releases=[dict(version=v,date="2027-01-01",sections=[
            dict(category="Improvements",items=["Example"])]) for v in ("1.10.0","1.9.0")]
        parse=ns["parse"]
        self.assertEqual(parse(json.dumps(dict(schema=1,releases=releases))),releases)
        for invalid in (dict(schema=2,releases=releases),dict(schema=1,releases=[]),
                        dict(schema=1,releases=[dict(releases[0],sections=[None])])):
            with self.assertRaises(ValueError):
                parse(json.dumps(invalid))
        notes=object.__new__(ns["PatchNotes"])
        notes.local,notes.patches,notes.message="v1.9.0",releases,""
        notes.button,notes.dot=Mock(),Mock()
        with tempfile.TemporaryDirectory() as folder:
            notes.seen=Path(folder)/"seen"
            notes.badge()
            notes.button.configure.assert_called_with(image=notes.dot,compound="left",style="Selected.TButton")
            notes.seen.write_text(releases[0]["version"])
            notes.badge()
            notes.button.configure.assert_called_with(image="",compound="left",style="TButton")
        notes.text,notes.filter,notes.store,notes.badge=Mock(),Mock(),Mock(),Mock()
        notes.seen=Path("notes-read.txt")
        notes.filter.current.return_value=1
        notes.render()
        lines="".join(call.args[1] for call in notes.text.insert.call_args_list)
        self.assertIn("v1.10.0",lines)
        self.assertNotIn("v1.9.0",lines)
        notes.store.assert_called_once_with(notes.seen,b"1.10.0")

    def test_linux_update_dialog_focus(self):
        # Exercise the shipped animation without a display or system Tk.
        from unittest.mock import Mock
        with tarfile.open(OUTPUT/updates.ASSET) as archive:
            source = archive.extractfile("Champions-Reborn/Linux/scenery.py").read()
        namespace = {}
        with patch.dict(sys.modules, {"tkinter": Mock()}):
            exec(compile(source, "Linux/scenery.py", "exec"), namespace)
        scene = object.__new__(namespace["Scenery"])
        scene.canvas = canvas = Mock()
        scene.scene, scene.phase, scene.sparks = 0, 0, []
        canvas.winfo_viewable.return_value = True
        canvas.focus_displayof.side_effect = [KeyError("__tk__messagebox"), None, canvas]
        scene.animate()
        self.assertEqual(scene.phase, 0)
        canvas.after.assert_called_once_with(500, scene.animate)
        canvas.after.call_args.args[1]()
        self.assertEqual(scene.phase, 0)
        canvas.after.call_args.args[1]()
        self.assertGreater(scene.phase, 0)
        canvas.after.assert_called_with(60, scene.animate)

    def test_linux_desktop_auto_update(self):
        import queue
        from unittest.mock import Mock
        tk = Mock()
        with tarfile.open(OUTPUT/updates.ASSET) as archive:
            source = archive.extractfile("Champions-Reborn/Linux/desktop.py").read()
        namespace = {}
        with patch.dict(sys.modules, {"tkinter": tk, "scenery": Mock()}):
            exec(compile(source, "Linux/desktop.py", "exec"), namespace)
        desktop = namespace["Desktop"]
        # The same visual settings page must release its scrollbar as the
        # launcher expands and regain it when the window shrinks again.
        page=namespace["OptionPage"](*[Mock() for _ in range(6)])
        page.body.winfo_reqwidth.return_value=725
        page.body.winfo_reqheight.return_value=500
        layout=Mock(current="Visuals",categories=("Visuals",),pages={"Visuals":page},
                    category_items=list(range(6)),action_rows={page.body:Mock()})
        layout.action_rows[page.body].winfo_reqwidth.return_value=500
        for height in (610,900,610):
            page.scroll.reset_mock()
            desktop.layout_workspace(layout,1080,height,70,47)
            self.assertEqual(page.scroll.place.called,height==610)
            self.assertEqual(page.scroll.place_forget.called,height==900)
            if height==900:
                page.view.yview_moveto.assert_called_with(0)
        with tempfile.TemporaryDirectory() as tmp, patch.object(os, "execvpe") as restart, patch.dict(sys.modules,{"updates":updates}):
            base = Path(tmp).resolve()
            iso = base/"Return to Arms.iso"
            window = Mock()
            window.app.INSTALL_ROOT = base
            window.path.get.return_value = str(iso)
            window.update_checked = window.startup_update = False
            window.auto.get.return_value = True
            window.number = 1
            desktop.check_on_startup(window)  # Missing ISO must not open a picker.
            iso.touch()
            window.number = 2
            desktop.check_on_startup(window)
            window.number = 1
            window.auto.get.return_value = False
            desktop.check_on_startup(window)
            window.start.assert_not_called()
            window.auto.get.return_value = True
            desktop.check_on_startup(window)
            desktop.check_on_startup(window)
            window.start.assert_called_once_with([str(iso), "--update"])

            window.actions = []
            window.installed = "Installed v0.0.0"
            window.required_version = None
            window.build_panel = None
            window.messages = queue.SimpleQueue()
            window.status.get.side_effect = lambda: window.status.set.call_args.args[0]
            for status, code in [("No newer stable version available.", 0), ("Offline", 1)]:
                window.startup_update = True
                window.messages.put(status)
                window.messages.put(code)
                desktop.poll(window)
                self.assertFalse(window.busy)
                restart.assert_not_called()
                tk.messagebox.showerror.assert_not_called()
            # A check without auto-install must only fetch metadata. Both the
            # gold button and Enter call launch() with no arguments.
            window.app.ROOT=base
            (base/"VERSION").write_text("0.0.0")
            (base/"project.json").write_text(json.dumps(dict(projectId="fork",projectName="Test",updateRepository="org/repo")))
            window.auto.get.return_value=False
            window.update_checked=False
            window.start.reset_mock()
            desktop.check_on_startup(window)
            window.start.assert_called_once_with(["--check-update"])
            with patch.object(updates,"fetch",return_value=json.dumps(info)) as fetch:
                desktop.worker(window,["--check-update"])
                desktop.poll(window)
                fetch.assert_called_once()
            window.built=True
            window.edition="USA"
            window.data=base
            desktop.refresh_home(window)
            window.cloud_home.configure.assert_called_with(text="Sign in with Discord\nCloud saves")
            window.primary.configure.assert_called_with(text="Update")
            desktop.launch(window)
            window.start.assert_called_with([str(iso),"--update"])
            window.startup_update=True
            window.messages.put("Download failed")
            window.messages.put(1)
            desktop.poll(window)
            self.assertEqual(window.required_version,tag)
            with patch.object(updates,"fetch",side_effect=TimeoutError):
                desktop.worker(window,["--check-update"])
                desktop.poll(window)
            desktop.refresh_home(window)
            window.primary.configure.assert_called_with(text="\u25b6    Play")
            desktop.launch(window)
            window.start.assert_called_with([str(iso)])
            window.startup_update = True
            window.messages.put(f"Installed {tag}.")
            window.messages.put(0)
            restart.side_effect = SystemExit
            with self.assertRaises(SystemExit):
                desktop.poll(window)
            self.assertEqual(restart.call_args.args[1], ["bash", str(base/"Champions.sh")])
            self.assertEqual(restart.call_args.args[2]["RTA_UPDATED"], "1")
            tk.messagebox.showinfo.assert_not_called()

    def test_linux_portable(self):
        with tarfile.open(OUTPUT/updates.ASSET,"r:gz") as archive:
            prefix = "Champions-Reborn/Linux/"
            bridge = archive.getmember(prefix+"Bridge")
            self.assertTrue(bridge.mode & 0o100)
            self.assertEqual(archive.extractfile(bridge).read(4), b"\x7fELF")
            lines = archive.extractfile(prefix+"tools.lock").read().decode().splitlines()
            self.assertEqual(lines[0], "@EXPLICIT")
            self.assertTrue(any("/tk-8.6." in line and "-xft_" in line for line in lines))
            for package in ("fontconfig","xorg-libxft","libfreetype6","libpng"):
                self.assertTrue(any("/"+package+"-" in line for line in lines),package)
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

    def test_required_update(self):
        from types import SimpleNamespace
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ,RTA_UPDATED=""):
            base=Path(tmp)
            (base/"VERSION").write_text("0.0.0")
            (base/"project.json").write_text(json.dumps(dict(projectId="fork",projectName="Test",updateRepository="org/repo")))
            options=SimpleNamespace(iso=base/"test.iso",update=False,auto_update=None,rebuild=False,
                                    choose=False,build_only=False,offline=False)
            options.iso.touch()
            with patch.object(updates,"fetch",return_value=json.dumps(info)):
                for number in (1,2):
                    with self.assertRaisesRegex(ValueError,"Update required"):
                        updates.manage(base,options,base/"disc.path",number)
            (base/".auto-update").touch()
            with patch.object(updates,"fetch",side_effect=[json.dumps(info),TimeoutError()]):
                with self.assertRaisesRegex(ValueError,"Update failed"):
                    updates.manage(base,options,base/"disc.path")
            with patch.object(updates,"fetch",side_effect=TimeoutError()):
                self.assertFalse(updates.manage(base,options,base/"disc.path"))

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
        paths += ["engine/achievements.json","engine/scripts/rta_achievements.py",
                  "engine/runtime/include/ps2/rta_achievements.hpp","engine/scripts/update_cleanup.py",
                  "engine/scripts/rta_saves.py","engine/scripts/rta_campaigns.py",
                  "engine/scripts/rta_assets.py","engine/tools/native_assets.cpp"]
        for pattern in ("scripts/con_*.py","tools/campaign_*.hpp"):
            paths.extend(p.relative_to(ROOT).as_posix() for p in (ROOT/"engine").glob(pattern))
        with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as win, tarfile.open(OUTPUT/updates.ASSET) as linux:
            for names in (win.namelist(), [n.removeprefix("Champions-Reborn/") for n in linux.getnames()]):
                for name in names:
                    self.assertFalse(name.startswith(("engine/tests/", "Content/Expansions/")), name)
                    self.assertNotIn(name, ("engine/scripts/gow2_health.py", "engine/scripts/gt4_core.py",
                                             "engine/scripts/build_web.sh", "engine/scripts/speedcheck.py"))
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

    def test_linux_campaign_saves(self):
        import re
        from types import SimpleNamespace
        from unittest.mock import MagicMock
        with tempfile.TemporaryDirectory() as tmp, patch.object(sys, "path", sys.path.copy()), \
                patch.dict(sys.modules, {"updates":updates}), \
                patch.dict(os.environ, XDG_DATA_HOME=tmp, RTA_CON_TRAVEL="1",
                           RTA_CON_TEST_HUB="stale", RTA_CON_LIBRARY="stale"):
            if os.name == "nt":
                sys.modules["fcntl"] = SimpleNamespace(flock=lambda *_: None, LOCK_SH=1, LOCK_NB=4)
            root = Path(tmp).resolve()/"stage"
            updates.unpack(OUTPUT/updates.ASSET, root)
            spec = importlib.util.spec_from_file_location("launcher", root/"Linux/launcher.py")
            launcher = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(launcher)
            import rta_campaigns, rta_library, rta_content, con_cache
            from con_slots import SLOTS
            sys.path.append(str(ROOT/"engine/tests"))
            from rta_library_test import DIGEST, sample, items
            assets = root/"test assets"
            assets.mkdir()
            manifest = assets/"campaign.txt"
            manifest.write_text("".join(f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
            launcher.CAMPAIGNS.mkdir(parents=True)
            binary = root/"engine/build/native-rta/ps2run"
            binary.parent.mkdir(parents=True)
            binary.touch()
            binary.chmod(0o755)
            iso = root/"test.iso"
            iso.touch()
            options = SimpleNamespace(iso=iso, update=False, auto_update=None, rebuild=False, choose=False,
                                      build_only=False, offline=True)
            donor = dict(profile="con-us", path=str(iso))
            real_popen = subprocess.Popen
            launches = []
            def intercept(cmd, **kwargs):
                if cmd[0] not in (str(binary),str(root/"Linux/Bridge")):
                    return real_popen(cmd, **kwargs)
                launches.append(kwargs["env"])
                runner = MagicMock()
                runner.__enter__.return_value.stderr = []
                runner.__enter__.return_value.wait.return_value = 0
                return runner
            with patch.object(launcher,"detect",return_value=launcher.rta_profile.catalog()[0]), \
                    patch.object(updates,"manage",return_value=False), \
                    patch.object(rta_campaigns,"registry",return_value={"con":donor}), \
                    patch.object(con_cache,"prepare",return_value=assets), \
                    patch.object(rta_content,"launch",return_value=(DIGEST,"1|","official","")), \
                    patch.object(subprocess,"Popen",side_effect=intercept):
                self.assertEqual(launcher.run(options,1),0)
                # Check the actual Linux launch against the shipped Windows launcher.
                # Full-content conversion is a build option, not a game option.
                with zipfile.ZipFile(OUTPUT/"Champions-Setup.zip") as win:
                    sources = b"\n".join(win.read("Launcher/"+name+".cs")
                                         for name in ("Program","Campaigns","Library"))
                # Regular Play uses GameLink for party configuration. Offline
                # launches must not opt into a renderer, a lobby or temporary saves.
                for flag in ("RTA_NATIVE_PARTY","RTA_NATIVE_PARTY_SAVES","RTA_NATIVE_FIVE"):
                    self.assertNotIn(flag, launches[-1])
                    self.assertNotIn(f'Environment["{flag}"]='.encode(),sources)
                browser = b'if(scratch!=null)p.Environment["RTA_LOBBY_LIBRARY"]=Path.GetFullPath(progress);'
                self.assertIn(browser, sources)
                self.assertNotIn("RTA_LOBBY_LIBRARY", launches[-1])
                ordinary = sources.replace(browser, b'')
                keys = {key.decode() for key in re.findall(rb'Environment\["((?:PS2|RTA)_\w+)"\]\s*=',ordinary)}
                self.assertNotEqual(launches[-1].get("RTA_NO_LOCAL_CHECKPOINT"),"1")
                self.assertNotEqual(launches[-1].get("RTA_RELAY_ONLY"),"1")
                self.assertIn("RTA_CON_LIBRARY",keys)
                self.assertFalse(keys - {"RTA_FULL_CONTENT"} - launches[-1].keys())
                modes = sources.split(b"[][] sizes=[",1)[1].split(b".OrderBy",1)[0]
                windows_modes = {f"{int(w)}x{int(h)}" for w,h in re.findall(rb"\((\d+),(\d+)\)",modes)}
                self.assertCountEqual(launches[-1]["RTA_MODES"].split(","),windows_modes)
                self.assertEqual(launches[-1]["PS2_WINDOW_TITLE"],"Champions Reborn")
                library = launcher.SAVES/"Reborn/Universal"
                with patch.dict(os.environ, launches[-1], clear=True):
                    self.assertTrue(rta_library.permanent_con(library))
                    rta_library.save(library,items(rta_library.US,[sample()]),con=True)
                    generation = rta_library.pointer(library)
                self.assertEqual(launcher.run(options,1),0)
                self.assertEqual(launches[-1]["RTA_LIBRARY_BASE"],generation)
                loaded = subprocess.run([sys.executable,"-I","-B","-S","scripts/rta_saves.py","load-kelethin"],
                                        env=launches[-1],cwd=launcher.ENGINE,capture_output=True,check=True)
                self.assertGreater(int.from_bytes(loaded.stdout[:2],"little"),0)
                with patch.dict(os.environ, launches[-1], clear=True):
                    book = rta_library.read(library,generation)
                    self.assertEqual(rta_library.check_con_session(book,library),rta_library.ROUTE_LAYOUT)
                    self.assertEqual(len(book["runs"]),1)
                self.assertEqual(launcher.run(options,2),0)
                self.assertEqual(launches[-1]["RTA_READONLY"],"1")
                self.assertNotIn("RTA_CON_LIBRARY",launches[-1])
                # Exercise the packaged launch path without contacting any
                # service. A native party keeps mounted campaign data but
                # never points a secondary window at writable hero storage.
                binary.write_bytes(b"RTA_NATIVE_PARTY_SAVES")
                with patch.object(updates,"room_url",return_value="wss://example.invalid/rooms"), \
                        patch.object(updates,"fetch",return_value=json.dumps(info)), \
                        patch.dict(os.environ,RTA_NATIVE_PARTY="5",RTA_NATIVE_PARTY_SAVES="1",RTA_NATIVE_FIVE="1"):
                    online=SimpleNamespace(**(vars(options)|dict(offline=False)))
                    self.assertEqual(launcher.run(online,8),0)
                    guest=launches[-1]
                    self.assertEqual(Path(guest["RTA_LOBBY_LIBRARY"]),library)
                    self.assertNotIn("RTA_NATIVE_PARTY",guest)
                    self.assertNotIn("RTA_NATIVE_FIVE",guest)
                    self.assertNotIn("RTA_NATIVE_PARTY_SAVES",guest)
                    self.assertEqual(guest["RTA_READONLY"],"1")
                    self.assertEqual(guest["RTA_CON_PROFILE"],"con-us")
                    self.assertNotIn("RTA_CON_LIBRARY",guest)
                    self.assertFalse(Path(guest["RTA_SAVES"]).exists())
                    self.assertEqual(launcher.run(online,1),0)
                    self.assertEqual(launches[-1]["RTA_READONLY"],"0")
                    self.assertNotIn("RTA_LOBBY_LIBRARY",launches[-1])
                    self.assertEqual(launches[-1]["RTA_INSTANCE"],"1")
                    self.assertNotIn("RTA_NATIVE_PARTY_SAVES",launches[-1])
                    self.assertNotIn("RTA_NATIVE_PARTY",launches[-1])
                    self.assertEqual(launches[-1]["RTA_LIBRARY_BASE"],generation)
                    self.assertEqual(Path(launches[-1]["RTA_CON_LIBRARY"]),library)
                manifest.write_text("invalid")
                with self.assertRaisesRegex(ValueError,"Campaign slot layout"):
                    launcher.run(options,1)
                donor["profile"] = ""
                self.assertEqual(launcher.run(options,1),0)
                self.assertNotIn("RTA_CON_CHECKPOINTS",launches[-1])
                self.assertEqual(rta_library.pointer(library),generation)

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
                        self.assertEqual((folder/".previous").read_text(),"-")
                        self.assertTrue(iso.exists())


if __name__ == "__main__":
    unittest.main()
