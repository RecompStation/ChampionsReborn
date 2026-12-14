"""Stable per-installation Ninja trees, independent of staged release folders."""
import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ENGINE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ENGINE/"scripts"))
import rta_profile

WINDOWS = os.name == "nt"
RUNNER = "ps2run.exe" if WINDOWS else "ps2run"
SOURCES = ("tests", "web", "assets", "cmake", "host", "recomp", "runtime", "scripts", "tools/ps2_disc_toolkit")


def installation(root):
    if root.parent.name == ".updates" and re.fullmatch("[0-9a-f]{32}", root.name):
        return root.parent.parent
    return root


@contextmanager
def lock(folder):
    folder.mkdir(parents=True, exist_ok=True)
    with (folder/"lock").open("a+b") as handle:
        handle.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise RuntimeError("Another Champions build is in progress.") from exc
        yield


def copy_changed(src, dest, digest=None):
    if dest.is_file() and (digest or rta_profile.digest(src)) == rta_profile.digest(dest):
        return False
    dest.parent.mkdir(parents=True, exist_ok=True)
    temp = dest.with_name(dest.name+".building")
    shutil.copy(src, temp)  # fresh timestamp, even for old archive entries
    temp.replace(dest)
    return True


def inputs(engine):
    paths = [engine/"CMakeLists.txt", engine/"profiles.json"]
    for sub in SOURCES:
        paths.extend(p for p in (engine/sub).rglob("*")
                     if p.is_file() and "__pycache__" not in p.parts and p.suffix != ".pyc"
                     and not (sub == "tests" and p.suffix == ".py")
                     and p.name != "probe_online.py")
    return {p.relative_to(engine).as_posix(): rta_profile.digest(p) for p in paths}


def translation_changed(changed):
    # The cache driver and run-time save helper are not translator inputs.
    ignored = {"scripts/rta_build.py", "scripts/rta_saves.py"}
    return any(p.startswith(("scripts/", "recomp/", "tools/")) or p == "profiles.json"
               for p in changed - ignored)


def generated_files(work, game):
    folder = work/"generated"/game
    return {p.name: rta_profile.digest(p) for p in folder.iterdir()
            if p.suffix in (".cpp", ".hpp")}


def read_json(path):
    try:
        data = json.loads(path.read_text(encoding="utf8"))
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def write_json(path, data):
    temp = path.with_suffix(".tmp")
    temp.write_text(json.dumps(data), encoding="utf8")
    temp.replace(path)


def tool_key(files):
    tools = {}
    for name in ("clang++", "cmake", "ninja", "bash"):
        path = Path(shutil.which(name) or name).resolve()
        if path.is_file():
            tools[name] = [str(path), path.stat().st_size, path.stat().st_mtime_ns]
    settings = {k: os.environ.get(k) for k in ("CC","CXX","CXXFLAGS","LDFLAGS","PS2_SHARED_RUNTIME")}
    scripts = {k:v for k,v in files.items() if k.startswith(("scripts/fetch_", "scripts/setup.", "scripts/cxx.", "scripts/portable."))}
    return [str(installation(ENGINE.parent)), tools, settings, scripts]


def select_profile(iso, cache, clean):
    stat = iso.stat()
    stamp = [str(iso), stat.st_size, stat.st_mtime_ns, stat.st_ctime_ns, stat.st_ino]
    record = cache/"disc.json"
    if not clean:
        known = read_json(record)
        for p in rta_profile.catalog():
            if known.get("stamp") == stamp and known.get("sha") == p["sha256"] and stat.st_size == p["size"]:
                return p
    print("Verifying ISO...", flush=True)
    profile = rta_profile.identify(iso)
    write_json(record, {"stamp":stamp, "sha":profile["sha256"]})
    return profile


def publish(work, engine, profile):
    game = profile["game"]
    native = Path("build")/("native-"+game)
    disc = Path("games")/game/"disc"
    rta_profile.verify_boot(profile, work/disc/profile["boot"])
    if not os.access(work/native/RUNNER, os.X_OK):
        raise RuntimeError("No completed native build")
    for name in ("SYSTEM.CNF", profile["boot"]):
        copy_changed(work/disc/name, engine/disc/name)
    if WINDOWS:
        for dll in (work/native).glob("*.dll"):
            copy_changed(dll, engine/native/dll.name)
        python = Path(sys.executable).parent
        target = engine/"tools/portable/python"
        if python.resolve() != target.resolve():
            for file in python.rglob("*"):
                if file.is_file() and "__pycache__" not in file.parts:
                    copy_changed(file, target/file.relative_to(python))
    copy_changed(work/native/RUNNER, engine/native/RUNNER)


def build(iso, clean=False):
    cache = installation(ENGINE.parent)/".rta-build"/sys.platform
    with lock(cache):
        profile = select_profile(iso, cache, clean)
        game = profile["game"]
        files = inputs(ENGINE)
        key = tool_key(files)
        pointer = cache/(game+".json")
        previous = read_json(pointer)
        name = previous.get("dir", "")
        work = cache/name if isinstance(name, str) and re.fullmatch(r"b-[a-z0-9_]{8}", name) else cache
        state = read_json(work/"complete.json")
        # Missing commit marker, moved installation, removed sources or tool
        # changes require a fresh CMake tree. Never clean the playable release.
        if (clean or work == cache or state.get("profile") != profile["sha256"]
                or state.get("tools") != key or not isinstance(state.get("files"), dict)
                or state["files"].keys() - files.keys()
                or not (work/"build"/("native-"+game)/"build.ninja").is_file()
                or not (work/"generated"/game/"units.hpp").is_file()
                or state.get("generated") != generated_files(work, game)):
            work = Path(tempfile.mkdtemp(prefix="b-", dir=cache))
            state = {}
        marker = work/"complete.json"
        if marker.exists():
            marker.unlink()
        changed = set()
        for path, digest in files.items():
            if copy_changed(ENGINE/path, work/path, digest) or state.get("files", {}).get(path) != digest:
                changed.add(path)
        env = dict(os.environ, RTA_DIRECT="1")
        env.pop("RTA_REUSE", None)
        env.pop("PS2_PORT_STOP", None)
        args = ["bash", "scripts/port.sh", game, iso.as_posix(), "--native-only"]
        if state and not translation_changed(changed):
            env["RTA_REUSE"] = "1"
            print(f"Reusing translation. Checking native dependencies ({len(changed)} changed files)...", flush=True)
        elif state:
            print("Refreshing game translation with cached build files...", flush=True)
        else:
            print("Preparing a full build for "+profile["label"], flush=True)
        subprocess.run(args, cwd=work, env=env, check=True)
        publish(work, ENGINE, profile)
        print("Game build ready.", flush=True)
        write_json(marker, {"profile":profile["sha256"], "files":files, "tools":key,
                            "generated":generated_files(work, game)})
        write_json(pointer, {"dir":work.name})


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("iso", type=Path)
    parser.add_argument("--clean", action="store_true")
    options = parser.parse_args()
    build(options.iso.resolve(), options.clean)
