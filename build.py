"""Build a fully static site using GitHub's latest and public releases JSON."""
from html import escape
from pathlib import Path
from urllib.parse import quote
import json
import re
import sys
import os
import subprocess
import textwrap
from patch_notes import archive

REPO = "https://github.com/RecompStation/ChampionsReborn"
MEDIA = {
    "0.6.4": ("Video · 0:52", "Back to the adventure",
              "Compare saved hero previews, inventory lighting and the new launcher shortcuts."),
    "0.6.3": ("Video · 1:04", "Choose your champion",
              "Compare race selection, starting weapons and the redesigned launcher side by side."),
    "0.6.2": ("Inventory", "Armor previews that fit",
              "See armor on your character’s body type and inspect selected items from every angle."),
    "0.6.1": ("Multiplayer", "Vote to skip cutscenes",
              "Skip a scene when the whole party agrees. Adjust your controls while the room keeps playing."),
    "0.6.0": ("Video · 1:28", "Quality of life update",
              "Watch the new save system, gear previews and combat options in action."),
}


def version(release):
    return re.sub(r"^[vV](?=\d)", "", release["tag_name"])


def notes_url(release):
    return REPO + "/releases/tag/" + quote(release["tag_name"], safe="")


def summary(release):
    body = release.get("body") or ""
    lines = [line.strip() for line in body.splitlines() if line.strip() and not line.startswith("#")]
    line = re.sub(r"^[-*+]\s+", "", lines[0]) if lines else ""
    lead = re.match(r"\*\*(.+?)\*\*\s*(.*)", line)
    title = (release.get("name") or release["tag_name"]).strip()
    if lead:
        title, line = lead.groups()
    line = re.sub(r"\[([^]]+)\]\([^)]+\)", r"\1", line).replace("**", "").replace(chr(96), "")
    return ("Release notes", textwrap.shorten(title.rstrip("."), 55, placeholder="…"),
            textwrap.shorten(line, 135, placeholder="…") or "Read the full release notes on GitHub.")


def card(release, art):
    number = version(release)
    topic, title, copy = MEDIA.get(number) or summary(release)
    link = 'href="' + notes_url(release) + '"'
    if number == "0.6.4":
        link = 'href="Champions-Reborn-V0.6.4-Complete.mp4" data-modal="film"'
    elif number in MEDIA and Path(f"public/Champions-Reborn-V{number}-Complete.mp4").is_file():
        link = f'href="patch-notes.html#v{number}"'
    return f"""<a class="card" {link}>
      <div class="cover" style="background-image:url({art}Hero.webp)">
        <div class="meta">V{escape(number)} &nbsp; / &nbsp; {escape(topic)}</div>
      </div>
      <div class="details"><h3>{escape(title)}</h3><p>{escape(copy)}</p></div>
    </a>"""


def published(latest, releases):
    def stable(r):
        return not r.get("draft") and not r.get("prerelease")

    if not stable(latest):
        raise ValueError("Expected a published stable release")
    ordered = {latest["tag_name"]: latest}
    for r in sorted(filter(stable, releases), key=lambda r: r.get("published_at") or "", reverse=True):
        ordered.setdefault(r["tag_name"], r)
    return list(ordered.values())


def build(latest, releases):
    ordered = published(latest, releases)
    assets = {a["name"] for a in latest["assets"]}

    def download(name):
        if name not in assets:
            return notes_url(latest)
        return REPO + "/releases/latest/download/" + name

    values = {
        "VERSION": escape(version(latest)),
        "CARDS": "\n".join(card(r, art) for r, art in zip(ordered, ["War", "Faydwer", "Fear"])),
        "WINDOWS": download("Champions-Setup.zip"),
        "LINUX": download("Champions-Setup-Linux.tar.gz"),
    }
    template = Path("template.html").read_text(encoding="utf-8-sig")
    return re.sub(r"\{\{([A-Z]+)\}\}", lambda m: values[m[1]], template)


if __name__ == "__main__":
    latest, releases = [json.loads(Path(p).read_text(encoding="utf-8-sig")) for p in sys.argv[1:]]
    # pages.yml supplies the first 50 records. Keep older releases searchable.
    if os.getenv("GITHUB_ACTIONS") and len(releases) == 50:
        endpoint = "repos/" + os.environ["GITHUB_REPOSITORY"] + "/releases?per_page=50&page="
        page_number = 2
        while True:
            batch = json.loads(subprocess.check_output(["gh", "api", endpoint + str(page_number)]))
            releases.extend(batch)
            if len(batch) < 50:
                break
            page_number += 1
    home = build(latest, releases)
    page, feed = archive(home, published(latest, releases), version, notes_url)
    Path("public/index.html").write_text(home, encoding="utf-8")
    Path("public/patch-notes.html").write_text(page, encoding="utf-8")
    Path("public/patch-notes.json").write_text(json.dumps(feed, ensure_ascii=False), encoding="utf-8")
