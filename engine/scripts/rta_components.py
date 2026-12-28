"""Only host tools and the engine. No game-specific build products."""
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXT = ".exe" if os.name == "nt" else ""
TOOLS = ("eerecomp"+EXT, "vurecomp"+EXT)
LIB = "libps2runtime.a"
FILES = (*TOOLS, LIB)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def signature(root, flags, compiler):
    key = hashlib.sha256()
    key.update(json.dumps([sys.platform, platform.machine(), platform.libc_ver(), flags,
                           compiler.split("InstalledDir:")[0], os.getenv("CFLAGS"), os.getenv("LDFLAGS")]).encode())
    # Package extraction can change timestamps and line endings.
    paths = [root/"CMakeLists.txt", root/"scripts/cxx.sh", root/"scripts/runtime.sh"]
    for name in ("runtime", "recomp", "cmake", "third_party/wgpu-native/include", "third_party/sdl2/include"):
        paths.extend(p for p in (root/name).rglob("*") if p.is_file())
    for path in sorted(paths):
        key.update(path.relative_to(root).as_posix().encode()+b"\0")
        key.update(hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n")).digest())
    return key.hexdigest()


def valid(folder, key):
    try:
        manifest = json.loads((folder/"manifest.json").read_text())
        return (isinstance(manifest, dict) and manifest.get("key") == key and
                all((folder/f).is_file() and not (folder/f).is_symlink() and
                    manifest.get(f) == digest(folder/f) for f in FILES))
    except (OSError, ValueError):
        return False


def store(folder, key, tools, runtime):
    folder.mkdir(parents=True, exist_ok=True)
    manifest = {"key": key}
    for name in FILES:
        source = runtime if name == LIB else tools/name
        tmp = folder/(name+".tmp")
        shutil.copy(source, tmp)
        manifest[name] = digest(tmp)
        tmp.replace(folder/name)
    tmp = folder/"manifest.tmp"
    tmp.write_text(json.dumps(manifest))
    tmp.replace(folder/"manifest.json")


def restore(key):
    local = Path(os.environ["RTA_COMPONENT_CACHE"])/key
    bundle = Path(os.environ["RTA_COMPONENTS"])
    for source in (bundle, local):
        if valid(source, key):
            target = ROOT/"build/kit"
            target.mkdir(parents=True, exist_ok=True)
            for name in FILES:
                out = target/name
                if not out.exists() or digest(out) != digest(source/name):
                    shutil.copy(source/name, out)
                if name != LIB:
                    out.chmod(0o755)
            print("Reusing packaged tools and engine." if source == bundle else
                  "Reusing shared tools and engine.", flush=True)
            return True
    return False


def package():
    # Build in an isolated tree containing only the source allowlist.
    # Never collect binaries from a player's native game build.
    home = ROOT.parent
    out = ROOT/"build"/("package-"+sys.platform)
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        work = Path(tmp)
        for name in (home/"Packaging/release-files.txt").read_text().splitlines():
            if name.startswith("engine/"):
                path = work/Path(name).relative_to("engine")
                path.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy(home/name, path)
                if path.suffix == ".sh":
                    path.chmod(0o755)
        if (ROOT/"third_party").exists():
            shutil.copytree(ROOT/"third_party", work/"third_party")
        env = dict(os.environ, RTA_PACKAGE_DIR=str(out), PS2_SHARED_RUNTIME="1")
        subprocess.run(["bash", "-ec", """
ROOT=$PWD
bash scripts/setup.sh --native-only
. scripts/cxx.sh
. scripts/runtime.sh
shared_runtime
python_cmd=python3
command -v python3 >/dev/null || python_cmd=python
"$python_cmd" -I scripts/rta_components.py save "$cxx_all" "$("$cxx_bin" --version)" "$runtime_lib"
"""], cwd=work, env=env, check=True)
    return out


if __name__ == "__main__":
    if sys.argv[1] == "package":
        package()
    else:
        action, flags, compiler = sys.argv[1:4]
        key = signature(ROOT, flags, compiler)
        if action == "restore":
            sys.exit(0 if restore(key) else 1)
        elif action == "save":
            target = (Path(os.environ["RTA_PACKAGE_DIR"]) if "RTA_PACKAGE_DIR" in os.environ
                      else Path(os.environ["RTA_COMPONENT_CACHE"])/key)
            store(target, key, ROOT/"build/tools", Path(sys.argv[4]))
