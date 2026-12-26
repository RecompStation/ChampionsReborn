"""Portable Reborn library. One atomic generation contains the library and its five-slot card view."""
import base64
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import struct
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rta_saves as saves
import rta_content as content
import mcformat as mc

US, EU = "BASLUS-20973", "BESLES-53039"
REGIONS = {"rta": US, "rta-eu-101": EU}
SIZE, FIRST, STRIDE, HERO = 0x4bc78, 0x32e, 0x4c3e, 0x4c30
LAYOUT = "rta-1"
SLOTS = 5


def require(ok, error="Invalid universal save. Restore a known good generation."):
    if not ok:
        raise ValueError(error)


def encode(data):
    return base64.b64encode(data).decode("ascii")


def decode(data, size=None):
    raw = base64.b64decode(data, validate=True)
    require(size is None or len(raw) == size)
    return raw


def sha(data):
    return hashlib.sha256(data).hexdigest()


def identifier():
    return secrets.token_hex(16)


@contextlib.contextmanager
def gameplay(digest, payload):
    env = dict(RTA_CONTENT_HASH=digest, RTA_CONTENT_V1=payload)
    previous = {k: os.environ.get(k) for k in env}
    try:
        os.environ.update(env)
        yield
    finally:
        for key, value in previous.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value


def pointer(root):
    try:
        version = (root/"current").read_text().strip()
    except FileNotFoundError:
        require(not root.exists() or not any(f.name.isdigit() for f in root.iterdir()),
                "Missing save pointer. Restore a numbered generation first.")
        return ""
    require(re.fullmatch("[0-9]{19}", version), "Invalid save generation.")
    return version


