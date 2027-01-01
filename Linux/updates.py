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

def project(root):
    """No implicit update or room provider for source checkouts."""
    def unique(pairs):
        if len(dict(pairs)) != len(pairs):
            raise ValueError("Duplicate setting")
        return dict(pairs)
    try:
        obj = json.loads((root/"project.json").read_text(encoding="utf-8-sig"), object_pairs_hook=unique)
        if not isinstance(obj, dict) or set(obj) != {"projectId", "projectName", "updateRepository"}:
            return None
        key, name, repo = (obj[k] for k in ("projectId", "projectName", "updateRepository"))
        if not (isinstance(name,str) and name.strip() and len(name)<=80
                and re.fullmatch(r"[a-z0-9][a-z0-9-]{0,62}",key)
                and isinstance(repo,str) and (not repo or re.fullmatch(
                    r"[A-Za-z0-9][A-Za-z0-9-]{0,38}/[A-Za-z0-9_][A-Za-z0-9_.-]{0,99}",repo))):
            return None
        if repo and (key=="champions-reborn") != (repo.lower()=="recompstation/championsreborn"):
            return None
        return key, repo
    except (OSError, ValueError, TypeError, RecursionError):
        return None


def same_project(base, stage):
    identity = project(base)
    return bool(identity and identity == project(stage) and
                (base/"project.json").read_bytes() == (stage/"project.json").read_bytes())


def room_url(base):
    if not project(base):
        return ""
    try:
        url = (base/"rooms.url.txt").read_text(encoding="utf-8-sig").strip()
        return url if re.fullmatch(r"wss://[A-Za-z0-9.-]+(?::[0-9]{1,5})?/rooms",url) else ""
    except (OSError, ValueError):
        return ""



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


def available_release(root, base):
    identity = project(base)
    if (base/".git").exists():
        raise ValueError("Update this development checkout with Git.")
    if not identity or not identity[1] or not same_project(base, root):
        raise ValueError("Updates disabled. Check project.json.")
    repo = identity[1]
    try:
        info = json.loads(fetch(f"https://api.github.com/repos/{repo}/releases/latest", 4*1024*1024))
    except HTTPError as exc:
        if exc.code != 404:
            raise
        return
    return select_release(info, "v"+(root/"VERSION").read_text().strip())


def install_release(root, base, iso):
    identity = project(base)
    release = available_release(root, base)
    return install_checked(root, base, iso, identity, release)


def install_checked(root, base, iso, identity, release):
    if not release:
        print("No newer stable version available.")
        return
    if not identity or project(base) != identity:
        raise ValueError("Project changed during update.")
    repo = identity[1]
    tag, expected = release
    print(f"Update required: {tag}", flush=True)
    if not iso or not iso.is_file():
        raise ValueError("Choose your ISO first.")
    print(f"Downloading {tag}...", flush=True)
    data = fetch(f"https://github.com/{repo}/releases/download/{tag}/{ASSET}", MAX_SETUP_BYTES)
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError("Release checksum mismatch")
    folder = base/".updates"/uuid.uuid4().hex
    folder.mkdir(parents=True)
    (folder/".pending").write_text(root.name if root.parent==folder.parent else "-")
    archive = folder/"download.tar.gz"
    archive.write_bytes(data)
    unpack(archive, folder)
    archive.unlink()
    if project(base) != identity or project(folder) != identity:
        raise ValueError("Setup belongs to a different project or update source")
    if "v"+(folder/"VERSION").read_text().strip() != tag:
        raise ValueError("Package version does not match tag")
    subprocess.run([str(folder/"Champions.sh"), str(iso.resolve()), "--build-only"], check=True)
    # A fresh staged build contains exactly one executable for the selected disc.
    binaries = list((folder/"engine/build").glob("native-rta*/ps2run"))
    if len(binaries)!=1 or not os.access(binaries[0], os.X_OK):
        raise ValueError("Incomplete build")
    if project(base) != identity or project(folder) != identity:
        raise ValueError("Project changed during update")
    # Keep the local config byte-identical for the pre-Python shell guard,
    # even if the publisher changed formatting or the display name.
    (folder/"project.json").write_bytes((base/"project.json").read_bytes())
    (folder/".pending").replace(folder/".previous")
    marker = folder/"activate"
    marker.write_text(folder.name)
    marker.replace(folder.parent/"current")
    print(f"Installed {tag}.")
    return folder


def manage(root, options, disc, number=1):
    base = root.parent.parent if root.parent.name == ".updates" else root
    auto = base/".auto-update"
    if options.auto_update:
        if options.auto_update == "on":
            identity = project(base)
            if not identity or not identity[1] or (base/".git").exists():
                raise ValueError("Automatic updates disabled for this installation.")
            auto.touch()
        elif auto.exists():
            auto.unlink()
        print("Automatic updates", options.auto_update)
        if not options.update:
            return True
    if options.build_only or options.offline or options.choose or options.rebuild:
        if options.update:
            raise ValueError("Run --update separately.")
        if options.build_only or options.offline:
            return False
    if not options.update and os.environ.get("RTA_UPDATED"):
        return False
    identity=project(base)
    if not options.update and (not identity or not identity[1] or (base/".git").exists()):
        return False
    try:
        release=available_release(root,base)
    except (OSError, ValueError, KeyError, TypeError) as exc:
        print("Update service unavailable. You can still play.",flush=True)
        if options.update:
            raise ValueError(f"Update failed: {exc}") from exc
        return False
    if not release and not options.update:
        return False
    if release and not options.update and (number!=1 or not auto.exists() or options.choose or options.rebuild):
        raise ValueError(f"Update required: {release[0]}. Run ./Champions.sh --update in the first instance.")
    try:
        iso = options.iso or (Path(disc.read_text()) if disc.exists() else None)
        folder = install_checked(root, base, iso, identity, release)
        if folder and not options.update:
            os.execve(str(folder/"Champions.sh"), ["Champions.sh", *sys.argv[1:]], dict(os.environ,RTA_UPDATED="1"))
    except (OSError, ValueError, KeyError, TypeError, tarfile.TarError, subprocess.CalledProcessError) as exc:
        raise ValueError(f"Update failed: {exc}") from exc
    return options.update
