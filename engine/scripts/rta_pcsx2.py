"""Read a PCSX2 card and copy one intact campaign into an empty Reborn slot."""
import argparse
import contextlib
import hashlib
import json
import math
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
import time

ENGINE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ENGINE / "scripts"))
import mcformat as mc
import rta_content as content
import rta_profile
import rta_saves as saves

REGIONS = {"rta": "BASLUS-20973", "rta-eu-101": "BESLES-53039"}
SIZES = {mb*2048*stride: stride for mb in (8, 16, 32, 64) for stride in (512, 528)}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def read_card(path):
    require(path.is_file() and path.suffix.lower() == ".ps2", "Choose a PCSX2 .ps2 memory card.")
    with path.open("rb") as f:
        size = os.fstat(f.fileno()).st_size
        require(size in SIZES, "Expected an 8, 16, 32 or 64 MB PS2 card image.")
        raw = f.read(size+1)
        require(len(raw) == size and raw.startswith(mc.MAGIC), "Incomplete or unformatted PS2 card.")
    token = hashlib.sha256(raw).hexdigest()
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if SIZES[size] == 512:
            # Data-only cards have no spare bytes or ECC.
            sb = struct.unpack_from(mc.SUPERBLOCK_FORMAT, raw)
            _, _, page, ppc, ppb, _, clusters, start, end, root, b1, b2, ifc, _, kind, _ = sb
            require((page, ppc, ppb, kind) == (512, 2, 16, 2) and clusters*1024 == size
                    and b1 != b2 and max(b1, b2)*8 < clusters
                    and 0 < start < start+end <= min(b1, b2)*8, "Invalid PS2 filesystem layout.")
            problems = mc.check_file_system(raw, lambda n: raw[n*512:n*512+512], start, end,
                                            root, b2, ifc, ppc, ppb, clusters, items, stride=512)
        else:
            problems = mc.check_card("PCSX2", raw, items, strict=True)
        require(not problems, "Damaged memory card filesystem.")
    files = {}
    for kind, name, *data in items:
        require(name not in files, "Duplicate memory card entry.")
        files[name] = data[0] if kind == "file" else None
    return token, files


def levels(profile):
    # Same eight-byte level catalogue as room::validCampaign.
    path = ENGINE / "games" / profile["game"] / "disc" / profile["boot"]
    with path.open("rb") as f:
        f.seek((0x53d6b8 if profile["game"] == "rta" else 0x53fbc8) - 0xff000)
        data = f.read(0x3b8)
    require(data.startswith(b"hub\0"), "Rebuild the selected edition to restore the level catalogue.")
    return {data[i:i+8].split(b"\0")[0] for i in range(0, len(data), 8)}