@contextlib.contextmanager
def locked(root):
    root.mkdir(parents=True, exist_ok=True)
    with (root/"library.lock").open("a+b") as lock:
        lock.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(lock.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise ValueError("Save library busy. Retry when the other save finishes.") from exc
        yield


def empty():
    return dict(schema=1, mapping=LAYOUT, heroes={}, runs={}, visible=[None]*SLOTS,
                sources={}, settings={}, writer="", last={})


def seats(data):
    require(len(data) == SIZE, "Incomplete campaign.")
    stride, n, difficulty = struct.unpack_from("<HHH", data, 0x68)
    require(stride == HERO and 1 <= n <= 4 and difficulty <= 3 and
            struct.unpack_from("<I", data, 0x31c)[0] == n, "Invalid party layout.")
    return range(FIRST, FIRST+n*STRIDE, STRIDE)


def area(data):
    key = data[:20].partition(b"\0")[0]
    require(re.fullmatch(rb"[a-zA-Z0-9_~-]{1,19}", key), "Unknown checkpoint.")
    return key.decode("ascii")


def check_hero(h):
    require(len(h) == HERO and h[0] and h[88] and b"\0" in h[:32], "Incomplete character.")
    for bag in range(3):
        require(struct.unpack_from("<I", h, 0x1330+bag*0x1208)[0] <= 64, "Invalid bag size.")


def inventory(h, restore=None):
    """Split or restore reserved RTA quest/special rows and remap equipped indices."""
    out = bytearray(h)
    local = []
    for bag in range(3):
        start = 0x130+bag*0x1208
        count, = struct.unpack_from("<I", h, start+0x1200)
        rows = [(i, h[start+72*i:start+72*(i+1)]) for i in range(count)]
        if restore is None:
            shared = []
            for i, row in rows:
                base, = struct.unpack_from("<i", row)
                # Negative IDs are a separate named-equipment catalogue.
                if 563 <= base < 606:
                    local.append([bag, i, encode(row)])
                else:
                    shared.append((i, row))
            rows = shared
        else:
            for group, index, value in restore:
                require(0 <= group < 3 and 0 <= index < 64)
                if group == bag:
                    rows.insert(index, (None, decode(value, 72)))
        if count == len(rows):
            continue
        require(len(rows) <= 64, "Make room for this campaign's quest items before switching.")
        indices = {old: new for new, (old, _) in enumerate(rows)}
        for offset in range(0x43f0, 0x43f0+17*4, 4):
            group, index = divmod(struct.unpack_from("<I", h, offset)[0], 1000)
            if group == bag:
                require(index in indices, "Unequip campaign-specific items before switching.")
                struct.pack_into("<I", out, offset, bag*1000+indices[index])
        end = start+72*max(count, len(rows))
        out[start:end] = b"".join(row for _, row in rows).ljust(end-start, b"\0")
        struct.pack_into("<I", out, start+0x1200, len(rows))
    return bytes(out), local


def register(book, h, *, lineage=None):
    check_hero(h)
    if h[20:22] == b"RB" and 0 in h[:20]:
        h = h[:20]+bytes(12)+h[32:]
    key = identifier()
    book["heroes"][key] = dict(record=encode(h), revision=1, token=secrets.token_hex(10),
                               lineage=key if lineage is None else lineage)
    return key


def tagged(entry):
    # Only overlay padding on the guest card. Ingest restores the stored bytes.
    h = decode(entry["record"], HERO)
    check_hero(h)
    if 0 in h[:20]:
        return h[:20]+b"RB"+bytes.fromhex(entry["token"])+h[32:]
    return h


def checkpoint(book, run_id, campaign, layout, data, party, quest):
    """Keep the world, spawn coordinates and per-seat return locations with the run."""
    offsets = seats(data)
    require(len(party) == len(offsets))
    require(len(set(filter(None, party))) == sum(bool(p) for p in party),
            "A character cannot occupy two seats. Duplicate it first.")
    world = bytearray(data)
    for pos, key in zip(offsets, party):
        if key:
            require(key in book["heroes"])
            world[pos:pos+HERO] = bytes(36)+data[pos+36:pos+68]+bytes(HERO-68)
    book["runs"][run_id] = dict(campaign=campaign, layout=layout, checkpoint=area(data),
                                party=party, world=encode(world), quest=quest)


def resume(book, key, campaign="rta", layout=LAYOUT):
    run = book["runs"][key]
    require((run["campaign"], run["layout"]) == (campaign, layout),
            "This checkpoint needs a compatible campaign and layout. No progress was changed.")
    data = bytearray(decode(run["world"], SIZE))
    require(area(data) == run["checkpoint"] and len(seats(data)) == len(run["party"]))
    for pos, hero in zip(seats(data), run["party"]):
        if hero:
            h, _ = inventory(tagged(book["heroes"][hero]), run["quest"][hero])
            data[pos:pos+36] = h[:36]
            data[pos+68:pos+HERO] = h[68:]
    return bytes(data)


def ingest(book, data, run_id=None, *, campaign="rta", layout=LAYOUT, importing=False):
    # Never infer identity from names, slot numbers or matching legacy records.
    lookup = {} if importing else {v["token"]: k for k, v in book["heroes"].items()}
    party, quest = [], {}
    for pos in seats(data):
        h = data[pos:pos+HERO]
        if not h[0]:
            party.append(None)
            continue
        check_hero(h)
        h, local = inventory(h)
        key = lookup.get(h[22:32].hex()) if h[20:22] == b"RB" and 0 in h[:20] else None
        if key:
            entry = book["heroes"][key]
            previous = decode(entry["record"], HERO)
            require(h[:20].partition(b"\0")[0] == previous[:20].partition(b"\0")[0]
                    and h[80:88] == previous[80:88], "Character identity changed. Reload before saving.")
            h = h[:20]+previous[20:32]+h[32:]
            if h != previous:
                entry.update(record=encode(h), revision=entry["revision"]+1)
        else:
            key = register(book, h)
        quest[key] = local
        party.append(key)
    if run_id:
        old = book["runs"][run_id]
        require((old["campaign"], old["layout"]) == (campaign, layout))
        if not set(filter(None, party)).intersection(old["party"]):
            run_id = None  # Keep the displaced party accessible from the library.
    run_id = run_id or identifier()
    checkpoint(book, run_id, campaign, layout, data, party, quest)
    return run_id


def import_record(entry):
    # Keep the identity tag and equipment, clearing the source world reference.
    h = tagged(entry)
    return h[:36]+b"None"+bytes(28)+h[68:]


def import_records(root):
    version = pointer(root)
    book = read(root, version)
    require(not version or book["gameplay"] == os.environ["RTA_CONTENT_HASH"])
    heroes = list(book["heroes"])
    # Honour an explicit in-game New Campaign/Duplicate choice without
    # restricting the list to that hero or the five projected world slots.
    if book.get("import") in heroes:
        heroes.remove(book["import"])
        heroes.insert(0, book["import"])
    return [import_record(book["heroes"][hero]) for hero in heroes]


def import_slot(book, hero):
    # The native browser accepts completed saves for Import without offering
    # them as resumable worlds. Never expose another run's quest inventory.
    data = bytearray(SIZE)
    data[:12] = b"gameComplete"
    struct.pack_into("<HHH", data, 0x68, HERO, 1, 1)
    struct.pack_into("<I", data, 0x31c, 1)
    data[FIRST:FIRST+HERO] = import_record(book["heroes"][hero])
    return bytes(data)


CON_LAYOUT = "kelethin-1"
# Fixed donor hubs, each with exactly one authored Savepoint. Only the
# disposable card adapter sees the borrowed RTA hub archive name.
CON_HUBS = ("gnomehub", "beachhub", "elfhub", "airhub")
CON_HUB_LAYOUT = "con-hub-1"


def con_location():
    room = os.environ.get("RTA_CON_TEST_HUB", "")
    require(not room or room in CON_HUBS, "Unknown CON checkpoint room.")
    return room or "hub"


# Only the full-campaign disposable replay may use this layout. Never
# interpret a stock RTA room name as a CON checkpoint outside that session.
ROUTE_LAYOUT = "con-route-1"


def check_con_session(book, root):
    if os.environ.get("RTA_CON_ROUTE_CHECKPOINTS")=="1":
        trial=Path(os.environ["RTA_CON_ASSETS"])
        require(os.environ.get("RTA_CON_CHECKPOINTS")=="1" and
                not os.environ.get("RTA_CON_TEST_HUB") and
                root==trial/"Universal" and root.resolve()==root and
                (trial/"campaign.txt").is_file(), "Expected a disposable campaign library.")
        from con_slots import SLOTS
        rows=[line.split() for line in (trial/"campaign.txt").read_text().splitlines()]
        require(len(rows)==len(SLOTS) and all(len(row)==6 for row in rows) and
                {row[1]:row[0] for row in rows}==SLOTS, "Campaign slot layout changed.")
        for key in filter(None,native_slots(book,True)):
            require(book["runs"][key]["layout"]==ROUTE_LAYOUT,"Different CON checkpoint layout.")
        return ROUTE_LAYOUT
    room = con_location()
    for key in native_slots(book, True):
        if key:
            require(book["runs"][key]["layout"]!=ROUTE_LAYOUT and
                    book["runs"][key]["checkpoint"].lower() == room,
                    "CON checkpoint belongs to a different staged room.")
    return room


def con_slot(book, key):
    run = book["runs"][key]
    if run["layout"]==ROUTE_LAYOUT:
        from con_slots import LOCATIONS
        data=resume(book,key,"con",ROUTE_LAYOUT)
        slot=LOCATIONS.get(area(data))
        require(slot and run.get("entry")=="savepoint","Unknown CON campaign checkpoint.")
        return slot.encode().ljust(20,b"\0")+data[20:]
    if run["layout"] == CON_LAYOUT:
        data = resume(book, key, "con", CON_LAYOUT)
        require(area(data).lower()=="hub", "Unsupported Kelethin checkpoint.")
        return data
    data = resume(book, key, "con", CON_HUB_LAYOUT)
    require(area(data) in CON_HUBS and run.get("entry") == "savepoint",
            "Unknown CON room or entry.")
    return b"hub".ljust(20, b"\0") + data[20:]


def native_slots(book, con):
    return book.get("kelethin_slots", [None]*SLOTS) if con else book["visible"]


def projection(book, code=US, *, con=False):
    folder = "/"+code
    entries = []
    for name, value in book["settings"].items():
        require(name in ("config", "icon.sys", "icon.ico"))
        entries.append(("file", folder+"/"+(code if name == "config" else name), decode(value)))
    visible = native_slots(book, con)
    require(isinstance(visible,list) and len(visible)==SLOTS)
    for i,key in enumerate(visible):
        if i == 0 and book.get("import") and (not con or key is None):
            require(key is None)
            entries.append(("file", folder+folder+"_slot0", import_slot(book, book["import"])))
        elif key:
            data = con_slot(book,key) if con else resume(book,key)
            entries.append(("file", folder+folder+"_slot"+str(i), data))
    return [("folder", folder), *entries] if entries else []


def read(root, version):
    if not version:
        return empty()
    require(re.fullmatch("[0-9]{19}", version))
    folder = root/version
    saves.generation_format(folder)
    content.validate(folder, os.environ["RTA_CONTENT_HASH"])
    payload = (folder/"library.json").read_bytes()
    require(sha(payload) == (folder/"library.sha256").read_text())
    book = json.loads(payload, object_pairs_hook=content.unique)
    require(book.get("schema") == 1 and book.get("mapping") == LAYOUT,
            "Unsupported library version. Update Champions Reborn before playing.")
    require(book["gameplay"] == json.loads((folder/"content.json").read_bytes())["gameplay"])
    tokens = set()
    for hero, entry in book["heroes"].items():
        require(re.fullmatch("[0-9a-f]{32}", hero))
        lineage = entry.get("lineage", hero)
        require(isinstance(lineage, str) and re.fullmatch("[0-9a-f]{32}", lineage),
                "Invalid character lineage. Restore a known good generation.")
        require(re.fullmatch("[0-9a-f]{20}", entry["token"]))
        require(entry["token"] not in tokens)
        tokens.add(entry["token"])
        check_hero(decode(entry["record"], HERO))
    for key, run in book["runs"].items():
        require(re.fullmatch("[0-9a-f]{32}", key))
        # Inactive runs may require freeing bag space before resuming.
        world = decode(run["world"], SIZE)
        require(area(world) == run["checkpoint"] and len(seats(world)) == len(run["party"]))
        for hero in filter(None, run["party"]):
            require(hero in book["heroes"])
            for bag, index, row in run["quest"][hero]:
                require(0 <= bag < 3 and 0 <= index < 64)
                require(563 <= struct.unpack_from("<i", decode(row, 72))[0] < 606)
    if "kelethin_slots" in book:
        projection(book,con=True)
    if "con_runs" in book:
        import con_saves
        con_saves.validate(book)
    # The native lobby reads this view directly. Detect incomplete copies too.
    manifest = json.loads((folder/"index.json").read_bytes())
    items = projection(book)
    require(len(manifest) == len(items))
    for i, (kind, path, *data) in enumerate(items):
        require(manifest[i] == [kind, path, len(data[0]) if data else 0])
        if data:
            require((folder/f"{i:03}.sav").read_bytes() == data[0])
    return book


def ensure_lineages(book):
    # Pre-lineage characters are independent founders, even for identical records.
    changed = False
    for hero, entry in book["heroes"].items():
        if "lineage" not in entry:
            entry["lineage"] = hero
            changed = True
    return changed


def commit(root, book, expected, writer=""):
    require(pointer(root) == expected, "Progress changed. Reload the library and retry.")
    ensure_lineages(book)
    items = projection(book)
    saves.check_slots(None, items)
    mc.make_card(time.localtime(), items=items, prefix=True)
    book.update(gameplay=os.environ["RTA_CONTENT_HASH"], writer=writer)
    if not writer:
        book["last"] = {}
        book.pop("slot_revisions", None)
        book.pop("unmarked", None)
    version = saves.publish(root, items, library=json.dumps(book, separators=(",", ":")).encode())
    saves.rotate(root, version)
    return version

def split(items, code):
    config, slots = {}, {}
    for kind, path, *payload in items:
        if kind == "folder":
            require(path == "/"+code)
            continue
        require(kind == "file" and path.startswith("/"+code+"/"))
        name = path.split("/")[-1]
        match = re.fullmatch(code+"_slot([0-4])", name)
        if match:
            i = int(match[1])
            require(i not in slots)
            slots[i] = payload[0]
        else:
            name = "config" if name == code else name
            require(name in ("config", "icon.sys", "icon.ico") and name not in config,
                    "Unexpected memory card file. The old profile was kept.")
            config[name] = encode(payload[0])
    return config, slots


def sources(root):
    base = root.parent
    modified = base.parent.name == "Modified"
    home = base.parents[2] if modified else base.parent
    for code, profile in ((US, home), (EU, home/"Profiles"/"eu-1.01")):
        yield code, profile/base.relative_to(home)/"Progress", False
        if not modified:
            yield code, profile/"Progress", True


def import_profile(root, book, code, source, original):
    key = code+("-original" if original else "-reborn")
    if key in book["sources"]:
        return False
    version = pointer(source)
    if not version:
        return False
    folder = source/version
    saves.generation_format(folder)
    digest = os.environ["RTA_CONTENT_HASH"]
    content.validate(folder, "" if original else digest)
    plan = saves.refund_plan(os.environ["RTA_CONTENT_V1"], digest, folder)
    items = []
    for i, (kind, name, size) in enumerate(json.loads((folder/"index.json").read_bytes())):
        if kind == "folder":
            items.append((kind, name))
        else:
            data = (folder/f"{i:03}.sav").read_bytes()
            require(len(data) == size, "Incomplete legacy save.")
            items.append((kind, name, data))
    settings, slots = split(items, code)
    backup = root/"Backups"/key/version
    backup.parent.mkdir(parents=True, exist_ok=True)
    if not backup.exists():
        with tempfile.TemporaryDirectory(dir=backup.parent) as temp:
            stage = Path(temp)/version
            stage.mkdir()
            for file in folder.iterdir():
                if file.name in ("format", "index.json", "content.json") or file.suffix == ".sav":
                    saves.durable_file(stage/file.name, file.read_bytes())
            saves.sync_folder(stage)
            stage.rename(backup)
            saves.sync_folder(backup.parent)
    for file in folder.iterdir():
        if file.name in ("format", "index.json", "content.json") or file.suffix == ".sav":
            require(file.read_bytes() == (backup/file.name).read_bytes(), "Backup verification failed.")
    require(pointer(source) == version, "Source changed. Close the old game and retry.")
    for name, value in settings.items():
        if name == "config" and name in book["settings"]:
            old, new = decode(book["settings"][name], 760), decode(value, 760)
            value = encode(bytes([old[0] | (new[0] & 0x38)])+old[1:])
        book["settings"].setdefault(name, value)
        if name == "config":
            book["settings"][name] = value
    for i, data in sorted(slots.items()):
        run = ingest(book, saves.refund_slot(data, plan), importing=True)
        book["runs"][run]["source"] = f"{key} {i+1}"
        visible = book["visible"]
        if None in visible:
            visible[i if not visible[i] else visible.index(None)] = run
    book["sources"][key] = version
    return True


def upgrade(book, folder):
    digest = os.environ["RTA_CONTENT_HASH"]
    if book["gameplay"] == digest:
        return False
    plan = saves.refund_plan(os.environ["RTA_CONTENT_V1"], digest, folder)
    # Apply the existing content migrations once per character, including
    # characters whose runs aren't on the current five-slot card.
    template = bytearray(SIZE)
    struct.pack_into("<HH", template, 0x68, HERO, 1)
    struct.pack_into("<I", template, 0x31c, 1)
    for entry in book["heroes"].values():
        template[FIRST:FIRST+HERO] = decode(entry["record"], HERO)
        data = saves.refund_slot(template, plan)
        entry["record"] = encode(data[FIRST:FIRST+HERO])
    return True


def prepare(root):
    with locked(root):
        version = pointer(root)
        book = read(root, version)
        changed = bool(version and upgrade(book, root/version))
        changed |= ensure_lineages(book)
        if version and not (root/version/"roster.txt").is_file():
            changed = True
        # Prefer existing Reborn slots before filling spare space with originals.
        for code, source, original in sorted(sources(root), key=lambda s: s[2]):
            changed |= import_profile(root, book, code, source, original)
        if changed:
            version = commit(root, book, version)
        return version


def card(root, generation, prefix, *, con=False):
    version = generation or pointer(root)
    book = read(root, version)
    if version:
        require(book["gameplay"] == os.environ["RTA_CONTENT_HASH"], "Run the launcher to upgrade saves.")
    if con:
        check_con_session(book,root)
    items = projection(book, REGIONS[os.environ["RTA_LIBRARY_GAME"]], con=con)
    return mc.make_card(time.localtime(), items=items, prefix=prefix)


def save(root, items, *, con=False):
    require(os.environ.get("RTA_READONLY") != "1", "Temporary instance.")
    writer = os.environ["RTA_LIBRARY_SESSION"]
    require(re.fullmatch("[0-9a-f]{32}", writer))
    code = REGIONS[os.environ["RTA_LIBRARY_GAME"]]
    settings, slots = split(items, code)
    with locked(root):
        version = pointer(root)
        book = read(root, version)
        same = book["writer"] == writer
        require(same or version == os.environ.get("RTA_LIBRARY_BASE", ""),
                "Another session changed the library. Reload before saving.")
        require(not version or book["gameplay"] == os.environ["RTA_CONTENT_HASH"])
        same = same and book.get("last_con",False)==con
        if con:
            room = check_con_session(book,root)
        visible = book.setdefault("kelethin_slots",[None]*SLOTS) if con else book["visible"]
        before = book["last"] if same else {
            str(i): sha(data) for i, data in split(projection(book,con=con), US)[1].items()}
        def revisions(key):
            return {h: book["heroes"][h]["revision"] for h in book["runs"][key]["party"] if h} if key else {}
        if not same or "slot_revisions" not in book:
            book["slot_revisions"] = [revisions(key) for key in visible]
            book["unmarked"] = [[] for _ in range(SLOTS)]
        # Card writes can include unchanged snapshots from other runs. Never
        # copy their old stats over a character updated by the active slot.
        for i, key in enumerate(visible):
            if i == 0 and not key and book.get("import") and (i not in slots or before.get("0") != sha(slots[i])):
                book.pop("import")
            if i not in slots:
                visible[i] = None
                book["slot_revisions"][i] = {}
                book["unmarked"][i] = []
            elif before.get(str(i)) != sha(slots[i]):
                require(revisions(key) == book["slot_revisions"][i],
                        "This slot has older character data. Reload from Characters before saving.")
                data = slots[i]
                if key and same:
                    # A newly created native hero has no handle until reloaded.
                    # Retain the binding for subsequent writes of the same seat.
                    data = bytearray(data)
                    for pos, hero in zip(seats(data), book["runs"][key]["party"]):
                        if hero in book["unmarked"][i] and not any(data[pos+20:pos+32]):
                            prior = tagged(book["heroes"][hero])
                            if data[pos:pos+20] == prior[:20] and data[pos+80:pos+88] == prior[80:88]:
                                data[pos+20:pos+32] = prior[20:32]
                if con and room==ROUTE_LAYOUT:
                    from con_slots import BY_SLOT
                    location=BY_SLOT.get(area(data).lower())
                    require(location,"Unmapped CON checkpoint archive.")
                    canonical=location.encode().ljust(20,b"\0")+data[20:]
                    current=ingest(book,canonical,key,campaign="con",layout=ROUTE_LAYOUT)
                    book["runs"][current]["entry"]="savepoint"
                elif con:
                    require(area(data).lower()=="hub","Unsupported CON checkpoint archive.")
                    if room == "hub":
                        current = ingest(book,bytes(data),key,campaign="con",layout=CON_LAYOUT)
                    else:
                        # Preserve the native savepoint and all per-seat state.
                        # Persist the donor identity instead of the staging alias.
                        canonical = room.encode().ljust(20,b"\0") + data[20:]
                        current = ingest(book,canonical,key,campaign="con",layout=CON_HUB_LAYOUT)
                        book["runs"][current]["entry"] = "savepoint"
                else:
                    current = ingest(book,bytes(data),key)
                visible[i] = current
                book["slot_revisions"][i] = revisions(current)
                book["unmarked"][i] = [h for pos, h in zip(seats(data), book["runs"][current]["party"])
                                       if h and not any(slots[i][pos+20:pos+32])]
        if con:
            book["last_con"] = True
        else:
            book.pop("last_con",None)
        book["settings"] = settings
        book["last"] = {str(i): sha(data) for i, data in slots.items()}
        return commit(root, book, version, writer)


def recover(root, version, destination):
    require(destination.name == "Universal", "Use a fresh destination ending in Universal.")
    require(re.fullmatch("[0-9]{19}", version))
    digest = json.loads((root/version/"content.json").read_bytes())["gameplay"]
    # Recovery preserves the saved content version. Upgrade only on launch.
    with gameplay(digest, ""):
        book = read(root, version)
        destination.mkdir(parents=True, exist_ok=False)
        return commit(destination, book, "")


def choices(book):
    links = {h: [] for h in book["heroes"]}
    for key, run in book["runs"].items():
        if (run["campaign"], run["layout"]) == ("rta", LAYOUT):
            for hero in filter(None, run["party"]):
                links[hero].append(key)
    for hero, runs in links.items():
        h = tagged(book["heroes"][hero])
        name = h[:32].split(b"\0")[0].decode("cp1252", "replace")
        for key in runs or [""]:
            run = book["runs"].get(key, {})
            label = run.get("source", key[:8])
            location = run.get("checkpoint", "Available for import")
            yield dict(id=key+"/"+hero, label=f"{name} L{h[88]}  [{hero[:6]}]   |   {location}   |   {label}")


def roster(book):
    # Native menus display a compact list. Only the checked library supplies IDs.
    lines = []
    for row in choices(book):
        run, hero = row["id"].split("/")
        h = tagged(book["heroes"][hero])
        name = h[:16].partition(b"\0")[0].decode("ascii", "replace")
        name = re.sub(r"[^a-zA-Z0-9 ._'-]", "?", name)
        location = book["runs"][run]["checkpoint"] if run else "Import"
        lines.append(f"{name} L{h[88]} - {location} {run[:4] or hero[:4]}\n")
    return "".join(lines).encode("ascii")


def manage(root, action, key="", expected="", *, native=False):
    with locked(root):
        version = pointer(root)
        book = read(root, version)
        if action == "list":
            return dict(version=version, runs=list(choices(book)))
        require(expected == version, "The library changed. Reopen Characters.")
        require(action in ("continue", "new", "create", "duplicate"))
        writer = ""
        if native:
            writer = os.environ["RTA_LIBRARY_SESSION"]
            require(os.environ.get("RTA_READONLY") != "1" and re.fullmatch("[0-9a-f]{32}", writer))
            require(book["writer"] == writer or version == os.environ.get("RTA_LIBRARY_BASE", ""),
                    "Another session changed the library.")
            require(book["gameplay"] == os.environ["RTA_CONTENT_HASH"])
            require((root/version/"roster.txt").read_bytes() == roster(book))
            if action != "create":
                rows = list(choices(book))
                require(0 <= int(key) < len(rows))
                key = rows[int(key)]["id"]
        book.pop("import", None)
        book["visible"] = [None]*SLOTS
        if action != "create":
            require(key in {row["id"] for row in choices(book)}, "Choose a saved character.")
            run, hero = key.split("/")
            if action == "continue":
                require(run and book["runs"][run]["checkpoint"] != "gameComplete",
                        "Choose New Campaign to use this character.")
                book["visible"][0] = run
            else:
                if action == "duplicate":
                    source = book["heroes"][hero]
                    hero = register(book, decode(source["record"], HERO),
                                    lineage=source.get("lineage", hero))
                    for field in ("con_inventory","con_skill","con_attributes"):
                        if field in source:
                            book["heroes"][hero][field] = source[field]
                book["import"] = hero
        if native:
            book.pop("last_con",None)
            book["last"] = {str(i): sha(data) for i, data in split(projection(book), US)[1].items()}
            book.pop("slot_revisions", None)
            book.pop("unmarked", None)
        return dict(version=commit(root, book, version, writer))


if __name__ == "__main__":
    try:
        root = Path(sys.argv[1])
        version = prepare(root)
        if len(sys.argv) > 2:
            print(json.dumps(manage(root, *sys.argv[2:])))
        else:
            print(version)
    except (ValueError, OSError, KeyError, TypeError) as exc:
        sys.exit(f"Save library: {exc}")
