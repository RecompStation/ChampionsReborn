"""Linux front end. Only the player's PC reads the disc or builds the game."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
# Updated builds run inside .updates, but the user's Champions.sh stays here.
INSTALL_ROOT = ROOT.parent.parent if ROOT.parent.name == ".updates" else ROOT
ENGINE = ROOT / "engine"
sys.path.insert(0, str(ENGINE/"scripts"))
import rta_profile
DATA = Path(os.getenv("XDG_DATA_HOME") or Path.home()/".local/share").absolute() / "ChampionsReborn"
SAVES = DATA / "Saves"
CAMPAIGNS = SAVES / "Campaigns"
DISC = DATA / "disc.path"
MODES = "640x480,960x720,1280x720,1280x960,1920x1080,1920x1200,2560x1080,2560x1440,3440x1440,3840x1080,3840x2160,5120x1440,7680x2160".split(",")
RATIOS = ["4:3","16:9","16:10","21:9","32:9"]


def detect(path, cache):
    stat = path.stat()
    stamp = [str(path), stat.st_size, stat.st_mtime_ns]
    try:
        saved = json.loads(cache.read_text())
        for p in rta_profile.catalog():
            if saved == stamp+[p["sha256"]] and p["size"] == stat.st_size:
                return p
    except (OSError, ValueError):
        pass
    print("Identifying ISO...", flush=True)
    profile = rta_profile.identify(path)
    cache.write_text(json.dumps(stamp+[profile["sha256"]]))
    return profile


def reserve_instance():
    import fcntl
    for number in range(1, 5):
        handle = (DATA/f".instance-{number}.lock").open("a+b")
        try:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            handle.close()
            continue
        return number, handle
    raise ValueError("Four Champions instances are already open.")


NATIVE_MODE=1<<16
VISUAL_MASK=(1<<31)-1

RENDER_RATES=(0,90,120,144,165,240)

def loot_beams(data):
    try:
        return (data/"loot-beams.txt").read_text().strip()=="1"
    except (OSError,UnicodeError):
        return False

def ground_details(data):
    try:
        return (data/"ground-details.txt").read_text().strip()=="1"
    except (OSError,UnicodeError):
        return False

def show_fps(data):
    try:
        return (data/"fps.txt").read_text().strip()=="1"
    except (OSError,UnicodeError):
        return False

def render_hz(data):
    try:
        hz=int((data/"render-hz.txt").read_text().strip())
        return hz if hz in RENDER_RATES else 0
    except (ValueError,OSError):
        return 0

def graphics_api(data):
    try:
        return int((data/"graphics-api.txt").read_text().strip()=="1")
    except (OSError,UnicodeError):
        return 0

def shadow_quality(data):
    try:
        level=int((data/"shadow-quality.txt").read_text().strip())
        return level if 1<=level<=3 else 2
    except (ValueError,OSError):
        return 2

def geometry_settings(data):
    try:
        value=(data/"geometry.txt").read_text().strip()
        if value in ("0","1","2","3"):
            return int(value)
    except OSError:
        pass
    return 0

def valid_tone(value):
    # Legacy two-bit pairs or two three-bit levels marked with bit 6.
    return 0<=value<=15 or (64<=value<=109 and (value&7)<=5)

def tone_settings(data,flags):
    try:
        tone=int((data/"tone.txt").read_text().strip())
        if valid_tone(tone):
            return tone
    except (OSError,ValueError):
        pass
    return (flags>>3)&1

def visual_settings(data):
    try:
        bits=int((data/"visual.txt").read_text().strip())
        return bits if 0<=bits<=VISUAL_MASK else 0
    except (OSError,ValueError):
        if (data/"native-mesh").is_file():
            return 17
        try:
            for line in (data/"keys.ini").read_text().splitlines():
                name,_,value=line.partition("#")[0].partition("=")
                if name.strip()=="look" and value.strip() in ("crisp","soft","sharp"):
                    return 0
        except (OSError,UnicodeError):
            pass
        return 16


def display_settings(data):
    try:
        m,a,s,f = map(int,(data/"display.txt").read_text().split())
        if 0<=m<len(MODES) and 0<=a<len(RATIOS) and 1<=s<=4 and f in (0,1):
            return m,a,s,f
    except (ValueError,OSError):
        pass
    return 2,1,2,0


def configure_controllers(env):
    # A Steam shortcut may already expose a virtual pad. Leave Steam's
    # routing alone there. Direct launches should also probe Valve hardware.
    if any(env.get(key) for key in ("SteamAppId","SteamGameId","SteamOverlayGameId")):
        return "Steam"
    for suffix in ("STEAM","STEAMDECK"):
        env.setdefault("SDL_JOYSTICK_HIDAPI_"+suffix,"1")
    return "desktop"


def glyph_settings(data):
    try:
        if (data/"glyphs.txt").read_bytes().strip()==b"xbox":
            return "xbox"
    except OSError:
        pass
    return "playstation"


def profile_name(data):
    try:
        value=(data/"profile-name.txt").read_text().strip()
        if re.fullmatch(r"[a-zA-Z0-9 _-]{1,10}",value):
            return value
    except (OSError,UnicodeError):
        pass
    return "Player"


def confirm_campaign(data):
    try:
        return (data/"confirm-campaign.txt").read_text().strip()=="1"
    except (OSError, UnicodeError):
        return False

def chat_pad(data):
    try:
        value=int((data/"chat-pad.txt").read_text())
        if 0<=value<=8:
            return value
    except (ValueError,OSError):
        pass
    return 4


def pad_settings(data):
    try:
        value=(data/"buttons.txt").read_text().strip()
        if sorted(value)==list("01234567"):
            return value
    except OSError:
        pass
    return "01234567"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("iso", nargs="?", type=Path)
    parser.add_argument("--rebuild", action="store_true", help="Rebuild changed game files")
    parser.add_argument("--clean-rebuild", action="store_true", help="Start a fresh game build without cached objects")
    parser.add_argument("--build-only", action="store_true")
    parser.add_argument("--play", action="store_true", help="Skip the graphical launcher")
    library = parser.add_mutually_exclusive_group()
    library.add_argument("--build-con", type=Path, help="Build optional CON assets for the selected RTA disc")
    library.add_argument("--register-con", type=Path, help="Verify and index an optional CON ISO")
    library.add_argument("--forget-con", action="store_true", help="Unlink the optional CON ISO")
    library.add_argument("--preview-con", action="store_true", help="Preview Kelethin with the selected RTA disc")
    library.add_argument("--con-characters", action="store_true", help="Play the CON preview with a universal character")
    parser.add_argument("--choose", action="store_true")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--update",action="store_true",help="Install the latest stable release and rebuild")
    parser.add_argument("--auto-update",choices=["on","off"],help="Set automatic updates for this installation")
    options = parser.parse_args()
    options.rebuild |= options.clean_rebuild
    os.umask(0o077)
    DATA.mkdir(parents=True, exist_ok=True)
    # The updater builds into a fresh stage while its parent holds a slot.
    if options.build_only:
        return run(options, 1)
    # The GUI keeps its instance lock across builds, Play and game exit.
    # Its child inherits the same locked file description on stdin.
    slot = os.environ.get("RTA_LAUNCH_SLOT")
    if slot in ("1","2","3","4") and os.path.samestat(os.fstat(0),(DATA/f".instance-{slot}.lock").stat()):
        import fcntl
        fcntl.flock(0, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return run(options,int(slot))
    number, handle = reserve_instance()
    with handle:
        if len(sys.argv)==1 and (os.getenv("DISPLAY") or os.getenv("WAYLAND_DISPLAY")):
            from desktop import show
            return show(sys.modules[__name__], number, handle)
        return run(options, number)


def run(options, number):
    import rta_campaigns
    if getattr(options, "preview_con", False) or getattr(options,"con_characters",False):
        import con_scene
        host = options.iso or (Path(DISC.read_text()) if DISC.exists() else None)
        if not host or not host.is_file():
            raise ValueError("Choose a Return to Arms ISO first.")
        game=detect(host, DATA/"disc.profile.json")["game"]
        binary=ENGINE/"build"/("native-"+game)/"ps2run"
        data=DATA if number==1 else DATA/"Instances"/str(number)
        mode,aspect,_,full=display_settings(data)
        w,h=MODES[mode].split("x")
        os.environ.update(PS2_KEYS=str(data/"keys.ini"),RTA_PAD=pad_settings(data),
                          RTA_PAD_EXCLUSIVE="0" if (data/"mixed-input").is_file() else "1",
                          RTA_ASPECT=RATIOS[aspect],RTA_WIDTH=w,RTA_HEIGHT=h,RTA_FULL=str(full),
                          PS2_WINDOW_TITLE="Champions Reborn - Champions of Norrath")
        if getattr(options,"con_characters",False):
            if number!=1:raise ValueError("Use the primary launcher for universal saves.")
            import tkinter as tk
            from tkinter import ttk
            view=con_scene.universal(CAMPAIGNS,host,binary)
            if not view["runs"]:raise ValueError("Save a character in Return to Arms first.")
            window=tk.Tk()
            window.title("CON preview  |  Shared gold • Preview-only gear • Saves on exit")
            choice=ttk.Combobox(window,state="readonly",width=80,values=[r["label"] for r in view["runs"]])
            choice.current(0)
            choice.pack(fill="x",padx=16,pady=16)
            picked=[]
            def select():
                picked.append(view["runs"][choice.current()]["id"])
                window.destroy()
            ttk.Button(window,text="Play with selected character",command=select).pack(pady=12)
            window.mainloop()
            if picked:con_scene.universal(CAMPAIGNS,host,binary,picked[0],view["version"])
        else:con_scene.preview(CAMPAIGNS, host, runner=binary)
        return 0
    if getattr(options, "register_con", None) or getattr(options, "forget_con", False):
        if number != 1:
            raise ValueError("Use the first launcher window to change the game library.")
        if options.register_con:
            print("Verifying CON ISO and indexing both DVD layers...", flush=True)
            rta_campaigns.register(CAMPAIGNS, options.register_con)
            rta_campaigns.atomic(CAMPAIGNS/"selected.path",str(options.register_con.resolve()).encode())
            print("CON verified. Use --build-con with this ISO to build campaign assets.")
        else:
            (CAMPAIGNS/"con.json").unlink(missing_ok=True)
            (CAMPAIGNS/"selected.path").unlink(missing_ok=True)
            print("CON unlinked. ISO and saves unchanged.")
        return 0
    from updates import manage
    if number != 1 and (options.update or options.auto_update or options.rebuild):
        raise ValueError("Close other instances before updating or rebuilding.")
    if number == 1 and manage(ROOT, options, DISC):
        return 0
    data = DATA if number == 1 else DATA/"Instances"/str(number)
    data.mkdir(parents=True, exist_ok=True)
    save_root = SAVES if number == 1 else data/"Saves"
    suffix = "" if number == 1 else f" - Instance {number}"
    path = options.iso
    if not path and not options.choose and DISC.exists():
        saved = Path(DISC.read_text())
        if saved.is_file():
            path = saved
    if not path:
        try:
            from tkinter import Tk, filedialog
            root = Tk()
            root.withdraw()
            selected = filedialog.askopenfilename(title="Champions Reborn | Choose ISO", initialdir=str(INSTALL_ROOT),
                filetypes=[("Disc image", "*.iso *.ISO"), ("All files","*")])
            root.destroy()
        except (ImportError, RuntimeError) as exc:
            raise ValueError("Pass the ISO path to Champions.sh or install python3-tk.") from exc
        if not selected:
            return 0
        path = Path(selected)
    path = path.expanduser().resolve()
    profile = detect(path, data/"disc.profile.json")
    game = profile["game"]
    binary = ENGINE/"build"/("native-"+game)/"ps2run"
    saves = save_root if game == "rta" else save_root/"Profiles"/profile["id"]
    print("ISO:", profile["label"], profile["video"], profile["boot"], flush=True)
    if profile["patchSet"] == "original":
        options.offline = True
        print("Experimental profile: original menus and local play only.", flush=True)
    if getattr(options,"build_con",None):
        if number!=1 or not binary.is_file():
            raise ValueError("Build Return To Arms in the first launcher window first.")
        import fcntl,con_cache
        CAMPAIGNS.mkdir(parents=True,exist_ok=True)
        with (CAMPAIGNS/".assets.lock").open("a+b") as lock:
            fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
            source=options.build_con.resolve()
            con_cache.report(1,"Checking the selected disc")
            try:
                registered,_=rta_campaigns.load(CAMPAIGNS)
            except (ValueError,OSError,KeyError,TypeError):
                registered=None
            if options.clean_rebuild or registered!=source:
                rta_campaigns.register(CAMPAIGNS,source,con_cache.report)
            rta_campaigns.atomic(CAMPAIGNS/"selected.path",str(source).encode())
            con_cache.report(11,"Checking campaign index")
            con_cache.prepare(CAMPAIGNS,path,game,build=True,clean=options.clean_rebuild,progress=con_cache.report)
            con_cache.report(100,"Campaign ready")
        return 0
    if options.rebuild or options.build_only or not binary.exists():
        if number != 1:
            raise ValueError("Build this ISO in the first instance before opening another.")
        args = [sys.executable, "-I", "scripts/rta_build.py", str(path)]
        if options.clean_rebuild:
            args.append("--clean")
        flag=data/"full-content.txt"
        build_env=dict(os.environ, RTA_FULL_CONTENT="1" if flag.is_file() and flag.read_text().strip()=="1" else "0")
        subprocess.run(args, cwd=ENGINE, check=True, env=build_env)
    if not os.access(binary,os.X_OK):
        raise ValueError("No executable game build found. Try --rebuild.")
    if number == 1:
        DISC.write_text(str(path))
    if options.build_only:
        return 0
    import rta_content
    shared = SAVES/"Reborn"
    digest, payload, status, names = rta_content.launch(ROOT/"Content", game, shared/"Universal", binary,with_names=True)
    if status == "modified":
        print("Modified Reborn content detected. Playing offline with separate saves.", flush=True)
        shared = shared/"Modified"/digest
        options.offline = True
    progress = shared/"Universal"
    import rta_library
    version = ""
    if number == 1:
        with rta_library.gameplay(digest, payload):
            version = rta_library.prepare(progress)
    saves.mkdir(parents=True,exist_ok=True)
    session = progress if number==1 else saves
    if number!=1:
        print("Shared progress is read-only here. Save permanently in the first window.")
    progress.mkdir(parents=True, exist_ok=True)
    settings = data / "display.txt"
    mode,aspect,scale,full = display_settings(data)
    w,h=MODES[mode].split("x")
    env=dict(os.environ,RTA_SAVES=str(progress),RTA_READONLY=str(int(number!=1)),PS2_KEYS=str(data/"keys.ini"),
             RTA_LIBRARY_SESSION=rta_library.identifier(),RTA_LIBRARY_GAME=game,RTA_LIBRARY_BASE=version,
             RTA_MODES=",".join(MODES),RTA_WIDTH=w,RTA_HEIGHT=h,RTA_ASPECT=RATIOS[aspect],
             RTA_FULL=str(full),PS2_SCALE=str(scale),RTA_TEXT="1",RTA_INSTANCE=str(number),PS2_WINDOW_TITLE="Champions - Return to Arms"+suffix+(" (temporary saves)" if number>1 else ""))
    visual=visual_settings(data)
    env["RTA_CONTENT_HASH"], env["RTA_CONTENT_V1"] = digest, payload
    env.pop("RTA_CON_PROFILE", None)
    env["RTA_CON_ROOT"]=str(CAMPAIGNS)
    env["RTA_CON_ENGINE"]=str(ENGINE)
    env.pop("RTA_CON_ASSETS", None)
    donor = rta_campaigns.registry(CAMPAIGNS, game)["con"]
    if donor["profile"]:
        import con_cache,fcntl
        try:
            assets_lock=(CAMPAIGNS/".assets.lock").open("a+b")
            fcntl.flock(assets_lock,fcntl.LOCK_SH|fcntl.LOCK_NB)
            selected=CAMPAIGNS/"selected.path"
            assets=con_cache.prepare(CAMPAIGNS,path,game)
            matches=not selected.exists() or selected.read_text()==donor["path"]
            if not assets and number==1 and matches and con_cache.can_adapt(CAMPAIGNS,path,game):
                fcntl.flock(assets_lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
                # Recheck the selection after upgrading the shared lock.
                if (selected.exists() and selected.read_text()!=donor["path"]) or str(rta_campaigns.load(CAMPAIGNS)[0])!=donor["path"]:
                    raise ValueError("CON selection changed. Select Play again.")
                assets=con_cache.prepare(CAMPAIGNS,path,game,adapt=True,progress=con_cache.report)
                fcntl.flock(assets_lock,fcntl.LOCK_SH)
            if assets and matches:
                env["RTA_CON_PROFILE"]=donor["profile"]
                env["RTA_CON_ASSETS"]=str(assets)
                visual |= NATIVE_MODE
            else:
                print("Build CON on the Play tab to enable it.")
        except (OSError,ValueError,KeyError,TypeError) as exc:
            print("CON unavailable, starting Return to Arms.",exc,file=sys.stderr)
    env["RTA_ITEM_NAMES"] = names
    env["RTA_VISUAL"]=str(visual)
    env["RTA_SHADOW_QUALITY"]=str(shadow_quality(data))
    env["RTA_GEOMETRY"]=str(geometry_settings(data))
    env["RTA_TONE"]=str(tone_settings(data,visual))
    env["RTA_LOOT_BEAMS"]="1" if loot_beams(data) else "0"
    env["RTA_GROUND_DETAILS"]="1" if ground_details(data) else "0"
    env["RTA_FPS"]="1" if show_fps(data) else "0"
    env["RTA_RENDER_HZ"]=str(render_hz(data))
    env["RTA_GRAPHICS_API"]=str(graphics_api(data))
    if env.get("RTA_TERRAIN_PASS")=="native-only":
        del env["RTA_TERRAIN_PASS"]
    index=data/"Textures"/"textures_index.tsv"
    env.setdefault("RTA_UI_DIR",str(index.parent/"UI"))
    if visual&32:
        env.setdefault("RTA_MATERIAL_DIR",str(index.parent))
    if visual&32 and index.is_file():
        env.setdefault("PS2_TEX_OVERRIDE_DIR",str(index))
    env.pop("RTA_LAUNCH_SLOT",None)
    launch_source=configure_controllers(env)
    env["RTA_GLYPHS"]=glyph_settings(data)
    env["RTA_CONFIRM_CAMPAIGN"]="1" if confirm_campaign(data) else "0"
    env["RTA_PROFILE_NAME"]=profile_name(data)
    env["RTA_CHAT_PAD"]=str(chat_pad(data))
    env["RTA_PAD"]=pad_settings(data)
    env["RTA_PAD_EXCLUSIVE"]="0" if (data/"mixed-input").is_file() else "1"
    if (data/"trace-controller").is_file():
        env["PS2_PAD_LOG"]="1"
    env.pop("RTA_ROOM_CONFIGURED",None)
    env.pop("RTA_ROOM_PIPE",None)
    if options.offline:
        env.pop("RTA_ROOM_URL",None)
    cmd=[str(binary),"--disc",str(path),"--fullscreen" if full else "--window",
         "--game-dir","games/"+game,"--quick-dir",str(saves),"--no-record","--memcard",str(session/"session")]
    if aspect:
        cmd.append("--widescreen")
    from updates import room_url
    base = INSTALL_ROOT
    url = room_url(base)
    env.pop("RTA_ROOM_URL",None)
    bridge = ROOT/"Linux/Bridge"
    if not options.offline and url and not bridge.is_file() and not shutil.which("dotnet"):
        print("Starting offline. Install the .NET 10 SDK for Internet Game.",file=sys.stderr)
        options.offline=True
    if not options.offline and url:
        env["RTA_ROOM_URL"] = url
        env["RTA_PROJECT_ROOT"] = str(base)
        if bridge.is_file():
            cmd=[str(bridge)]+cmd
        else:
            project=ROOT/"Linux/Bridge.csproj"
            subprocess.run(["dotnet","build",str(project),"-c","Release"],check=True)
            cmd=["dotnet",str(ROOT/"Linux/bin/Release/net10.0/Bridge.dll")]+cmd
    print("Starting game...",flush=True)
    with subprocess.Popen(cmd,cwd=ENGINE,env=env,stderr=subprocess.PIPE,text=True,errors="replace") as child:
        trace = None
        if env.get("PS2_PAD_LOG") == "1":
            try:
                trace = (data/("controller"+suffix+".log")).open("w", encoding="utf8", buffering=1)
                trace.write(f"Launch {launch_source}, Steam Controller driver {env.get('SDL_JOYSTICK_HIDAPI_STEAM','default')}, "
                            f"Deck driver {env.get('SDL_JOYSTICK_HIDAPI_STEAMDECK','default')}\n")
                trace.write(f"Buttons {env['RTA_PAD']}, exclusive {env['RTA_PAD_EXCLUSIVE']}\n")
            except OSError as exc:
                print(f"Controller log unavailable: {exc}", file=sys.stderr)
        remaining = 4000
        for line in child.stderr:
            if trace and line.startswith("[pad]"):
                try:
                    trace.write(line)
                    remaining -= 1
                    if not remaining:
                        trace.close()
                        trace = None
                except OSError:
                    trace = None
            sys.stderr.write(line)
            if line.startswith("[room]"):
                try:
                    with (data/"room.log").open("w" if line.startswith("[room] P") else "a", encoding="utf-8") as log:
                        log.write(line)
                except OSError:
                    pass
            beams=re.fullmatch(r"\[rta-loot-beams\] ([01])",line.strip())
            if beams:
                (data/"loot-beams.txt").write_text(beams[1])
            details=re.fullmatch(r"\[rta-ground-details\] ([01])",line.strip())
            if details:
                (data/"ground-details.txt").write_text(details[1])
            fps_line=re.fullmatch(r"\[rta-fps\] ([01])",line.strip())
            if fps_line:
                (data/"fps.txt").write_text(fps_line[1])
            hz_line=re.fullmatch(r"\[rta-hz\] (0|90|120|144|165|240)",line.strip())
            if hz_line:
                (data/"render-hz.txt").write_text(hz_line[1])
            shadow_line=re.fullmatch(r"\[rta-shadow-quality\] ([1-3])",line.strip())
            if shadow_line:
                (data/"shadow-quality.txt").write_text(shadow_line[1])
            geometry_line=re.fullmatch(r"\[rta-geometry\] ([0-3])",line.strip())
            if geometry_line:
                (data/"geometry.txt").write_text(geometry_line[1])
            tone_line=re.fullmatch(r"\[rta-tone\] ([0-9]{1,3})",line.strip())
            if tone_line and valid_tone(int(tone_line[1])):
                (data/"tone.txt").write_text(tone_line[1])
            api_line=re.fullmatch(r"\[rta-api\] ([01])",line.strip())
            if api_line:
                (data/"graphics-api.txt").write_text(api_line[1])
            visual_line=re.fullmatch(r"\[rta-visual\] ([0-9]{1,10})",line.strip())
            if visual_line and int(visual_line[1])<=VISUAL_MASK:
                (data/"visual.txt").write_text(visual_line[1])
            confirm=re.fullmatch(r"\[rta-confirm-campaign\] ([01])",line.strip())
            if confirm:
                (data/"confirm-campaign.txt").write_text(confirm[1])
            online=re.fullmatch(r"\[rta-online\] ([0-8]) ([a-zA-Z0-9 _-]{1,10})",line.strip())
            if online:
                (data/"profile-name.txt").write_text(online[2])
                (data/"chat-pad.txt").write_text(online[1])
            quick=re.fullmatch(r"\[rta-(full|scale)\] ([0-4])",line.strip())
            if quick:
                mode,aspect,scale,full=display_settings(data)
                if quick[1]=="full" and quick[2] in ("0","1"):
                    full=int(quick[2])
                elif quick[1]=="scale" and quick[2]!="0":
                    scale=int(quick[2])
                settings.write_text(f"{mode} {aspect} {scale} {full}")
            if line.strip() in ("[rta-glyphs] xbox","[rta-glyphs] playstation"):
                (data/"glyphs.txt").write_text(line.split()[1])
            match=re.fullmatch(r"\[rta-display\] (\d+ \d+ \d+ \d+)\s*",line)
            if match:
                settings.write_text(match[1])
        if trace:
            trace.close()
        return child.wait()


if __name__=="__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