def progression(hero, profiles):
    job, race = struct.unpack_from("<II", hero, 80)
    level, credited = hero[88:90]
    earned = max(level, credited)
    require(job < 7 and race < 12 and 1 <= level <= earned <= 60 and earned <= level+1,
            "Invalid character class, appearance or level.")
    profile = profiles.get(job)
    if profile:
        require(profile["races"] & (1 << race), "Appearance excluded by this class.")
    # Level-up writes three points to +236. Spending a point increments
    # one of the permanent words at +120, never the boosted values at +144.
    stats = struct.unpack_from("<4I", hero, 120)
    initial = sum(content.BASE_STATS[job])+20
    if profile:
        initial = sum(profile[k] for k in ("strength","intelligence","dexterity","stamina","points"))
    rewards = 0 if earned == 1 else 4*(1+(earned-1)//20)
    require(min(stats)>0 and sum(stats)+hero[236] <= initial+3*(earned-1)+rewards,
            "Attribute points exceed the class and level budget.")
    name = content.trees.CLASS_IDS[job]
    unlock = {}
    for node, first in zip(content.trees.TREES[name],content.trees.LEVELS[name]):
        if node[1]:
            unlock[node[0]]=first
        else:
            rank=hero[239+saves.PASSIVES[job][saves.MASKS.index(node[0])]]
            require(not rank or (rank<=20 and first+rank-1<=earned), "Invalid passive rank.")
    return earned, unlock, profile["equipment"] if profile else job


def describe(data, areas, profiles=None):
    require(data is not None and len(data) == 0x4bc78, "Incomplete campaign record.")
    # Completed campaigns use a longer sentinel instead of a level key.
    area = data[:20].partition(b"\0")[0]
    completed = area == b"gameComplete"
    require(not data[20] and (completed or (area in areas and area and
            not area.startswith((b"pvp", b"comp")))), "Unsupported campaign area.")
    # The disc saves a separate signed word at 0x6e (US 0x221a04).
    stride, count, difficulty = struct.unpack_from("<HHH", data, 0x68)
    require(stride == 0x4c30 and 1 <= count <= 4 and difficulty <= 3
            and struct.unpack_from("<I", data, 0x31c)[0] == count, "Invalid party header.")
    for pos in range(0x13418, 0x16118, 36):
        if not data[pos]:
            break
        require(0 in data[pos:pos+32], "Invalid campaign entry.")
    else:
        raise ValueError("Incomplete campaign table.")
    heroes = []
    for i in range(count):
        row = 0x320+i*0x4c3e
        require(all(math.isfinite(v) and abs(v) <= 1e6 for v in struct.unpack_from("<3f", data, row+2)),
                "Invalid party coordinates.")
        # Retain the complete record, including skill ranks and quest state.
        hero = data[row+14:row+14+stride]
        tag = struct.unpack_from("<I",hero,saves.CLASS_OFFSET)[0]
        require(tag>>8!=0x434c53 and tag&0xffff0000!=saves.SPECIALIZATION_TAG,
                "Use an original PS2 character without a Reborn class tag.")
        name, sep, _ = hero[:32].partition(b"\0")
        earned, unlock, equipment = progression(hero, profiles or {})
        seen=set()
        for offset in range(0x4b08,0x4bc8,4):
            spell,rank=struct.unpack_from("<hh",hero,offset)
            if spell==-1:
                break
            require(1<=spell<=101 and 1<=rank<=20 and spell not in seen,
                    "Invalid original spell or skill rank.")
            require(spell in unlock and unlock[spell]+rank-1<=earned,
                    "Skill rank is unavailable for this class or level.")
            seen.add(spell)
        else:
            raise ValueError("Unterminated skill list.")
        for slot in range(8):
            spell,=struct.unpack_from("<h",hero,0x4460+104*slot)
            require(-1<=spell<=101, "Invalid original hotbar skill.")
        level = hero[88]
        job, race = struct.unpack_from("<II", hero, 80)
        require(sep and name and min(name) >= 32 and b"%" not in name and job < 7 and race < 12 and level,
                "Invalid character name, class, appearance or level.")
        equipped = struct.unpack_from("<17I", hero, 0x43f0)
        counts = []
        for group in range(3):
            bag = 0x130+group*0x1208
            n, = struct.unpack_from("<I", hero, bag+0x1200)
            require(n <= 64, "Invalid inventory count.")
            counts.append(n)
            for j in range(n):
                item = bag+j*72
                # Both editions place 835 named definitions before the
                # ordinary catalogue, separated by an empty row at -1.
                base, = struct.unpack_from("<i", hero, item)
                require(-836 <= base <= -2 or 0 <= base < 607, "Unknown inventory item.")
                require(struct.unpack_from("<H", hero, item+42)[0] not in (0x5242, 0x5243),
                        "Use an original PS2 save without Reborn item tags.")
                if 0<=base<=562 or base==606:
                    require(content.inventory_bag(base)==group, "Item in the wrong inventory bag.")
                worn = group*1000+j in equipped
                for at in range(item+36,item+68,8):
                    kind, value = struct.unpack_from("<Hh",hero,at)
                    if kind==65535:continue
                    require(kind<=36 and abs(value)<=10000, "Invalid equipment modifier.")
                    if not 14<=kind<=19:continue
                    require(0<=value<=255 and (kind!=14 or value<=60) and (kind!=19 or value<=7),
                            "Invalid equipment requirement.")
                    if not worn:continue
                    if kind==14:require(value<=earned, "Equipped item requires a higher level.")
                    if kind==19:require(value in (0,equipment+1), "Equipped item requires another class.")
                    if 15<=kind<=18:
                        stat,=struct.unpack_from("<I",hero,144+4*(kind-15))
                        require(stat>=value, "Equipped item requires a higher attribute.")
        for index in equipped:
            bag, slot = divmod(index, 1000)
            require(index == 0xffffffff or (bag < 3 and slot < counts[bag]), "Invalid equipped item.")
        heroes.append(f"{name.decode('cp1252', 'replace')}   ·   Level {level}   ·   {sum(counts)} items")
    return ("Completed campaign" if completed else area.decode("ascii")), heroes


def destination(root, digest):
    if not (root/"current").exists():
        require(not root.exists() or not any(p.name.isdecimal() for p in root.iterdir()),
                "Missing current save pointer. Recover the existing progress first.")
        return "", []
    version = (root/"current").read_text().strip()
    require(re.fullmatch("[0-9]{19}", version), "Invalid destination generation.")
    folder = root/version
    saves.generation_format(folder)
    content.validate(folder, digest)
    entries = []
    for i, (kind, name, size) in enumerate(json.loads((folder/"index.json").read_bytes())):
        if kind == "folder":
            entries.append((kind, name))
        else:
            payload = (folder/f"{i:03}.sav").read_bytes()
            require(kind == "file" and len(payload) == size, "Incomplete destination save.")
            entries.append((kind, name, payload))
    return version, entries


def transfer(card, game, progress, binary, reference=None, *, source=None, token=None):
    require(game in REGIONS, "Choose and build USA 2.00 or Europe 1.01 first.")
    profile = next(p for p in rta_profile.catalog() if p["game"] == game)
    signature, files = read_card(card)
    region = REGIONS[game]
    folder = "/"+region
    prefix = folder+folder
    areas = levels(profile)
    digest, gameplay, status = content.launch(ENGINE.parent/"Content", game, progress, binary, reference)
    if status == "modified":
        progress = progress.parent/"Modified"/digest/progress.name
    universal = progress.name == "Universal"
    if universal:
        import rta_library as library
        version, entries = library.pointer(progress), []
    else:
        version, entries = destination(progress, digest)
    profiles = {}
    for row in gameplay.partition('~')[2].split(';'):
        if row.startswith('c,'):
            override = content.parse_class(row.encode('ascii'))
            profiles[override['slot']] = override
    occupied = {item[1] for item in entries}
    target = next((n for n in range(5) if f"{prefix}_slot{n}" not in occupied), None)
    rows = []
    for edition, code in REGIONS.items():
        for n in range(5):
            key = f"/{code}/{code}_slot{n}"
            if key not in files:
                continue
            row = dict(key=key, title=f"{'US' if edition=='rta' else 'EU'} slot {n+1}", heroes=[], error="")
            try:
                require(game == edition, "Select the matching edition on Play and reopen this card.")
                area, row["heroes"] = describe(files[key], areas, profiles)
                row["title"] += "   ·   "+area
                require(target is not None, "All five Reborn slots are occupied.")
            except ValueError as exc:
                row["error"] = str(exc)
            rows.append(row)
    require(rows, "No Return to Arms US or EU campaign slots found on this card.")
    stamp = hashlib.sha256(repr((signature, game, digest, status, str(progress), version, target)).encode()).hexdigest()
    label = "Official" if status == "official" else "Modified (offline)"
    result = dict(token=stamp, slots=rows, destination=f"{profile['label']}   ·   {label} Reborn   ·   "+
                  ("Universal library" if universal else "No empty slots" if target is None else f"Empty slot {target+1}"))
    if source is None:
        return result
    require(token == stamp, "Card, content or destination changed. Preview the card again.")
    selected = next((r for r in rows if r["key"] == source), None)
    require(selected and not selected["error"] and target is not None, "Choose a compatible slot.")
    result["nextStep"] = ("Start a new campaign. On the race selection screen, choose Import."
                          if files[source].startswith(b"gameComplete\0") else
                          "Open Load Campaign in the game to continue.")
    if universal:
        with library.gameplay(digest, gameplay):
            require(library.pointer(progress) == version, "Progress changed. Preview the card again.")
            generation = library.prepare(progress)
            with library.locked(progress):
                book = library.read(progress, generation)
                plan = saves.refund_plan(gameplay, digest)
                key = library.ingest(book, saves.refund_slot(files[source], plan), importing=True)
                for name, path, size in (("config", prefix, 760), ("icon.sys", folder+"/icon.sys", 964),
                                         ("icon.ico", folder+"/icon.ico", 127848)):
                    if files.get(path) and len(files[path]) == size:
                        book["settings"].setdefault(name, library.encode(files[path]))
                book.pop("import", None)
                book["visible"] = [key]+[None]*4
                result["generation"] = library.commit(progress, book, generation)
        return result
    if folder not in occupied:
        entries.append(("folder", folder))
    # Never replace local settings or copy unrelated games from the card.
    for path, size in ((prefix, 760), (folder+"/icon.sys", 964), (folder+"/icon.ico", 127848)):
        if path not in occupied and files.get(path) and len(files[path]) == size:
            entries.append(("file", path, files[path]))
    entries.append(("file", f"{prefix}_slot{target}", files[source]))
    plan=saves.refund_plan(gameplay,digest,progress/version if version else None)
    if plan:
        entries=[(item[0],item[1],saves.refund_slot(item[2],plan))
                 if item[0]=='file' and re.search(r'_slot[0-4]$',item[1]) else item for item in entries]
    saves.check_slots(None, entries)
    mc.make_card(time.localtime(), items=entries, prefix=True)
    require(destination(progress, digest)[0] == version, "Progress changed. Preview the card again.")
    previous = os.environ.get("RTA_CONTENT_HASH")
    try:
        os.environ["RTA_CONTENT_HASH"] = digest
        if progress.exists():
            result["generation"] = saves.publish(progress, entries)
        else:
            # Install a complete first generation or leave no directory behind.
            progress.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=progress.parent) as staging:
                fresh = Path(staging)/"Progress"
                result["generation"] = saves.publish(fresh, entries)
                fresh.rename(progress)
                saves.sync_folder(progress.parent)
    finally:
        if previous is None:
            os.environ.pop("RTA_CONTENT_HASH", None)
        else:
            os.environ["RTA_CONTENT_HASH"] = previous
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for key in ("card", "game", "progress", "binary"):
        parser.add_argument(key)
    for flag in ("reference", "source", "token"):
        parser.add_argument("--"+flag)
    a = parser.parse_args()
    try:
        print(json.dumps(transfer(Path(a.card), a.game, Path(a.progress), Path(a.binary),
                                  a.reference, source=a.source, token=a.token)))
    except (OSError, ValueError, struct.error, IndexError, TypeError) as exc:
        print(str(exc), file=sys.stderr)
        sys.exit(1)
