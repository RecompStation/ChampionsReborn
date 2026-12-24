"""Install verified public releases alongside the existing Linux build."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
from urllib.error import HTTPError
from urllib.request import Request, urlopen
import uuid

REPO = "RecompStation/ChampionsReborn"
ASSET = "Champions-Setup-Linux.tar.gz"


def version(tag):
    if not re.fullmatch(r"v(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}", tag):
        return ()
    return tuple(map(int, tag[1:].split(".")))


def select_release(info, local):
    tag = info["tag_name"]
    if info["draft"] or info["prerelease"] or version(tag) <= version(local):
        return None
    for asset in info["assets"]:
        if asset["name"] == ASSET:
            digest = asset.get("digest") or ""
            if not re.fullmatch(r"sha256:[0-9a-fA-F]{64}", digest):
                raise ValueError("No valid release checksum")
            return tag, digest[7:].lower()
    raise ValueError("Missing Linux release package")


MAX_SETUP_BYTES = 96*1024*1024


def fetch(url, limit):
    with urlopen(Request(url, headers={"User-Agent":"ChampionsReborn-Launcher/1"}), timeout=12) as response:
        data = response.read(limit+1)
        if len(data) > limit:
            raise ValueError("Update download too large")
        return data


def unpack(archive, folder):
    with tarfile.open(archive, "r:gz") as tar:
        total = 0
        for entry in tar:
            parts = Path(entry.name).parts
            total += entry.size
            if (not entry.isfile() or len(parts)<2 or parts[0]!="Champions-Reborn"
                    or ".." in parts or total > 512*1024*1024):
                raise ValueError("Unexpected Linux package entry")
            target = folder.joinpath(*parts[1:])
            target.parent.mkdir(parents=True, exist_ok=True)
            with tar.extractfile(entry) as src, target.open("xb") as out:
                shutil.copyfileobj(src, out)
            if target.suffix == ".sh" or target == folder/"Linux/Bridge":
                target.chmod(0o700)


def install_release(root, base, iso):
    try:
        info = json.loads(fetch(f"https://api.github.com/repos/{REPO}/releases/latest", 4*1024*1024))
    except HTTPError as exc:
        if exc.code != 404:
            raise
        print("No public release found.")
        return
    release = select_release(info, "v"+(root/"VERSION").read_text().strip())
    if not release:
        print("No newer stable version available.")
        return
    tag, expected = release
    if (base/".git").exists():
        raise ValueError(f"{tag} available. Update this development checkout with Git.")
    if not iso or not iso.is_file():
        raise ValueError("Choose your ISO first.")
    print(f"Downloading {tag}...", flush=True)
    data = fetch(f"https://github.com/{REPO}/releases/download/{tag}/{ASSET}", MAX_SETUP_BYTES)
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError("Release checksum mismatch")
    folder = base/".updates"/uuid.uuid4().hex
    folder.mkdir(parents=True)
    archive = folder/"download.tar.gz"
    archive.write_bytes(data)
    unpack(archive, folder)
    archive.unlink()
    if "v"+(folder/"VERSION").read_text().strip() != tag:
        raise ValueError("Package version does not match tag")
    subprocess.run([str(folder/"Champions.sh"), str(iso.resolve()), "--build-only"], check=True)
    # A fresh staged build contains exactly one executable for the selected disc.
    binaries = list((folder/"engine/build").glob("native-rta*/ps2run"))
    if len(binaries)!=1 or not os.access(binaries[0], os.X_OK):
        raise ValueError("Incomplete build")
    marker = folder/"activate"
    marker.write_text(folder.name)
    marker.replace(folder.parent/"current")
    print(f"Installed {tag}.")
    return folder


def manage(root, options, disc):
    base = root.parent.parent if root.parent.name == ".updates" else root
    auto = base/".auto-update"
    if options.auto_update:
        if options.auto_update == "on":
            auto.touch()
        elif auto.exists():
            auto.unlink()
        print("Automatic updates", options.auto_update)
        if not options.update:
            return True
    if options.build_only or options.offline or options.choose or options.rebuild:
        if options.update:
            raise ValueError("Run --update separately.")
        return False
    if not options.update and (not auto.exists() or os.environ.get("RTA_UPDATED")):
        return False
    try:
        iso = options.iso or (Path(disc.read_text()) if disc.exists() else None)
        folder = install_release(root, base, iso)
        if folder and not options.update:
            os.execve(str(folder/"Champions.sh"), ["Champions.sh", *sys.argv[1:]], dict(os.environ,RTA_UPDATED="1"))
    except (OSError, ValueError, KeyError, TypeError, tarfile.TarError, subprocess.CalledProcessError) as exc:
        if options.update:
            raise ValueError(f"Update failed: {exc}") from exc
        print(f"Update skipped: {exc}", file=sys.stderr)
    return options.update
