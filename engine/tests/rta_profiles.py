"""Run with python engine/tests/rta_profiles.py. No disc required."""
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/"Linux"))
import launcher
import rta_profile as rp


CURRENT_RUNTIME = (b'RTA_CLASSES_V2 RTA_UNASSIGNED_V1 RTA_GROUPS_V1 RTA_LINKS_V1 RTA_CONTENT_V1 RTA_ITEMS_V1 RTA_SHOPS_V3 RTA_SKILLS_V2 RTA_TREES_V1 '
                   b'RTA_SKILL_CAP128_V2 RTA_PASSIVES_V1 RTA_RECIPES_V1 RTA_COMPANIONS_V2 RTA_RANKS_V1 RTA_NATIVE_PARTY_SAVES')


class Profiles(unittest.TestCase):
    def test_party_marker_layout(self):
        script = (ROOT / "engine/scripts/rta_prompt.py").read_text()
        code = ("import re\n" + script[script.index("def unit_for"):script.index("# Keep addresses local")] +
                script[script.index("def layout_value"):script.index("# A new font run")] +
                next(line for line in script.splitlines() if line.startswith('layout_value("scenePartyMarker"')))
        for game, site in (("rta", "1BC200"), ("rta-eu-101", "1BCF20")):
            profile = self.profiles[game]
            context = dict(profile=profile, hooks=profile["hooks"], base=self.root)
            unit = self.root / "unit_002F.cpp"
            unit.write_text(f"L_00{site}:\n    set32(c.r[17], c.r[16].w[0] + 16u);\nL_00123456:\n")
            exec(code, context)
            first = unit.read_text()
            self.assertEqual(first.count("ps2::scene::nativePartyMarker(c);"), 1)
            exec(code, context)
            self.assertEqual(first, unit.read_text())

    def test_arena_deadlines(self):
        import rta_simulation as sim
        for unit, block in ((0x5b, "26E184"), (0x69, "2A4754")):
            text = (f"L_00{block}:\n" + "instruction\n"*5 +
                    "set32(c.r[2], c.r[2].w[0] + 33u);\n"
                    "st32((c.r[17].w[0] + 244u), c.r[2].w[0]);\n")
            result = sim.arena_deadlines(text, unit)
            self.assertIn("usTiming ? 40u : 33u", result)
            self.assertEqual(sim.arena_deadlines(result, unit), result)
            self.assertEqual(sim.arena_deadlines(text, 0), text)
            with self.assertRaises(ValueError):
                sim.arena_deadlines(text.replace("244u", "248u"), unit)

    def test_arena_wave_clock(self):
        import rta_simulation as sim
        text = ("L_00307208:\n" + "instruction\n"*11 +
                "set32(c.r[4], 0u + 150u);\n" +
                "L_00306D2C:\n" + "instruction\n"*18 +
                "c.r[2].d[0] = c.r[2].sd[0] < 51ll ? 1ull : 0ull;\n")
        patched = sim.arena_deadlines(text, 0x81)
        self.assertIn("usTiming ? 180u : 150u", patched)
        self.assertIn("usTiming ? 61ll : 51ll", patched)
        self.assertEqual(sim.arena_deadlines(patched, 0x81), patched)
        with self.assertRaises(ValueError):
            sim.arena_deadlines(text.replace("51ll", "50ll"), 0x81)

    def test_graphics_api(self):
        self.assertEqual(launcher.graphics_api(self.root),0)
        for saved,want in [("1",1),("2",0),("0",0),("invalid",0)]:
            (self.root/"graphics-api.txt").write_text(saved)
            self.assertEqual(launcher.graphics_api(self.root),want)

    def test_visual_settings(self):
        self.assertEqual(launcher.visual_settings(self.root),launcher.NATIVE_MODE|16)
        (self.root/"keys.ini").write_text("look = crisp")
        self.assertEqual(launcher.visual_settings(self.root),launcher.NATIVE_MODE|0)
        (self.root/"native-mesh").touch()
        self.assertEqual(launcher.visual_settings(self.root),launcher.NATIVE_MODE|17)
        (self.root/"visual.txt").write_text("4")
        self.assertEqual(launcher.visual_settings(self.root),launcher.NATIVE_MODE|4)
        (self.root/"visual.txt").write_text("65535")
        self.assertEqual(launcher.visual_settings(self.root),launcher.NATIVE_MODE|65535)
        (self.root/"visual.txt").write_text("65536")
        self.assertEqual(launcher.visual_settings(self.root),65536)
        (self.root/"visual.txt").write_text("2147483648")
        self.assertEqual(launcher.visual_settings(self.root),launcher.NATIVE_MODE|0)

    def test_linux_display_indexes(self):
        legacy = ("640x480,960x720,1280x720,1280x960,1920x1080,1920x1200,2560x1080,"
                  "2560x1440,3440x1440,3840x1080,3840x2160,5120x1440,7680x2160")
        self.assertEqual(launcher.MODES[:13],legacy.split(","))
        self.assertIn("1280x800",launcher.MODES)
        self.assertFalse(launcher.valid_display(len(launcher.MODES),1,1,0))
        self.assertFalse(launcher.valid_display(1,5,1,0))
        self.assertFalse(launcher.valid_display(1,1,0,0))
        for mode in (0,1,2,3):
            (self.root/"display.txt").write_text(f"1 0 3 {mode}")
            self.assertEqual(launcher.display_settings(self.root),(1,0,3,mode))
        self.assertFalse(launcher.valid_display(1,1,1,4))
        self.assertFalse(launcher.valid_display(1,1,1,-1))

    def test_linux_game_notifications(self):
        import queue
        from unittest.mock import MagicMock
        with patch.dict(sys.modules, tkinter=MagicMock(), scenery=MagicMock()):
            import desktop
            view = MagicMock(data=self.root,app=launcher,number=1,log=self.root/"launcher.log",
                             messages=queue.SimpleQueue(),build_panel=None)
            view.status.get.return_value="Starting game..."
            view.reload_game_settings.side_effect=lambda: desktop.Desktop.reload_game_settings(view)
            for filename,value in (("render-hz",120),("fps",1),("ground-details",1),("loot-beams",1)):
                (self.root/(filename+".txt")).write_text(str(value))
            with patch("subprocess.Popen") as child:
                job=child.return_value.__enter__.return_value
                job.stdout=["Starting game...", "[mc] folder save failed, retaining in-memory progress for retry",
                            "[mc] folder save failed", "[room] other output"]
                job.wait.return_value=0
                desktop.Desktop.worker(view,[])
            desktop.Desktop.poll(view)
            desktop.messagebox.showwarning.assert_called_once()
            self.assertIn("[mc] folder save failed",view.log.read_text())
            view.fps.set.assert_called_with(True)
            view.rate.current.assert_called_with(launcher.RENDER_RATES.index(120))
            view.ground_details.set.assert_called_with(True)
            view.loot_beams.set.assert_called_with(True)

    def test_button_icons(self):
        pref=self.root/"glyphs.txt"
        self.assertEqual(launcher.glyph_settings(self.root),"playstation")
        pref.write_text("xbox")
        self.assertEqual(launcher.glyph_settings(self.root),"xbox")
        pref.write_text("unknown")
        self.assertEqual(launcher.glyph_settings(self.root),"playstation")

    def setUp(self):
        dev=patch.dict(os.environ,CHAMPIONS_DEV_ORIGINAL="0")
        dev.start()
        self.addCleanup(dev.stop)
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        (self.root/"project.json").write_text('{"projectId":"test-project","projectName":"Test","updateRepository":""}')
        self.iso = self.root/"any.iso"
        self.profiles = {p["game"]:p for p in rp.catalog()}
        for game, data in [("rta", b"US"), ("rta-eu-101", b"EU")]:
            self.iso.write_bytes(data)
            self.profiles[game].update(size=2, sha256=rp.digest(self.iso))
        mock = patch.object(rp, "catalog", return_value=list(self.profiles.values()))
        mock.start()
        self.addCleanup(mock.stop)

    def test_linux_gameplay_tab(self):
        from unittest.mock import MagicMock
        tk,scenery = MagicMock(),MagicMock()
        with patch.dict(sys.modules,tkinter=tk,scenery=scenery):
            import desktop
            view = MagicMock(data=self.root)
            desktop.Desktop.gameplay_page(view)
            view.ground_details.get.return_value=True
            view.loot_beams.get.return_value=True
            for check in tk.ttk.Checkbutton.call_args_list:
                check.kwargs["command"]()
            self.assertEqual((self.root/"loot-beams.txt").read_text(),"1")
            self.assertEqual((self.root/"ground-details.txt").read_text(),"1")
            view.page.assert_called_with("Gameplay","Gameplay settings")
            tk.ttk.Combobox.assert_not_called()
            actions = {call.args[1]: call.args[2] for call in view.button.call_args_list}
            self.assertEqual(actions,{"Repair content packs":view.repair_content})

    def test_linux_modified_offline_only(self):
        from types import SimpleNamespace
        import rta_content as content
        paths = dict(ROOT=self.root,INSTALL_ROOT=self.root,DATA=self.root,SAVES=self.root/'Saves',DISC=self.root/'disc.path',ENGINE=self.root)
        reference, official, _ = content.distribution(ROOT/'Content')
        modified = content.encode_pack(b'1|trial.gold,3,500')
        (self.root/'rooms.url.txt').write_text('wss://example.invalid/rooms')
        bridge = self.root/'Linux/Bridge'
        bridge.parent.mkdir()
        bridge.touch()
        pack = self.root/'Content/Reborn.pak'
        pack.parent.mkdir()
        binary = self.root/'build/native-rta/ps2run'
        binary.parent.mkdir(parents=True)
        binary.write_bytes(CURRENT_RUNTIME)
        binary.chmod(0o700)
        with patch.multiple(launcher, **paths), patch('updates.manage',return_value=False), \
             patch.object(content,'RELEASE_HASH',reference), patch.object(launcher,'detect',return_value=self.profiles['rta']), \
             patch('subprocess.Popen',side_effect=InterruptedError) as launch, \
             patch.dict(os.environ,RTA_ROOM_URL='stale',RTA_ROOM_PIPE='stale',RTA_ROOM_CONFIGURED='1'):
            for payload in [official,modified,modified,official]:
                pack.write_bytes(payload)
                opts = SimpleNamespace(iso=self.iso,offline=False,rebuild=False,build_only=False)
                with self.assertRaises(InterruptedError):
                    launcher.run(opts,1)
                env = launch.call_args.kwargs['env']
                self.assertEqual(launch.call_args.args[0][0],str(bridge if payload==official else binary))
                self.assertEqual('RTA_ROOM_URL' in env,payload==official)
                self.assertNotIn('RTA_ROOM_PIPE',env)
                self.assertNotIn('RTA_ROOM_CONFIGURED',env)
                self.assertEqual('Modified' in Path(env['RTA_SAVES']).parts,payload==modified)

    def test_linux_renderer_campaigns(self):
        from types import SimpleNamespace
        from unittest.mock import MagicMock
        campaigns=self.root/"Campaigns"
        campaigns.mkdir()
        paths=dict(ROOT=self.root,INSTALL_ROOT=self.root,DATA=self.root,SAVES=self.root/"Saves",
                   CAMPAIGNS=campaigns,DISC=self.root/"disc.path",ENGINE=self.root)
        (self.root/"rooms.url.txt").write_text("wss://example.invalid/rooms")
        (self.root/"Linux").mkdir()
        (self.root/"Linux/Bridge").touch()
        opts=SimpleNamespace(iso=self.iso,offline=False,rebuild=False,build_only=False)
        with patch.multiple(launcher,**paths), patch("updates.manage",return_value=False), \
             patch("rta_content.launch",return_value=("0"*64,"1|","official","")), \
             patch.object(launcher,"prepare_library"), patch("rta_campaigns.registry") as registry, \
             patch.dict(sys.modules,fcntl=MagicMock(),con_cache=MagicMock()), \
             patch("subprocess.Popen") as launch, patch.dict(os.environ,RTA_NATIVE_SCENE="0"):
            sys.modules["con_cache"].prepare.return_value=campaigns
            child=launch.return_value.__enter__.return_value
            child.wait.return_value=0
            for game in ("rta","rta-eu-101"):
                binary=self.root/"build"/("native-"+game)/"ps2run"
                binary.parent.mkdir(parents=True)
                binary.write_bytes(CURRENT_RUNTIME)
                binary.chmod(0o700)
                for donor in ("con-us","con-eu"):
                    registry.return_value={"con":{"profile":donor,"path":"donor.iso"}}
                    for dev in (True,False):
                        with self.subTest(game=game,donor=donor,dev=dev), \
                             patch.object(launcher,"detect",return_value=self.profiles[game]):
                            os.environ["CHAMPIONS_DEV_ORIGINAL"]=str(int(dev))
                            (self.root/"visual.txt").write_text("65568" if dev else "32")
                            window=(2 if game=="rta" else 0)+int(donor=="con-eu")
                            (self.root/"display.txt").write_text(f"1 0 3 {window}")
                            child.stderr=["[rta-visual] 32\n","[rta-display] 2 1 2 2\n",
                                          f"[rta-full] {window}\n","[rta-full] 4\n"]
                            self.assertEqual(launcher.run(opts,1),0)
                            env=launch.call_args.kwargs["env"]
                            self.assertEqual(int(env["RTA_FULL"]),window)
                            self.assertIn("--fullscreen" if window in (1,3) else "--window",launch.call_args.args[0])
                            self.assertEqual(launcher.display_settings(self.root),(2,1,2,window))
                            self.assertEqual(int(env["RTA_VISUAL"]),32 if dev else 32|launcher.NATIVE_MODE)
                            self.assertEqual(env.get("RTA_CON_PROFILE"),None if dev else donor)
                            self.assertEqual("RTA_CON_ASSETS" in env,not dev)
                            self.assertEqual("RTA_ROOM_URL" in env,not dev)
                            if not dev:
                                self.assertNotIn("RTA_NATIVE_SCENE",env)
                            self.assertEqual((self.root/"visual.txt").read_text(),str(32|launcher.NATIVE_MODE))

    def test_linux_gameplay_profiles(self):
        from types import SimpleNamespace
        options = SimpleNamespace(iso=self.iso, offline=True, rebuild=False, build_only=False)
        paths = dict(DATA=self.root,SAVES=self.root/'Saves',DISC=self.root/'disc.path',ENGINE=self.root)
        flag = self.root/'reborn-gameplay'
        digests = set()
        roots = set()
        with patch.multiple(launcher, **paths), patch('updates.manage',return_value=False), \
             patch('subprocess.Popen',side_effect=InterruptedError) as launch, \
             patch.dict(os.environ,RTA_CONTENT_HASH='stale',RTA_CONTENT_V1='stale'):
            for game, data in [('rta',b'US'),('rta-eu-101',b'EU')]:
                self.iso.write_bytes(data)
                binary = self.root/'build'/('native-'+game)/'ps2run'
                binary.parent.mkdir(parents=True)
                binary.write_bytes(CURRENT_RUNTIME)
                binary.chmod(0o700)
                with patch.object(launcher,'detect',return_value=self.profiles[game]):
                    for enabled in (True,False):
                        if enabled:
                            flag.touch()
                        else:
                            flag.unlink()
                        with self.assertRaises(InterruptedError):
                            launcher.run(options,1)
                        env = launch.call_args.kwargs['env']
                        self.assertEqual(len(env['RTA_CONTENT_HASH']),64)
                        self.assertTrue(env['RTA_CONTENT_V1'].startswith('1|'))
                        roots.add(env['RTA_SAVES'])
                        digests.add(env['RTA_CONTENT_HASH'])
            self.assertEqual(len(digests),1)
            self.assertEqual(len(roots),1)

    def test_content_not_filename(self):
        self.assertEqual(rp.identify(self.iso)["game"], "rta-eu-101")
        self.iso.write_bytes(b"US")
        self.assertEqual(rp.identify(self.iso)["game"], "rta")
        for data in (b"XX", b""):
            self.iso.write_bytes(data)
            with self.assertRaises(ValueError):
                rp.identify(self.iso)

    def test_patch_dispatch(self):
        for game in ("rta", "rta-eu-101"):
            p = self.profiles[game]
            elf = self.root/p["boot"]
            elf.write_bytes(b"test")
            p["elfSha256"] = rp.digest(elf)
            cnf = self.root/"SYSTEM.CNF"
            cnf.write_text(f"BOOT2 = cdrom0:\\{elf.name};1\nVER = {p['revision']}\nVMODE = {p['video']}\n")
            args = ["patch", game, str(elf), str(self.root)]
            with patch("runpy.run_path") as hooks:
                rp.main(args)
                hooks.assert_called_once()
                self.assertEqual(hooks.call_args.kwargs["init_globals"]["profile"], p)
                self.assertEqual(p["patchSet"], "enhanced")
                hooks.reset_mock()
                elf.write_bytes(b"corrupt")
                with self.assertRaises(ValueError):
                    rp.main(args)
                elf.write_bytes(b"test")
                cnf.write_text(cnf.read_text().replace(p["revision"], "0.00"))
                with self.assertRaises(ValueError):
                    rp.main(args)
                hooks.assert_not_called()

    def test_profile_layouts(self):
        us, eu = self.profiles["rta"], self.profiles["rta-eu-101"]
        import rta_simulation as sim
        # Each native item pickup must contribute once to the same world
        # checksum, regardless of whether the item was placed or dropped.
        for hook, pal in (("itemPickup", "155000"), ("placedPickup", "159B2C")):
            self.assertIn(hook, us["hooks"])
            self.assertEqual(sim.EVENTS[pal], "itemPickup")
        # Only the verified USA layout provides the legacy event replay hooks.
        # A missing shared hook or a new unreviewed exception must still fail.
        online = set("""
            directLoot placedReplay placedConstruct groundDestroy placedDestroy localPrompt
            interactionTarget interactionPrompt interactionUse namedDrop itemPickup itemResult
            itemReplay itemAllocate itemConstruct itemLanded embeddedLoot mapLoot lootRoll
            placedItem placedPickup groundItem pickupGranted goldPickup combatExperience enemyUpdate
            enemyTarget enemyDamage enemyCredit playerDamage playerHealth
        """.split())
        required = set("""
            nativeCommand hostEvents discCollect discStart discCheckpoint discBrowser discBrowserEnd discEnd discCallbacksEnd discPredict discClone discLastGuest discComm
            discInventoryPoll discInventoryPollEnd discPausePoll discPausePollEnd
            campaignPick campaignComplete lobbyPaint lobbyImport lobbyCreate lobbyCancel lobbyFinish
            armorFamily armorPrefix poseStart poseDone curveStep curveCommit sceneProjection sceneView
            sceneMap sceneIcon scenePanel sceneClip sceneQuad sceneIconEnd
            scenePanelEnd sceneClipEnd sceneInk sceneScissor sceneGlyphA sceneGlyphB
            sceneGlyphC sceneGlyphD sceneTextEnd
            sceneSubmit sceneReturn sceneEquipmentEnd sceneAllocate sceneRelease sceneEnemy sceneArrow
            sceneMarker sceneTip sceneTint sceneTile sceneZero sceneRotate
            sceneCorner sceneBackdrop sceneFill sceneGlow sceneBlend sceneFlare
            sceneStrip sceneHalo sceneArrowEnd sceneTileEnd sceneBackdropEnd sceneFillEnd
            sceneHaloEnd sceneWide sceneNarrow sceneWindowEnd
        """.split())
        self.assertTrue(required <= us["hooks"].keys() & eu["hooks"].keys())
        self.assertEqual(us["hooks"].keys() - eu["hooks"].keys(), online)
        # Only PAL asks for confirmation between the party picker and load.
        self.assertEqual(eu["hooks"].keys() - us["hooks"].keys(), {"partyConfirmation"})
        self.assertEqual(eu["hooks"]["partyConfirmation"], "18D7F0")
        self.assertEqual(eu["hooks"]["prepareLoad"], "18D850")
        self.assertEqual(us["hooks"]["discLastGuest"], "1DB90C")
        self.assertEqual(us["hooks"]["prepareLoad"], "18D9AC")
        self.assertEqual(us["addresses"].keys(), eu["addresses"].keys())
        self.assertNotEqual(us["addresses"], eu["addresses"])
        for p, save, inverse in [(us, "BASLUS-20973", "3F7FFFFF"),
                                 (eu, "BESLES-53039", "3F4CCCCC")]:
            self.assertEqual(p["saveId"], save)
            self.assertEqual(p["inverse"], inverse)
            self.assertTrue(all(int(pc,16)%4==0 for pc in p["hooks"].values()))

    def test_linux_switch(self):
        old = os.umask(0o077)
        self.addCleanup(os.umask, old)
        saves = self.root/"Saves"
        (self.root/"rooms.url.txt").write_text("wss://example.invalid/rooms")
        from contextlib import nullcontext
        with patch.object(launcher, "reserve_instance", return_value=(1, nullcontext())) as reserve, \
             patch.multiple(launcher, ROOT=self.root, INSTALL_ROOT=self.root, DATA=self.root, ENGINE=self.root,
                            SAVES=saves, DISC=self.root/"disc.path"), \
             patch("updates.manage", return_value=False), \
             patch("shutil.which", return_value="dotnet"), \
             patch("subprocess.run") as build, \
             patch("subprocess.Popen") as launch:
            launch.return_value.__enter__.return_value.wait.return_value = 0
            import shutil
            for pack in ('Base','Reborn'):
                shutil.copytree(ROOT/'Content'/pack,self.root/'Content'/pack)
            (self.root/"native-mesh").touch()
            (self.root/"Textures").mkdir()
            index=self.root/"Textures"/"textures_index.tsv"
            index.touch()
            for number,game in [(1,"rta"), (2,"rta-eu-101"), (3,"rta"), (1,"rta")]:
                expected_icons="xbox" if number==1 and launch.called else "playstation"
                launch.return_value.__enter__.return_value.stderr=["[rta-loot-beams] 1\n","[rta-loot-beams] 2\n","[rta-ground-details] 1\n","[rta-ground-details] 2\n","[rta-shadow-quality] 3\n","[rta-shadow-quality] 0\n","[rta-fps] 1\n","[rta-fps] 2\n","[rta-geometry] 3\n","[rta-geometry] 4\n","[rta-tone] 14\n","[rta-tone] 109\n","[rta-tone] 70\n","[rta-tone] 110\n","[rta-tone] 16\n","[rta-hz] 165\n","[rta-hz] -1\n","[rta-hz] 999\n","[rta-api] 1\n","[rta-api] 2\n","[rta-glyphs] xbox\n","[rta-visual] 2147483647\n","[rta-visual] 2147483648\n"]
                reserve.return_value = (number, nullcontext())
                iso = self.root/(game+".iso")
                iso.write_bytes(b"US" if game=="rta" else b"EU")
                binary = self.root/"build"/("native-"+game)/"ps2run"
                binary.parent.mkdir(parents=True, exist_ok=True)
                binary.touch(mode=0o755)
                binary.write_bytes(CURRENT_RUNTIME)
                folder = saves if number==1 else self.root/"Instances"/str(number)/"Saves"
                argv = ["launcher", str(iso)] + (["--offline"] if game=="rta" else [])
                with patch.object(sys,"argv",argv), patch.dict(launcher.os.environ, RTA_NATIVE_MESH="0"):
                    launcher.os.environ.pop("PS2_LOOK",None)
                    launcher.os.environ.pop("PS2_TEX_OVERRIDE_DIR",None)
                    self.assertEqual(launcher.main(), 0)
                self.assertEqual((self.root/"disc.path").read_text(), str(self.root/"rta.iso"))
                self.assertEqual(launch.call_args.kwargs["env"]["RTA_INSTANCE"],str(number))
                self.assertTrue(launcher.ground_details(self.root if number==1 else self.root/"Instances"/str(number)))
                self.assertEqual(launch.call_args.kwargs["env"]["RTA_GLYPHS"],expected_icons)
                cmd = launch.call_args.args[0]
                if game == "rta":
                    self.assertEqual(cmd[0], str(binary))
                else:
                    build.assert_called_once()
                    self.assertEqual(cmd[:3], ["dotnet",str(self.root/"Linux/bin/Release/net10.0/Bridge.dll"),str(binary)])
                self.assertEqual(cmd[cmd.index("--game-dir")+1], "games/"+game)
                if game!="rta" and number!=1:
                    folder=Path(cmd[cmd.index("--quick-dir")+1])
                    self.assertTrue(folder.name.startswith("ChampionsSession-"))
                    self.assertFalse(folder.exists())
                else:
                    self.assertEqual(cmd[cmd.index("--quick-dir")+1], str(folder))
                shared = saves/"Reborn"
                env = launch.call_args.kwargs["env"]
                updated=expected_icons=="xbox"
                self.assertEqual(env["RTA_SHADOW_QUALITY"],"3" if updated else "2")
                self.assertEqual(env["RTA_GEOMETRY"],"3" if updated else "0")
                self.assertEqual(env["RTA_TONE"],"109" if updated else "0")
                self.assertEqual(env["RTA_LOOT_BEAMS"],"1" if updated else "0")
                self.assertEqual(env["RTA_GROUND_DETAILS"],"1" if updated else "0")
                self.assertEqual(env["RTA_FPS"],"1" if updated else "0")
                self.assertEqual(env["RTA_RENDER_HZ"],"-1" if updated else "0")
                self.assertEqual(env["RTA_GRAPHICS_API"],"1" if updated else "0")
                saved=launcher.VISUAL_MASK if updated else 17 if number==1 else 16
                self.assertEqual(int(env["RTA_VISUAL"]), saved | launcher.NATIVE_MODE)
                self.assertEqual(env.get("PS2_TEX_OVERRIDE_DIR"),str(index) if updated else None)
                self.assertNotIn("PS2_LOOK",env)
                if game!="rta" and number!=1:
                    self.assertEqual(env["RTA_LOBBY_LIBRARY"],str(shared/"Universal"))
                    self.assertEqual(env["RTA_SAVES"],str(folder))
                else:
                    self.assertEqual(env["RTA_SAVES"], str(shared/"Universal"))
                self.assertEqual(env["RTA_LIBRARY_GAME"],game)
                self.assertEqual(env["RTA_READONLY"], str(int(number!=1)))
                session = shared/"Universal" if number==1 else folder
                self.assertEqual(cmd[cmd.index("--memcard")+1], str(session/"session"))


if __name__ == "__main__":
    unittest.main()
