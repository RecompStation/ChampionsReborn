"""Stable per-installation Ninja trees, independent of staged release folders."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import threading
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ENGINE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ENGINE/"scripts"))
import rta_profile
import rta_progress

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
    paths.extend((engine/"tools").glob("campaign_*.hpp"))
    for sub in SOURCES:
        paths.extend(p for p in (engine/sub).rglob("*")
                     if p.is_file() and "__pycache__" not in p.parts and p.suffix != ".pyc"
                     and not (sub == "tests" and p.suffix == ".py")
                     and p.name != "probe_online.py")
    return {p.relative_to(engine).as_posix(): rta_profile.digest(p) for p in paths}


def translation_changed(changed):
    # Launcher cache, disc selection and save helpers do not feed translation.
    ignored = {"scripts/rta_build.py", "scripts/rta_index.py", "scripts/rta_saves.py", "scripts/rta_content.py", "scripts/rta_skill_trees.py", "scripts/rta_pack_art.py", "scripts/rta_progress.py", "scripts/rta_components.py"}
    ignored.update({"scripts/con_cache.py", "scripts/rta_con_select.py", "scripts/update_cleanup.py"})
    return any(p.startswith(("scripts/", "recomp/", "tools/")) or p == "profiles.json"
               for p in changed - ignored if not p.startswith("tools/campaign_"))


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
            if (known.get("stamp") == stamp and known.get("sha") == p["sha256"]
                    or known.get(p["sha256"]) == stamp) and stat.st_size == p["size"]:
                return p
    print("Verifying ISO...", flush=True)
    profile = rta_profile.identify(iso)
    records = {k:v for k,v in read_json(record).items() if re.fullmatch("[A-F0-9]{64}", k)}
    records[profile["sha256"]] = stamp
    write_json(record, records)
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


TREE = re.compile(r"b-[a-z0-9_]{8}")
OWNER = ".rta-cache-owner"


def real_directory(path):
    return (path.is_dir() and not path.is_symlink()
            and not getattr(path.lstat(), "st_file_attributes", 0) & 0x400)


def prune_cache(cache, iso):
    # Called under the platform build lock, after any pointer replacement.
    # Unreadable pointers mean we cannot safely determine which trees are live.
    entries = list(cache.iterdir())
    live = set()
    for pointer in entries:
        if pointer.suffix == ".json" and pointer.name != "disc.json":
            name = read_json(pointer).get("dir")
            if not isinstance(name, str) or not TREE.fullmatch(name):
                return
            live.add(name)
    for tree in entries:
        if tree.name in live or not TREE.fullmatch(tree.name):
            continue
        try:
            if not real_directory(tree) or tree.resolve() in iso.resolve().parents:
                continue
            if read_json(tree/OWNER) != {"dir": tree.name}:
                continue
            shutil.rmtree(tree)
        except OSError as exc:
            print(f"Could not remove old cache {tree}: {exc}", file=sys.stderr)


@contextmanager
def cache_session(cache, iso):
    with lock(cache):
        try:
            yield
        finally:
            try:
                if real_directory(cache) and real_directory(cache.parent):
                    prune_cache(cache, iso)
            except OSError as exc:
                print(f"Cache cleanup skipped: {exc}", file=sys.stderr)



CONTENT_FORMAT = b"CRPACK02"


def content_valid(path, digest):
    try:
        with path.open("rb") as stream:
            header = stream.read(56)
            if len(header) != 56 or header[:40] != CONTENT_FORMAT + bytes.fromhex(digest):
                return False
            offset, count, _ = struct.unpack_from("<QII", header, 40)
            return 0 < count <= 1500000 and offset >= 56 and path.stat().st_size == offset + count * 24
    except OSError:
        return False


def import_content(iso, profile, clean=False):
    if profile.get("patchSet") == "original":
        return
    game = profile["game"]
    folder = ENGINE/"games"/game
    dest = folder/"native.pack"
    index = folder/"native.idx"
    if index.stat().st_size <= 52 or os.environ.get("RTA_CONTENT") == "0":
        return
    full = os.environ.get("RTA_FULL_CONTENT") == "1"
    digest = profile["sha256"]
    marker = folder/"native.pack.json"
    stamp = {"disc":digest, "format":CONTENT_FORMAT.decode(), "full":full, "clips":3, "metadata":1}
    if not clean and content_valid(dest, digest):
        info = dest.stat()
        if read_json(marker) == dict(stamp, size=info.st_size, modified=info.st_mtime_ns):
            print("Reusing native content.", flush=True)
            return
    base = installation(ENGINE.parent)
    if not clean and base != ENGINE.parent:
        # Staged updates use a fresh game directory. Link only completed
        # same-edition libraries, with independent replacement on rebuild.
        current = base/".updates"/"current"
        active = current.read_text().strip() if current.is_file() else ""
        roots = [base]
        if re.fullmatch("[0-9a-f]{32}", active):
            roots.insert(0, current.parent/active)
        for other in roots:
            src = other/"engine"/"games"/game/"native.pack"
            if not content_valid(src,digest):
                continue
            info = src.stat()
            record = dict(stamp, size=info.st_size, modified=info.st_mtime_ns)
            if read_json(src.with_suffix(".pack.json")) != record:
                continue
            try:
                with tempfile.TemporaryDirectory(prefix=".link-", dir=folder) as tmp:
                    link = Path(tmp)/dest.name
                    os.link(src,link)
                    link.replace(dest)
                write_json(marker,record)
                print("Reusing installed native content.",flush=True)
                return
            except OSError:
                continue
    # Build beside the destination. Never discard the last usable library
    # until the replacement has passed validation.
    minimum = (10 if full else 2) << 30
    if shutil.disk_usage(folder).free < minimum:
        if full:
            raise RuntimeError("Full import requires 10 GiB free. Disable full import or free space.")
        print("Low disk space. Retaining ISO streaming.", flush=True)
        return
    print("Converting native assets ("+("full" if full else "compact")+")...", flush=True)
    runner = ENGINE/"build"/("native-"+game)/RUNNER
    with tempfile.TemporaryDirectory(prefix=".import-", dir=folder) as stage:
        pending = Path(stage)/"native.pack"
        env = dict(os.environ, RTA_VISUAL="65552", RTA_FULL_CONTENT="1" if full else "0")
        import rta_assets
        disc = rta_assets.Disc(iso)
        try:
            with (Path(stage)/"clips.bin").open("wb") as ranges:
                for extent in disc.archives.values():
                    for key, size, at, _ in rta_assets.scene.entries(disc.file, *extent):
                        if key.endswith(".anm"):
                            ranges.write(struct.pack("<QI", at, size))
        finally:
            disc.file.close()
        subprocess.run([runner,"--import-content",folder,iso,pending], cwd=ENGINE,env=env,check=True)
        if not content_valid(pending, digest):
            raise RuntimeError("Invalid imported content, retaining previous library")
        pending.replace(dest)
        info = dest.stat()
        write_json(marker, dict(stamp, size=info.st_size, modified=info.st_mtime_ns))
        print("Native content ready (%d MiB)." % (info.st_size >> 20), flush=True)

def build(iso, clean=False):
    progress = rta_progress.Progress()
    progress.show(1, "Verifying ISO")
    cache = installation(ENGINE.parent)/".rta-build"/sys.platform
    with cache_session(cache, iso):
        profile = select_profile(iso, cache, clean)
        game = profile["game"]
        progress.show(6, "Checking build cache")
        files = inputs(ENGINE)
        key = tool_key(files)
        pointer = cache/(game+".json")
        previous = read_json(pointer)
        name = previous.get("dir", "")
        work = cache/name if isinstance(name, str) and TREE.fullmatch(name) else cache
        if work != cache and not real_directory(work):
            work = cache
        state = read_json(work/"complete.json")
        # Adopt the currently referenced pre-cleanup build, never arbitrary folders.
        if (work != cache and state.get("profile") == profile["sha256"]
                and isinstance(state.get("files"), dict) and not (work/OWNER).exists()):
            write_json(work/OWNER, {"dir": work.name})
        # Missing commit marker, moved installation, removed sources or tool
        # changes require a fresh CMake tree. Never clean the playable release.
        if (clean or work == cache or state.get("profile") != profile["sha256"]
                or state.get("tools") != key or not isinstance(state.get("files"), dict)
                or state["files"].keys() - files.keys()
                or not (work/"build"/("native-"+game)/"build.ninja").is_file()
                or not (work/"generated"/game/"units.hpp").is_file()
                or state.get("generated") != generated_files(work, game)):
            work = Path(tempfile.mkdtemp(prefix="b-", dir=cache))
            write_json(work/OWNER, {"dir": work.name})
            state = {}
        marker = work/"complete.json"
        if marker.exists():
            marker.unlink()
        changed = set()
        for path, digest in files.items():
            if copy_changed(ENGINE/path, work/path, digest) or state.get("files", {}).get(path) != digest:
                changed.add(path)
        env = dict(os.environ, RTA_DIRECT="1", RTA_PROFILE_CACHE=str(cache),
                   RTA_COMPONENTS=str(ENGINE/"prebuilt"/sys.platform),
                   RTA_COMPONENT_CACHE=str(cache/"components"), PS2_JOBS=rta_progress.jobs())
        env.setdefault("RTA_FAST_VU", "1")
        env.pop("RTA_PACKAGE_DIR", None)
        print("Compiler job limit:", env["PS2_JOBS"], flush=True)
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
        progress.show(10, "Preparing tools and asset index")
        import rta_index
        folder = ENGINE/"games"/game
        folder.mkdir(parents=True, exist_ok=True)
        # Index in the private build tree. Publish only after compilation
        # succeeds, so a failed build cannot replace the active game index.
        staging = work/"games"/game
        staging.mkdir(parents=True, exist_ok=True)
        target = folder/"native.idx"
        if not clean and not (staging/"native.idx").exists() and target.is_file():
            copy_changed(target, staging/"native.idx")
        (work/"build").mkdir(exist_ok=True)
        (work/"build/launcher-stage").unlink(missing_ok=True)
        using_kit = work/"build/launcher-kit"
        using_kit.unlink(missing_ok=True)
        stop = threading.Event()
        with ThreadPoolExecutor(max_workers=2) as pool:
            index = pool.submit(rta_index.index, iso, staging, profile["sha256"])
            monitor = pool.submit(progress.monitor, work, game, stop)
            try:
                subprocess.run(args, cwd=work, env=env, check=True)
            except subprocess.CalledProcessError:
                if not using_kit.is_file():
                    raise
                print("Build with cached components failed. Retrying with local sources.", flush=True)
                env.pop("RTA_COMPONENT_CACHE")
                subprocess.run(args, cwd=work, env=env, check=True)
            finally:
                stop.set()
                monitor.result()
            progress.show(80, "Finalizing asset index")
            index.result()
        progress.show(84, "Installing game files")
        publish(work, ENGINE, profile)
        copy_changed(staging/"native.idx", target)
        # A conversion failure must not discard a successful compilation.
        write_json(marker, {"profile":profile["sha256"], "files":files, "tools":key,
                            "generated":generated_files(work, game)})
        write_json(pointer, {"dir":work.name})
        progress.show(88, "Preparing game assets")
        import_content(iso, profile, clean)
        progress.show(100, "Build complete")
        print("Game build ready.", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("iso", type=Path)
    parser.add_argument("--clean", action="store_true")
    parser.add_argument("--check-cache", action="store_true", help=argparse.SUPPRESS)
    options = parser.parse_args()
    if options.check_cache:
        from contextlib import redirect_stdout
        with redirect_stdout(sys.stderr):
            selected = select_profile(options.iso.resolve(), Path(os.environ["RTA_PROFILE_CACHE"]), False)
        print(selected["game"])
        sys.exit(0)
    build(options.iso.resolve(), options.clean)
