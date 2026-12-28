"""Verify and install the two local archives produced by Release.ps1 -PrepareOnly."""
from pathlib import Path
import hashlib
import json
import os
import shutil
import sys
import tarfile
import tempfile
import zipfile

root = Path(__file__).resolve().parents[1]
preview = root / "engine/build/release-preview"
sys.path.insert(0, str(root / "engine/scripts"))
import rta_content

windows = "Champions-Setup.zip"
linux = "Champions-Setup-Linux.tar.gz"
_, pack, loader = rta_content.distribution(root / "Content")
sources = (root / "Packaging/release-files.txt").read_text(encoding="utf-8").splitlines()


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(files, is_linux):
    expected = {n for n in sources if not is_linux or
                (n.startswith("engine/") and not n.endswith((".cmd", ".ps1", ".bat")))}
    check(not (expected - files.keys()), str(expected - files.keys()))
    check(files["Content/Reborn.pak"] == pack, "Gameplay pack mismatch")
    check(files["VERSION"].strip() == (root / "VERSION").read_bytes().strip(), "Version mismatch")
    for name, data in files.items():
        if name == "Content/Reborn.pak":
            continue
        path = root / name
        if name == "ChampionsReborn.exe":
            path = preview / "Launcher/release" / name
        elif name.startswith("engine/prebuilt/win32/"):
            path = root / "engine/build/package-win32" / path.name
        elif name == "Linux/Bridge":
            path = root / "Linux/bin/portable/Bridge"
        elif name.startswith("Linux/dotnet/"):
            continue
        elif name == "Champions.sh":
            path = root / "Linux/Champions.sh"
        expected_data = loader if name == "engine/scripts/rta_content.py" else path.read_bytes()
        if is_linux and path.suffix in {".py", ".sh", ".cs", ".csproj", ".md", ".lock"}:
            expected_data = expected_data.replace(b"\r\n", b"\n")
        if name == "Champions.sh":
            expected_data = expected_data.replace(b'cd "$(dirname "$0")/.."', b'cd "$(dirname "$0")"')
        check(data == expected_data, "Stale package member " + name)
    print("Linux" if is_linux else "Windows", len(files), "members verified")


with zipfile.ZipFile(preview / windows) as z:
    win = {n: z.read(n) for n in z.namelist()}
    check(len(win) == len(z.namelist()) and win["ChampionsReborn.exe"].startswith(b"MZ"), windows)
    verify(win, False)
    prefix = "engine/prebuilt/win32/"
    manifest = json.loads(win[prefix + "manifest.json"])
    for name in ("eerecomp.exe", "vurecomp.exe", "libps2runtime.a"):
        check(hashlib.sha256(win[prefix + name]).hexdigest() == manifest[name], name)
with tarfile.open(preview / linux) as t:
    lin = {}
    for member in t:
        check(member.isfile() and member.name.startswith("Champions-Reborn/"), member.name)
        name = member.name.split("/", 1)[1]
        check(name not in lin and ".." not in Path(name).parts and not Path(name).is_absolute(), name)
        lin[name] = t.extractfile(member).read()
    for name in ("Champions.sh", "Linux/Bridge"):
        check(t.getmember("Champions-Reborn/" + name).mode & 0o111, name)
    check(lin["Linux/Bridge"].startswith(b"\x7fELF"), linux)
    verify(lin, True)
common = win.keys() & lin.keys()
for name in common:
    check(win[name].replace(b"\r\n", b"\n") == lin[name].replace(b"\r\n", b"\n"), name)
print(len(common), "common members match")

with tempfile.TemporaryDirectory(dir=preview) as tmp:
    staged = Path(tmp)
    hashes = {}
    for name in (linux, windows):
        hashes[name] = digest(preview / name)
        shutil.copy2(preview / name, staged / name)
        check(digest(staged / name) == hashes[name], name)
    for name in hashes:
        os.replace(staged / name, root / name)
        check(digest(root / name) == hashes[name], name)
    sums = "".join(f"{value}  {name}\n" for name, value in hashes.items())
    (preview / "SHA256SUMS.txt").write_bytes(sums.encode("ascii"))
    print(sums)
