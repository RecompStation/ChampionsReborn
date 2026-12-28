"""Retire standalone update stages on the next successful primary launch."""
import json
import os
from pathlib import Path
import re
import shutil
import stat
import sys


STAGE = re.compile(r"[0-9a-f]{32}")
ROOT_FILES = {
    "Content", "engine", "Launcher", "Linux", "Build-RTA.ps1", "ChampionsReborn.exe",
    "Champions.sh", "CHANGELOG.md", "LICENSE", "README.txt", "VERSION", "project.json",
    "rooms.url.txt", "disc.path", "disc.path.json", "launcher-build.log", ".build.lock",
    ".pending", ".previous", "activate", "download.tar.gz",
}


def linked(path):
    info = path.lstat()
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, "st_file_attributes", 0) & 0x400)


def identity(path):
    data = json.loads((path/"project.json").read_text(encoding="utf-8-sig"))
    if isinstance(data, dict) and data.get("projectId") and data.get("updateRepository"):
        return data["projectId"], data["updateRepository"]
    return None


def version(path):
    value = (path/"VERSION").read_text().strip()
    if not re.fullmatch(r"[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}", value):
        raise ValueError("Invalid update version")
    return tuple(map(int, value.split(".")))


def built(path, windows):
    runner = "ps2run.exe" if windows else "ps2run"
    return any((path/"engine/build"/name/runner).is_file()
               for name in ("native-rta", "native-rta-eu-101"))


def in_use(stage):
    # The launcher checks its instance slots first. Also protect a game
    # that has outlived the launcher or was started independently.
    if os.name == "nt":
        for exe in [stage/"ChampionsReborn.exe", *stage.glob("engine/build/native-*/ps2run.exe")]:
            if exe.is_file():
                # Windows denies write access to a mapped executable.
                with exe.open("r+b"):
                    pass
    elif sys.platform == "linux":
        for proc in Path("/proc").iterdir():
            if proc.name.isdigit():
                try:
                    if stage in Path(os.readlink(proc/"exe")).parents:
                        return True
                except (FileNotFoundError, PermissionError, ProcessLookupError):
                    continue
    return False


def safe_tree(stage):
    # Never follow a junction. Leave unfamiliar top-level files, save data
    # and disc images alone, even in an otherwise recognised stage.
    if linked(stage) or any(p.name not in ROOT_FILES for p in stage.iterdir()):
        return False
    def fail(error):
        raise error
    for parent, dirs, files in os.walk(stage, onerror=fail):
        for name in dirs + files:
            item = Path(parent)/name
            if (linked(item) or name.lower() in {"saves", "universal", "settings.json", "keys.ini", ".git"}
                    or item.suffix.lower() in {".iso", ".sav", ".ps2", ".state", ".mcd"}):
                return False
    # Before 0.4.5 each campaign lived inside its own update. Keep the
    # migration source until this disc pairing has a shared cache.
    shared = stage.parent.parent/".rta-build/con-assets"
    legacy = stage/"engine/build/con-assets"
    for pointer in legacy.glob("*/*/current"):
        if not (shared/pointer.relative_to(legacy)).is_file():
            return False
    return True


def candidates(root, windows):
    staged = root.parent.name == ".updates"
    base = root.parent.parent if staged else root
    updates = base/".updates"
    if (base/".git").exists() or not updates.is_dir() or linked(updates):
        return
    marker = updates/"current"
    current = root.name if staged else "-"
    launcher = "ChampionsReborn.exe" if windows else "Champions.sh"
    if not (root/launcher).is_file():
        return
    if staged:
        if not STAGE.fullmatch(current) or linked(root) or linked(marker) or marker.read_text().strip()!=current:
            return
        if not built(root, windows):
            return
    elif marker.exists():
        return
    project = identity(base)
    if not project or identity(root)!=project:
        return
    active = version(root)
    previous = None
    record = root/".previous"
    if staged and record.exists():
        if linked(record):
            return
        previous = record.read_text().strip()
        if previous==current or (previous!="-" and not STAGE.fullmatch(previous)):
            return
    older = []
    for stage in updates.iterdir():
        if not STAGE.fullmatch(stage.name) or stage.name==current:
            continue
        try:
            if linked(stage) or not stage.is_dir():
                continue
            pending = stage/".pending"
            if pending.is_file() and not linked(pending) and pending.read_text().strip()==current and stage.name!=previous:
                # Interrupted download/extraction/build by this installation.
                if not (stage/"project.json").exists() or identity(stage)==project:
                    yield stage
                continue
            if not staged or not (stage/launcher).is_file() or identity(stage)!=project:
                continue
            tag = version(stage)
            if tag<active:
                older.append((tag, stage))
        except (OSError, ValueError, RecursionError):
            continue
    # Pre-marker releases: prefer a completed build over a failed newer attempt.
    working = [(tag, p.name) for tag,p in older if built(p, windows)]
    if previous!="-" and not any(name==previous for _,name in working):
        previous = max(working, default=((), None))[1]
    for _,stage in older:
        if stage.name!=previous:
            yield stage


def cleanup(root, windows=os.name=="nt"):
    try:
        for stage in candidates(root, windows):
            try:
                if not safe_tree(stage) or in_use(stage):
                    continue
                marker = stage.parent/"current"
                if root.parent==stage.parent:
                    if marker.read_text().strip()!=root.name:
                        return
                elif marker.exists():
                    return
                shutil.rmtree(stage)
            except (OSError, ValueError) as exc:
                print(f"Update cleanup deferred for {stage.name}: {exc}",file=sys.stderr)
    except (OSError, ValueError, RecursionError) as exc:
        print(f"Update cleanup skipped: {exc}",file=sys.stderr)


if __name__=="__main__":
    cleanup(Path(__file__).resolve().parents[2])
