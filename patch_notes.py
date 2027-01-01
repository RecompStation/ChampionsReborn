"""Turn the published changelog into plain text for the launcher and escaped HTML for Pages."""
from html import escape
from pathlib import Path
import re

CATEGORIES = ("New Features", "Improvements", "Bug Fixes", "Multiplayer", "Important Notices", "Known Issues")


def legacy(text):
    for pattern, category in [
        (r"known (issues|limits)", "Known Issues"),
        (r"^(linux support|before playing|.*were tested|install|updat|upgrad|download|use check for updates|compatibility|important|warning|testing)", "Important Notices"),
        (r"multiplayer|online|co-op|guest|host|lobby|connected player", "Multiplayer"),
        (r"\b(fix|fixed|fixes|prevent|resolved|no longer|corrected)\b", "Bug Fixes"),
        (r"^(save and resume faster|host online parties|added|new|introducing|what's new)", "New Features"),
    ]:
        if re.search(pattern, text, re.I):
            return category
    return "Improvements"


def sections(body):
    groups = {}
    category = None
    for line in (body or "").splitlines():
        line = line.strip()
        if not line or line in ("---", "***") or re.match(r"^#+\s+Champions Reborn\b", line, re.I):
            continue
        if line.startswith("#"):
            name = line.lstrip("# ").rstrip(":")
            category = next((c for c in CATEGORIES if c.lower() == name.lower()), None)
            if not category and legacy(name) != "Improvements":
                category = legacy(name)
            continue
        text = re.sub(r"^[-*+]\s+", "", line).replace("**", "").replace(chr(96), "")
        text = re.sub(r"\[([^]]+)\]\([^)]+\)", r"\1", text)
        groups.setdefault(category or legacy(text), []).append(text)
    if not groups:
        groups["Important Notices"] = ["No patch notes were provided for this release."]
    return [{"category": c, "items": groups[c]} for c in CATEGORIES if c in groups]


def archive(home, releases, version, notes_url):
    rows, options, entries = [], [], []
    for release in releases:
        number = version(release)
        if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", number):
            continue
        date = (release.get("published_at") or "")[:10]
        groups = sections(release.get("body"))
        entries.append(dict(version=number, date=date, sections=groups))
        options.append(f'<option value="{number}">v{number}</option>')
        first = len(entries) == 1
        badge = '<span class="latest">Latest</span>' if first else ""
        media = f"Champions-Reborn-V{number}-Complete.mp4"
        video = ""
        if (Path("public") / media).is_file():
            video = f'<video controls playsinline preload="none" aria-label="Version {number} highlights" src="{media}"></video>'
        parts = []
        for group in groups:
            name = group["category"]
            items = "".join(f"<li>{escape(item)}</li>" for item in group["items"])
            parts.append(f'<h3 data-category="{name}">{name}</h3><ul>{items}</ul>')
        rows.append(f"""<details id="v{number}" data-version="{number}" {"open" if first else ""}>
          <summary>v{number} {badge}<time>{escape(date)}</time></summary>
          <div class="changes">{video}{"".join(parts)}
          <a class="more" href="{escape(notes_url(release))}">GitHub release ↗</a></div>
        </details>""")
    if not entries:
        raise ValueError("Missing versioned releases")
    head, rest = home.split("<main>", 1)
    head = head.replace("Native PC Port", "Patch Notes").replace('href="#" aria-current="page"', 'href="./"')
    head = head.replace('href="#"', 'href="./"').replace('href="patch-notes.html"', 'href="patch-notes.html" aria-current="page"')
    page = head + f"""<main class="archive wrap">
      <div class="tag">Champions Reborn</div><h1>Patch notes</h1>
      <div class="filters">
        <input type="search" aria-label="Search patch notes" placeholder="Search changes or versions…">
        <select aria-label="Filter by version"><option value="">All versions</option>{"".join(options)}</select>
      </div>
      <p role="status" hidden>No releases match your search.</p>
      {"".join(rows)}
    </main>""" + rest.split("</main>", 1)[1]
    return page, dict(schema=1, latest=entries[0]["version"], releases=entries)
