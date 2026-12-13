"""Linux front end. Only the player's PC reads the disc or builds the game."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "engine"
GAME = ENGINE / "build/native-rta/ps2run"
DATA = Path(os.getenv("XDG_DATA_HOME") or Path.home()/".local/share").absolute() / "ChampionsReborn"
SAVES = DATA / "Saves"
DISC = DATA / "disc.path"
DIGEST = "9303D09AD9DFC9943E74ED67EAEFDE54AEC9E9366F63F39B0F7EF7C0E509EA86"
MODES = "640x480,960x720,1280x720,1280x960,1920x1080,1920x1200,2560x1080,2560x1440,3440x1440,3840x1080,3840x2160,5120x1440,7680x2160".split(",")
RATIOS = ["4:3","16:9","16:10","21:9","32:9"]


def validate(path):
    if not path.is_file():
        raise ValueError("Select the original US v2.00 ISO.")
    print("Checking ISO: USA v2.00", flush=True)
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(4*1024*1024), b""):
            sha.update(chunk)
    if sha.hexdigest().upper() != DIGEST:
        raise ValueError("ISO checksum mismatch. This build supports the US v2.00 disc only.")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("iso", nargs="?", type=Path)
    parser.add_argument("--rebuild", action="store_true")
    parser.add_argument("--build-only", action="store_true")
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--choose", action="store_true")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--update",action="store_true",help="Install the latest stable release and rebuild")
    parser.add_argument("--auto-update",choices=["on","off"],help="Set automatic updates for this installation")
    options = parser.parse_args()
    os.umask(0o077)
    progress = SAVES / "Progress"
    progress.mkdir(parents=True, exist_ok=True)
    from updates import manage
    if manage(ROOT, options, DISC):
        return 0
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
            selected = filedialog.askopenfilename(title="Champions Reborn | ISO: USA v2.00",
                filetypes=[("Disc image", "*.iso *.ISO"), ("All files","*")])
            root.destroy()
        except (ImportError, RuntimeError) as exc:
            raise ValueError("Pass the ISO path to Champions.sh or install python3-tk.") from exc
        if not selected:
            return 0
        path = Path(selected)
    path = path.expanduser().resolve()
    if options.rebuild or options.build_only or not GAME.exists() or not DISC.exists() or DISC.read_text()!=str(path):
        validate(path)
        if options.rebuild or options.build_only or not GAME.exists():
            subprocess.run(["bash","scripts/port.sh","rta",str(path),"--native-only"],
                           cwd=ENGINE, env=dict(os.environ,RTA_DIRECT="1"), check=True)
        if not os.access(GAME,os.X_OK):
            raise ValueError("No executable game build found. Try --rebuild.")
        DISC.write_text(str(path))
    if options.build_only:
        return 0
    settings = DATA / "display.txt"
    mode, aspect, scale, full = 2,1,2,0
    if settings.exists():
        values = settings.read_text().split()
        if len(values)==4 and all(v.isdigit() for v in values):
            m,a,s,f=map(int,values)
            if m<len(MODES) and a<len(RATIOS) and 1<=s<=4 and f<=1:
                mode,aspect,scale,full=m,a,s,f
    w,h=MODES[mode].split("x")
    env=dict(os.environ,RTA_SAVES=str(progress),PS2_KEYS=str(DATA/"keys.ini"),
             RTA_MODES=",".join(MODES),RTA_WIDTH=w,RTA_HEIGHT=h,RTA_ASPECT=RATIOS[aspect],
             RTA_FULL=str(full),PS2_SCALE=str(scale),RTA_TEXT="1",PS2_WINDOW_TITLE="Champions - Return to Arms")
    env.pop("RTA_ROOM_CONFIGURED",None)
    env.pop("RTA_ROOM_PIPE",None)
    cmd=[str(GAME),"--disc",str(path),"--fullscreen" if full else "--window",
         "--game-dir","games/rta","--quick-dir",str(SAVES),"--no-record","--memcard",str(progress/"session")]
    if aspect:
        cmd.append("--widescreen")
    if options.resume:
        cmd.extend(["--load-state","newest"])
    url = ROOT / "rooms.url.txt"
    if ROOT.parent.name == ".updates" and (ROOT.parent.parent / "rooms.url.txt").is_file():
        url = ROOT.parent.parent / "rooms.url.txt"
    if not options.offline and url.is_file() and not shutil.which("dotnet"):
        print("Starting offline. Install the .NET 10 SDK for Internet Game.",file=sys.stderr)
        options.offline=True
    if not options.offline and url.is_file():
        env["RTA_ROOM_URL"]=url.read_text(encoding="utf-8-sig").strip()
        if not env["RTA_ROOM_URL"].startswith("wss://"):
            raise ValueError("Expected a secure wss:// room URL. Use --offline to skip it.")
        project=ROOT/"Linux/Bridge.csproj"
        subprocess.run(["dotnet","build",str(project),"-c","Release"],check=True)
        cmd=["dotnet",str(ROOT/"Linux/bin/Release/net10.0/Bridge.dll")]+cmd
    with subprocess.Popen(cmd,cwd=ENGINE,env=env,stderr=subprocess.PIPE,text=True,errors="replace") as child:
        for line in child.stderr:
            sys.stderr.write(line)
            if line.startswith("[room]"):
                try:
                    with (DATA/"room.log").open("w" if line.startswith("[room] P") else "a", encoding="utf-8") as log:
                        log.write(line)
                except OSError:
                    pass
            match=re.fullmatch(r"\[rta-display\] (\d+ \d+ \d+ \d+)\s*",line)
            if match:
                settings.write_text(match[1])
        return child.wait()


if __name__=="__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
