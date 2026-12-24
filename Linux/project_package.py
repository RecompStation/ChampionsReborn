"""Shared preflight for the two release packagers. Never supply a default provider."""
import re
import subprocess
from updates import project, room_url


def settings(root):
    config = root/"project.json"
    url = root/"rooms.url.txt"
    if not config.exists() and not url.exists():
        print("Offline package. No project, updates or room service configured.")
        return []
    if config.is_symlink() or url.is_symlink() or not (identity := project(root)):
        raise ValueError("Create a valid local project.json first. See project.example.json.")
    key, repo = identity
    if (root/".git").exists() and (repo or key=="champions-reborn"):
        origin = subprocess.run(["git","remote","get-url","origin"], cwd=root,
                                capture_output=True, text=True, check=False).stdout.strip()
        match = re.fullmatch(r"(?:https://(?:[^/]*@)?github\.com/|git@github\.com:|ssh://git@github\.com/)([^/]+/[^/]+?)(?:\.git)?/?",origin,re.I)
        expected = repo or "RecompStation/ChampionsReborn"
        if not match or match[1].lower()!=expected.lower():
            raise ValueError("Update repository or reserved project ID disagrees with Git origin. Configure your own project.json.")
    files = [config.name]
    if url.exists():
        if not room_url(root):
            raise ValueError("Expected one public wss://hostname/rooms URL")
        files.append(url.name)
    print("Packaging",key,"with updates from",repo or "no repository")
    return files
