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


def checked_defeats(data):
    """Portable area keys and spawn coordinates, independent of disc offsets."""
    require(len(data)<=262144)
    seen=set()
    at=0
    while at<len(data):
        require(at+12<=len(data) and len(seen)<128)
        slot,count=struct.unpack_from("<8sI",data,at)
        require(re.fullmatch(rb"[a-z0-9]+\x00*",slot) and slot not in seen)
        seen.add(slot)
        at+=12
        require(0<count<=(len(data)-at)//12)
        end=at+12*count
        require(len(set(struct.iter_unpack("<3I",data[at:end])))==count)
        at=end
    return data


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
            "A character cannot occupy two seats. Choose a different character.")
    world = bytearray(data)
    for pos, key in zip(offsets, party):
        if key:
            require(key in book["heroes"])
            world[pos:pos+HERO] = bytes(36)+data[pos+36:pos+68]+bytes(HERO-68)
    history=book["runs"].get(run_id,{}).get("defeats_v1")
    book["runs"][run_id] = dict(campaign=campaign, layout=layout, checkpoint=area(data),
                                party=party, world=encode(world), quest=quest,
                                played_ms=book["runs"].get(run_id,{}).get("played_ms",0))
    if history is not None:book["runs"][run_id]["defeats_v1"]=history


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


def ingest(book, data, run_id=None, *, campaign="rta", layout=LAYOUT, importing=False, overwrite=False, new_id=None):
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
            choice = saves.specialization(previous)
            require(not choice or h[saves.CLASS_OFFSET:] == previous[saves.CLASS_OFFSET:],
                    "Specialization changed. Reload the character before saving.")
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
        if not overwrite and not set(filter(None, party)).intersection(old["party"]):
            run_id = None  # Keep the displaced party accessible from the library.
    if new_id:
        require(not run_id and new_id not in book["runs"])
    run_id = run_id or new_id or identifier()
    checkpoint(book, run_id, campaign, layout, data, party, quest)
    return run_id


def import_record(entry):
    # Keep the identity tag and equipment, clearing the source world reference.
    h = tagged(entry)
    return h[:36]+b"None"+bytes(28)+h[68:]


def import_keys(book):
    heroes = list(book["heroes"])
    # Honour a previously saved hero selection without
    # restricting the list to that hero or the five projected world slots.
    if book.get("import") in heroes:
        heroes.remove(book["import"])
        heroes.insert(0, book["import"])
    return heroes


def import_records(root, *, browser=False):
    version = pointer(root)
    book = read(root, version)
    require(not version or book["gameplay"] == os.environ["RTA_CONTENT_HASH"])
    heroes = import_keys(book)
    records = [import_record(book["heroes"][hero]) for hero in heroes]
    if not browser:
        return records
    used, _ = hero_usage(book)
    return (version or "0"*19).encode(), [
        record + hero.encode("ascii") + bytes([hero in used])
        for hero, record in zip(heroes, records)]


def copy_hero(book,hero):
    source=book["heroes"][hero]
    copy=register(book,decode(source["record"],HERO),lineage=source.get("lineage",hero))
    for field in ("con_inventory","con_skill","con_attributes"):
        if field in source:
            book["heroes"][copy][field]=source[field]
    return copy


def duplicate_import(root,token):
    # Only the selected saved hero is copied. Campaign and quest state
    # continue to belong to their original runs.
    with locked(root):
        version=pointer(root)
        book=read(root,version)
        writer=os.environ["RTA_LIBRARY_SESSION"]
        require(os.environ.get("RTA_READONLY")!="1" and re.fullmatch("[0-9a-f]{32}",writer))
        require(book["writer"]==writer or version==os.environ.get("RTA_LIBRARY_BASE",""))
        require(book["gameplay"]==os.environ["RTA_CONTENT_HASH"])
        hero,=[k for k,v in book["heroes"].items() if v["token"]==token]
        key=copy_hero(book,hero)
        record=import_record(book["heroes"][key])
        commit(root,book,version,writer)
        return record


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


def permanent_con(root):
    library=os.environ.get("RTA_CON_LIBRARY")
    if not library:
        return False
    require(root.is_absolute() and root.name=="Universal" and root==Path(library)
            and root.resolve()==root and os.environ.get("RTA_CON_CHECKPOINTS")=="1"
            and os.environ.get("RTA_CON_ROUTE_CHECKPOINTS")=="1"
            and not os.environ.get("RTA_CON_TEST_HUB") and os.environ.get("RTA_CON_TRAVEL")!="1"
            and Path(os.environ["RTA_CON_ASSETS"]).resolve() not in root.parents,
            "Invalid permanent CON library or developer route.")
    return True


def check_con_session(book, root):
    permanent=permanent_con(root)
    if os.environ.get("RTA_CON_ROUTE_CHECKPOINTS")=="1":
        trial=Path(os.environ["RTA_CON_ASSETS"])
        require(os.environ.get("RTA_CON_CHECKPOINTS")=="1" and
                not os.environ.get("RTA_CON_TEST_HUB") and
                (permanent or root==trial/"Universal" and root.resolve()==root) and
                (trial/"campaign.txt").is_file(), "Expected a compatible campaign library.")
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


def guest_checkpoint(book, local_card, seat, hero, revision, *, previous=None):
    """Project a synchronized local CON checkpoint into a guest-owned slot.

    Input is the guest's own native snapshot after a confirmed joint save,
    never a peer's card. Return a card projection without publishing it.
    Seat indices are zero based and seat zero belongs to the host.
    """
    from con_slots import BY_SLOT
    rows=seats(local_card)
    require(area(local_card) in BY_SLOT and 0<seat<4 and (len(rows)==1 or seat<len(rows)),
            "Invalid CON guest checkpoint.")
    # The original online browser serializes its owner in row zero, even
    # when the owner is P2-P4. Full party snapshots retain the seat index.
    pos=rows[0 if len(rows)==1 else seat]
    record=local_card[pos:pos+HERO]
    check_hero(record)
    owner=book["heroes"].get(hero)
    if hero is None:
        # A freshly created lobby hero has no Universal identity until reload.
        require(previous is None and revision==0 and not any(record[20:32]) and 0 in record[:20],
                "Expected a newly created guest character.")
    else:
        require(owner and owner["revision"]==revision, "Reload the guest character before saving.")
        if previous and not any(record[20:32]):
            run=book["runs"].get(previous,{})
            require(run.get("new_guest_seat")==seat and run.get("guest_session")==os.environ.get("RTA_LIBRARY_SESSION")
                    and run.get("guest_session"), "Unbound guest character.")
            record=record[:20]+tagged(owner)[20:32]+record[32:]
        require(record[20:22]==b"RB" and record[22:32].hex()==owner["token"] and
                0 in record[:20], "Guest character does not match the local seat.")
    slots=native_slots(book,True)
    if previous is None:
        index=next((i for i,key in enumerate(slots) if not key and (i or not book.get("import"))),None)
    else:
        run=book["runs"].get(previous)
        require(previous in slots and run and run.get("shared_guest")==hero and
                run["party"]==[hero], "Shared campaign changed. Reload before saving.")
        index=slots.index(previous)
    require(index is not None, "No free CON slot for the shared checkpoint.")
    # Each hero is preceded by its own 14-byte return location. Drop all
    # other seats, including inactive rows left over from larger parties.
    first=FIRST-14
    data=bytearray(local_card)
    data[first:first+4*STRIDE]=local_card[pos-14:pos]+record+bytes(3*STRIDE)
    struct.pack_into("<H",data,0x6a,1)
    struct.pack_into("<I",data,0x31c,1)
    return index,bytes(data)


def save_guest(root, local_card, seat, hero, revision, base, *, previous=None, receipt=None, defeats=None, played=None):
    """Commit a confirmed checkpoint. Keep the returned generation and run locally."""
    from con_slots import BY_SLOT
    require(os.environ.get("RTA_READONLY")!="1", "Temporary instance.")
    with locked(root):
        require(pointer(root)==base, "Guest library changed. Reload before saving.")
        book=read(root,base)
        require(not base or book["gameplay"]==os.environ["RTA_CONTENT_HASH"])
        require(check_con_session(book,root)==ROUTE_LAYOUT)
        index,data=guest_checkpoint(book,local_card,seat,hero,revision,previous=previous)
        session=os.environ["RTA_LIBRARY_SESSION"]
        require(re.fullmatch("[0-9a-f]{32}",session))
        created=hero is None or (previous and book["runs"][previous].get("new_guest_seat")==seat)
        if hero is None:
            clean,_=inventory(data[FIRST:FIRST+HERO])
            hero=register(book,clean)
            data=data[:FIRST+20]+tagged(book["heroes"][hero])[20:32]+data[FIRST+32:]
        location=BY_SLOT[area(data)]
        canonical=location.encode().ljust(20,b"\0")+data[20:]
        key=ingest(book,canonical,previous,campaign="con",layout=ROUTE_LAYOUT)
        run=book["runs"][key]
        require(run["party"]==[hero] and (previous is None or previous==key))
        run.update(entry="savepoint",shared_guest=hero)
        if defeats is not None:run["defeats_v1"]=encode(checked_defeats(defeats))
        if created:
            run.update(guest_session=session,new_guest_seat=seat)
        book.setdefault("kelethin_slots",[None]*SLOTS)[index]=key
        if receipt is not None:
            book["guest_write"]=dict(receipt,run=key,session=session)
        require(con_slot(book,key)==data, "Guest checkpoint failed round-trip validation.")
        if played is not None:
            record_statistics(book,key,session,played)
        return commit(root,book,base,guest=receipt is not None),key,book["heroes"][hero]["revision"]


def store_guest_card(root, items, seat, identity, *, defeats=None, played=None):
    """Accept one local guest save. Never ingest the other party records."""
    require(len(identity)==32 and 0 in identity[:20] and 1<=seat<=3)
    base=pointer(root)
    book=read(root,base)
    session=os.environ["RTA_LIBRARY_SESSION"]
    prior=book.get("guest_write",{})
    _,slots=split(items,REGIONS[os.environ["RTA_LIBRARY_GAME"]])
    hashes={str(i):sha(row) for i,row in slots.items()}
    previous=None
    if prior.get("session")==session:
        require(prior["seat"]==seat and prior["identity"]==sha(identity))
        previous=prior["run"]
        hero,=book["runs"][previous]["party"]
        before=prior["hashes"]
    else:
        require(base==os.environ.get("RTA_LIBRARY_BASE","") or book["writer"]==session,
                "Reload the guest library.")
        before={str(i):sha(row) for i,row in split(projection(book,con=True),US)[1].items()}
        hero=None
        if any(identity[20:]):
            require(identity[20:22]==b"RB")
            hero=next((k for k,h in book["heroes"].items() if h["token"]==identity[22:].hex()),None)
            require(hero, "Guest character missing from the local library.")
    if hashes==before:
        return base
    changed=[i for i in slots if hashes[str(i)]!=before.get(str(i))]
    require(len(changed)==1 and before.keys()<=hashes.keys(), "Ambiguous guest card update.")
    data=slots[changed[0]]
    rows=seats(data)
    row=0 if len(rows)==1 else seat
    require(row<len(rows) and data[rows[row]:rows[row]+32]==identity,
            "Guest seat does not match the selected local hero.")
    revision=book["heroes"][hero]["revision"] if hero else 0
    receipt=dict(hashes=hashes,seat=seat,identity=sha(identity))
    return save_guest(root,data,seat,hero,revision,base,previous=previous,receipt=receipt,
                      defeats=defeats,played=played)[0]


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
        if "defeats_v1" in run:checked_defeats(decode(run["defeats_v1"]))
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


def refresh_achievements(root, book, *, retroactive):
    # This optional presentation layer must never invalidate a published save
    # or prevent the player from browsing worlds after an editor mistake.
    try:
        import rta_achievements
        rta_achievements.refresh(root, book, retroactive=retroactive)
    except Exception as exc:
        print(f"Could not refresh achievements: {exc}", file=sys.stderr)


def commit(root, book, expected, writer="", *, guest=False):
    require(pointer(root) == expected, "Progress changed. Reload the library and retry.")
    if not guest:
        book.pop("guest_write",None)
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
    refresh_achievements(root, book, retroactive=not writer and not guest)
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


def intact_generation(folder):
    try:
        if (folder/"library.sha256").read_text()!=sha((folder/"library.json").read_bytes()):
            return False
        manifest=folder/"integrity.json"
        return not manifest.exists() or manifest.read_bytes()==saves.library_integrity(folder)
    except (FileNotFoundError,UnicodeError):
        return False


def launcher_generation(root):
    # Never roll back a valid but incompatible schema, content pack or
    # layout. Only repair a missing pointer or demonstrable file damage.
    try:
        version=pointer(root)
    except ValueError:
        version=None
    if version=="":
        return version
    if version and intact_generation(root/version):
        return version
    for name in ("last-good","previous-good"):
        marker=root/name
        if not marker.is_file():
            continue
        backup=marker.read_bytes().decode("ascii",errors="replace").strip()
        if backup!=version and re.fullmatch("[0-9]{19}",backup) and intact_generation(root/backup):
            break
    else:
        raise ValueError("Damaged save library. No verified backup is available.")
    read(root,backup)
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        target=Path(tmp)/"pointer"
        saves.durable_file(target,backup.encode())
        target.replace(root/"current")
        saves.sync_folder(root)
    print(f"Recovered save generation {backup}. The latest save was damaged. "
          "Progress since this backup may be missing.",file=sys.stderr)
    return backup


def prepare(root, *, launcher=False):
    with locked(root):
        version = launcher_generation(root) if launcher else pointer(root)
        book = read(root, version)
        if launcher and permanent_con(root):
            check_con_session(book,root)
        changed = bool(version and upgrade(book, root/version))
        changed |= ensure_lineages(book)
        if version and (not (root/version/"roster.txt").is_file() or
                        (root/version/"roster.txt").read_bytes()!=roster(book)):
            changed = True
        # Prefer existing Reborn slots before filling spare space with originals.
        for code, source, original in sorted(sources(root), key=lambda s: s[2]):
            changed |= import_profile(root, book, code, source, original)
        if changed:
            version = commit(root, book, version)
        elif launcher:
            refresh_achievements(root, book, retroactive=True)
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


def native_owner_slot(book, slots, before, owner, writer, con):
    """Keep only the confirmed local player's row and return location.

    The online browser normally writes its owner to row zero. A full native
    snapshot instead carries the local view (P5-P8 each occupy physical P4).
    No remote hero data, including unused rows, belongs in a private run.
    """
    player,epoch,identity=owner
    capacity=os.environ.get("RTA_NATIVE_PARTY","")
    require(capacity in ("5","6","7","8") and 1<=player<=int(capacity) and
            0<epoch<=0xffffffff and len(identity)==40 and 0 in identity[:20] and
            os.environ.get("RTA_NATIVE_PARTY_SAVES")=="1" and os.environ.get("RTA_READONLY")=="0" and
            os.environ.get("RTA_INSTANCE")=="1", "Unconfirmed native room owner.")
    hashes={str(i):sha(data) for i,data in slots.items()}
    changed=[i for i in slots if hashes[str(i)]!=before.get(str(i))]
    require(before.keys()<=hashes.keys() and len(changed)<=1 and
            all(not key or i in slots for i,key in enumerate(native_slots(book,con))),
            "Incomplete or ambiguous native save. Existing saves were preserved.")
    if not changed:return None
    index,=changed
    data=slots[index]
    rows=seats(data)
    row=0 if len(rows)==1 else min(player-1,3)
    require(row<len(rows), "Unexpected native room card.")
    pos=rows[row]
    record=data[pos:pos+HERO]
    check_hero(record)
    if record[:32]+record[80:88]!=identity:
        matches=[i for i,p in enumerate(rows) if data[p:p+32]+data[p+80:p+88]==identity]
        raise ValueError(f"This character is not the local room owner. P{player} rows={len(rows)} "
                         f"matches={matches} name={record[:20]==identity[:20]} token={record[20:32]==identity[20:32]} "
                         f"class={record[80:88]==identity[32:40]}")
    prior=book.get("native_write",{})
    binding=[writer,epoch,player,con,sha(identity)]
    hero=None
    if prior.get("binding")==binding:
        hero=prior["hero"]
        require(hero in book["heroes"] and book["heroes"][hero]["revision"]==prior["revision"],
                "Native character changed. Rejoin before saving.")
    if any(identity[20:32]):
        require(identity[20:22]==b"RB", "Unknown native character identity.")
        tagged_id=next((k for k,h in book["heroes"].items() if h["token"]==identity[22:32].hex()),None)
        require(tagged_id and hero in (None,tagged_id), "Native character missing from the local library.")
        hero=tagged_id
    elif hero:
        # A fresh lobby character remains untagged until the next load.
        # Carry its identity only within this particular room and owner.
        record=record[:20]+tagged(book["heroes"][hero])[20:32]+record[32:]
    solo=bytearray(data)
    solo[FIRST-14:FIRST+HERO+3*STRIDE]=data[pos-14:pos]+record+bytes(3*STRIDE)
    struct.pack_into("<H",solo,0x6a,1)
    struct.pack_into("<I",solo,0x31c,1)
    return index,bytes(solo),hero,binding


COUNTERS=("kills","bosses","deaths","gold","distance")

def record_statistics(book,key,writer,played):
    # Receipts are cumulative within a clock epoch. Repeating a checkpoint
    # or branching to a new slot must not credit the same events twice.
    require(len(played) in (2,23,32) and all(0<=v<2**63 for v in played))
    epoch,elapsed,*events=played
    require(epoch>0)
    completed=events.pop(0) if events else 0
    require(completed<=3)
    peak=events.pop(20) if len(events)==29 else 0
    require(peak<=8)
    old=book.get("play_clock",{})
    if old.get("id")!=[writer,epoch]:old={}
    previous=old.get("ms",0)
    delta=max(0,elapsed-previous)
    # Existing 20-counter receipts have no online fields. Preserve both
    # directions when retrying an older snapshot in the same clock epoch.
    prior=old.get("counts",[])
    width=max(20,len(prior),len(events))
    prior=prior+[0]*(width-len(prior))
    current=[max(a,b) for a,b in zip(prior,events+[0]*(width-len(events)))]
    book["play_clock"]=dict(id=[writer,epoch],ms=previous+delta,counts=current)
    run=book["runs"][key]
    run["played_ms"]=run.get("played_ms",0)+delta
    campaign=run["campaign"]
    for seat,hero in enumerate(run["party"]):
        if not hero:continue
        entry=book["heroes"][hero]
        times=entry.setdefault("playtime_ms",{})
        times[campaign]=times.get(campaign,0)+delta
        stats=entry.setdefault("statistics",{}).setdefault(campaign,{})
        for i,field in enumerate(COUNTERS,5*seat):
            stats[field]=stats.get(field,0)+current[i]-prior[i]
        if len(played)==32:
            stats["party_size"]=max(peak,stats.get("party_size",0))
            for i,field in enumerate(("online_kills","online_bosses"),20+2*seat):
                stats[field]=stats.get(field,0)+current[i]-prior[i]
        # A shared hero's current level alone cannot prove which campaign
        # they played at that level. Remember it at each confirmed save.
        if key!="preview":
            stats["level"]=max(stats.get("level",0),decode(entry["record"],HERO)[88])
        if completed:stats["completed"]=stats.get("completed",0)|(1<<(completed-1))

def finish_statistics(root,key,con,played):
    # A finale may return straight to the title without a checkpoint.
    # Only update metadata on a bound campaign owned by this session.
    writer=os.environ["RTA_LIBRARY_SESSION"]
    require(os.environ.get("RTA_READONLY")!="1" and re.fullmatch("[0-9a-f]{32}",writer))
    with locked(root):
        version=pointer(root)
        book=read(root,version)
        require(book["gameplay"]==os.environ["RTA_CONTENT_HASH"] and
                (book["writer"]==writer or version==os.environ.get("RTA_LIBRARY_BASE")))
        run=book["runs"][key]
        require(run["campaign"]==("con" if con else "rta") and len(played) in (23,32) and played[2])
        record_statistics(book,key,writer,played)
        commit(root,book,version,writer)

def overview(root,index,*,active=None,played=None):
    with locked(root):
        version=pointer(root)
        book=read(root,version)
        require(not version or book["gameplay"]==os.environ["RTA_CONTENT_HASH"])
        keys=worlds(book)
        if active is None:
            require(0<=index<len(keys))
            party=list(filter(None,book["runs"][keys[index]]["party"]))
        else:
            # Apply the same checkpoint deltas to this private in-memory copy.
            # Never write, claim a slot or match characters by display name.
            key,con,*tokens=active
            require(con in ("0","1") and 1<=len(tokens)<=4 and len(played) in (23,32))
            campaign="con" if con=="1" else "rta"
            run=book["runs"].get(key,{})
            saved=run.get("party",[]) if run.get("campaign")==campaign else []
            known={h["token"]:k for k,h in book["heroes"].items()}
            party=[]
            for i,token in enumerate(tokens):
                hero=known.get(token) if token!="-" else (saved[i] if i<len(saved) else None)
                if not hero:
                    hero=f"temporary-{i}"
                    book["heroes"][hero]={}
                party.append(hero)
            book["runs"]["preview"]=dict(party=party,campaign=campaign)
            record_statistics(book,"preview",os.environ["RTA_LIBRARY_SESSION"],played)
        rows=[]
        for hero in party:
            entry=book["heroes"][hero]
            stats=entry.get("statistics",{})
            totals=[sum(values.get(field,0) for values in stats.values()) for field in COUNTERS]
            row=struct.pack("<5Q",*totals)
            for campaign in ("con","rta"):
                mask=stats.get(campaign,{}).get("completed",0)
                last=""
                difficulty=0
                for key in keys:
                    run=book["runs"][key]
                    if run["campaign"]!=campaign or hero not in run["party"]:continue
                    level=max(1,decode(run["world"],SIZE)[0x6c])
                    if run["checkpoint"]=="gameComplete":
                        mask|=1<<(level-1)
                    elif not last:
                        difficulty=level
                        last=location_title(run["checkpoint"],campaign=="con")
                name=re.sub(r"[^ -~]|%","?",last).encode("ascii")[:47]
                row+=struct.pack("<QBB48s",entry.get("playtime_ms",{}).get(campaign,0)//60000,
                                 mask,difficulty,name)
            rows.append(row.ljust(192,bytes(1)))
        return (version or "0"*19).encode()+struct.pack("<I",len(rows))+b"".join(rows)

def save(root, items, *, con=False, mount=None, defeats=None, native_owner=None, played=None):
    require(os.environ.get("RTA_READONLY") != "1", "Temporary instance.")
    writer = os.environ["RTA_LIBRARY_SESSION"]
    require(re.fullmatch("[0-9a-f]{32}", writer))
    code = REGIONS[os.environ["RTA_LIBRARY_GAME"]]
    settings, slots = split(items, code)
    with locked(root):
        version = pointer(root)
        book = read(root, version)
        same = book["writer"] == writer
        require(same or book.get("guest_write",{}).get("session")==writer or
                version == os.environ.get("RTA_LIBRARY_BASE", ""),
                "Another session changed the library. Reload before saving.")
        require(not version or book["gameplay"] == os.environ["RTA_CONTENT_HASH"])
        same = same and book.get("last_con",False)==con
        if con:
            room = check_con_session(book,root)
        # Selection is session-only. Bind the card view on the first actual
        # write, then retain its new run ID through asynchronous retries.
        retained=[]
        explicit_save=False
        active=source=None
        if mount is not None:
            expected,index,saving,*reserved=mount
            if reserved:
                active,*branch=reserved
                require(re.fullmatch("[0-9a-f]{32}",active))
                if branch:
                    source,=branch
                    require(index==-1 and saving and re.fullmatch("[0-9a-f]{32}",source))
                    if source in book["runs"]:
                        require(book["runs"][source]["campaign"]==("con" if con else "rta"))
            binding=[writer,expected,index,con,saving,*reserved]
            if book.get("world_mount")!=binding:
                explicit_save=saving
                require(expected==(version or "0"*19),"Stale world selection.")
                require(not con or room==ROUTE_LAYOUT)
                previous=native_slots(book,con)
                bind_world(book,index,con,saving)
                # Remounting projects the selected world into slot zero.
                # Carry untagged seats only from that exact world and session.
                selected=native_slots(book,con)[0]
                if active:
                    require(selected==active if selected else active not in book["runs"],"Save target changed.")
                prior=source or selected
                if same and saving and prior and prior in previous and "unmarked" in book:
                    retained=book["unmarked"][previous.index(prior)]
                book["world_mount"]=binding
                same=False
        else:
            book.pop("world_mount",None)
        visible = book.setdefault("kelethin_slots",[None]*SLOTS) if con else book["visible"]
        if active:
            # A checkpoint card is a single-world projection. Reject an
            # interrupted overwrite or a browser that wrote another slot.
            require(visible[0] in (None,active) and not any(visible[1:]))
            require(set(slots)=={0} or (not slots and not visible[0] and not native_owner),
                    "Incomplete checkpoint. Existing campaigns were preserved.")
        before = book["last"] if same else {
            str(i): sha(data) for i, data in split(projection(book,con=con), US)[1].items()}
        if native_owner is not None:
            require(root.name=="Universal" and (mount is None or active) and (not con or room==ROUTE_LAYOUT))
            bound=native_owner_slot(book,slots,before,native_owner,writer,con)
            if bound is None and not explicit_save and settings==book["settings"]:return version
        if con and permanent_con(root):
            require(all(not key or i in slots for i,key in enumerate(visible)),
                    "Incomplete CON card. Existing campaigns were preserved.")
            require(sum(before.get(str(i))!=sha(data) for i,data in slots.items())<=1,
                    "Ambiguous CON write. Existing campaigns were preserved.")
        def revisions(key):
            return {h: book["heroes"][h]["revision"] for h in book["runs"][key]["party"] if h} if key else {}
        if not same or "slot_revisions" not in book:
            book["slot_revisions"] = [revisions(key) for key in visible]
            book["unmarked"] = [[] for _ in range(SLOTS)]
            book["unmarked"][0] = retained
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
                latest=revisions(key)
                snapshot=book["slot_revisions"][i]
                # Another slot written by this exact room owner can have
                # advanced the shared hero since this slot was selected.
                # Only accept the revision verified by native_owner_slot.
                if (native_owner is not None and bound and bound[2] in latest and
                        book.get("native_write",{}).get("binding")==bound[3]):
                    snapshot={**snapshot,bound[2]:latest[bound[2]]}
                require(latest == snapshot,
                        "This slot has older character data. Reload the saved game before saving.")
                data = slots[i]
                new_id=active if not key else None
                overwrite=bool(mount is not None and saving and index>=0 and i==0 and key)
                if native_owner is not None:
                    require(bound and bound[0]==i)
                    _,data,owner_hero,binding=bound
                    overwrite=bool(key)
                elif (key or source) and book["unmarked"][i]:
                    # A newly created native hero has no handle until reloaded.
                    # Retain the binding for subsequent writes of the same seat.
                    data = bytearray(data)
                    for pos, hero in zip(seats(data), book["runs"][key or source]["party"]):
                        if hero in book["unmarked"][i] and not any(data[pos+20:pos+32]):
                            prior = tagged(book["heroes"][hero])
                            if data[pos:pos+20] == prior[:20] and data[pos+80:pos+88] == prior[80:88]:
                                data[pos+20:pos+32] = prior[20:32]
                if con and room==ROUTE_LAYOUT:
                    from con_slots import BY_SLOT
                    location=BY_SLOT.get(area(data).lower())
                    require(location,"Unmapped CON checkpoint archive.")
                    canonical=location.encode().ljust(20,b"\0")+data[20:]
                    current=ingest(book,canonical,key,campaign="con",layout=ROUTE_LAYOUT,overwrite=overwrite,new_id=new_id)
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
                    current = ingest(book,bytes(data),key,overwrite=overwrite,new_id=new_id)
                if native_owner is not None:
                    hero,=book["runs"][current]["party"]
                    require(hero and owner_hero in (None,hero))
                    book["native_write"]=dict(binding=binding,hero=hero,revision=book["heroes"][hero]["revision"])
                if defeats is not None:
                    book["runs"][current]["defeats_v1"]=encode(checked_defeats(defeats))
                book["runs"][current]["saved_ns"]=time.time_ns()
                visible[i] = current
                book["slot_revisions"][i] = revisions(current)
                book["unmarked"][i] = [h for pos, h in zip(seats(data), book["runs"][current]["party"])
                                       if h and not any(slots[i][pos+20:pos+32])]
            elif i==0 and key and explicit_save and defeats is not None:
                # A selected overwrite can have identical native bytes. Never
                # apply this exception to settings writes or unrelated slots.
                book["runs"][key]["defeats_v1"]=encode(checked_defeats(defeats))
                book["runs"][key]["saved_ns"]=time.time_ns()
        if played is not None:
            if native_owner is not None and bound:
                record_statistics(book,visible[bound[0]],writer,played)
            elif explicit_save and visible[0]:
                record_statistics(book,visible[0],writer,played)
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


def worlds(book):
    # Physical card slots are just a view. A party is one world, even when
    # several of its heroes also appear in other campaigns.
    return sorted(book["runs"],key=lambda k: book["runs"][k].get("saved_ns",0),reverse=True)


def hero_usage(book):
    # Count identities, including worlds outside the five projected slots.
    seen, shared = set(), set()
    for run in book["runs"].values():
        for hero in filter(None, run["party"]):
            if hero in seen:
                shared.add(hero)
            seen.add(hero)
    for run in book.get("con_runs", {}).values():
        shared.add(run["hero"])
        shared.update(run.get("companions", []))
    return seen | shared, seen - shared


def exclusive_heroes(book):
    return hero_usage(book)[1]


def location_title(location,con):
    title={"hub":"Plane of Tranquility","strife":"Field of Strife",
           "blood1":"Plane of Blood","kelethin":"Kelethin","faydark1":"Lesser Faydark",
           "gameComplete":"Completed Game"}.get(location,location.replace("_"," ").title())
    if con:
        from con_slots import area_title
        title=area_title(location) or title
    return title

def world_rows(root):
    with locked(root):
        version=pointer(root)
        book=read(root,version)
        require(not version or book["gameplay"]==os.environ["RTA_CONTENT_HASH"])
        refresh_achievements(root, book, retroactive=True)
        rows=[]
        exclusive=exclusive_heroes(book)
        for key in worlds(book):
            run=book["runs"][key]
            con=run["campaign"]=="con"
            location=run["checkpoint"]
            title=location_title(location,con)
            # Four fixed 27-byte party records in the existing browser packet.
            # Keep the Reborn class tag so the host can resolve custom classes.
            party=bytearray()
            mask=0
            for j,hero in enumerate(filter(None,run["party"])):
                if hero in exclusive:
                    mask |= 1 << j
                h=tagged(book["heroes"][hero])
                name=h[:20].split(bytes(1))[0]
                party+=re.sub(rb"[^ -~]|%",b"?",name).ljust(20,b"\0")
                party+=bytes([h[88],h[84],h[80]])+h[19500:19504]
            require(len(party)<=108)
            status=2 if run["layout"]!=(ROUTE_LAYOUT if con else LAYOUT) else int(location=="gameComplete")
            def field(text,n):
                return re.sub(r"[^ -~]|%","?",text).encode("ascii")[:n-1].ljust(n,bytes(1))
            difficulty=decode(run["world"],SIZE)[0x6c]
            stamp=time.strftime("%Y-%m-%d %H:%M",time.localtime(run["saved_ns"]/1e9)) if run.get("saved_ns") else ""
            # The 16-character date and its terminator leave fifteen bytes
            # in each fixed browser row for five little-endian minute counts.
            minutes=[run.get("played_ms",0)]
            minutes.extend(sum(book["heroes"][key].get("playtime_ms",{}).values())
                           for key in filter(None,run["party"]))
            times=b"".join(min(ms//60000,0xffffff).to_bytes(3,"little") for ms in minutes)
            rows.append(bytes([con,status])+field(title,48)+party.ljust(108,b"\0")+
                        bytes([difficulty])+field(stamp,17)+times.ljust(15,bytes(1))+bytes([mask]))
        return (version or "0"*19).encode()+struct.pack("<I",len(rows))+b"".join(rows)


def bind_world(book,index,con,saving):
    key=None
    if index>=0:
        keys=worlds(book)
        require(index<len(keys))
        key=keys[index]
        run=book["runs"][key]
        require(run["campaign"]==("con" if con else "rta") and
                run["layout"]==(ROUTE_LAYOUT if con else LAYOUT) and run["checkpoint"]!="gameComplete")
    else:
        require(index==-1 and saving)
    view=[key]+[None]*(SLOTS-1)
    book.pop("import",None)
    book["kelethin_slots" if con else "visible"]=view


def checked_browser(root, expected, *, lobby_read=False):
    version=pointer(root)
    require(expected==(version or "0"*19),"Reopen the save browser.")
    book=read(root,version)
    writer=os.environ["RTA_LIBRARY_SESSION"]
    require(re.fullmatch("[0-9a-f]{32}",writer) and (lobby_read or os.environ.get("RTA_READONLY")!="1"))
    # Read-only launchers have no writer lease. The locked generation check
    # above still pins the exact world list displayed in the lobby.
    readonly_lobby=lobby_read and os.environ.get("RTA_READONLY")=="1"
    require(readonly_lobby or book["writer"]==writer or version==os.environ.get("RTA_LIBRARY_BASE","") or
            book.get("guest_write",{}).get("session")==writer,"Another session changed the library.")
    require(not version or book["gameplay"]==os.environ["RTA_CONTENT_HASH"])
    return book,writer


def delete_character(root, expected, hero, card_con):
    """Delete only an unreferenced identity from the displayed generation."""
    with locked(root):
        book,writer=checked_browser(root,expected)
        used,_=hero_usage(book)
        require(hero in book["heroes"] and hero not in used,"Character in use or missing.")
        if book.get("import")==hero:
            del book["import"]
        del book["heroes"][hero]
        items=projection(book,REGIONS[os.environ["RTA_LIBRARY_GAME"]],con=card_con)
        card=mc.make_card(time.localtime(),items=items,prefix=True)
        commit(root,book,expected,writer)
        return card


def delete_world(root, expected, index, con, mask, card_con):
    """Remove one world and only explicitly selected last-use heroes."""
    with locked(root):
        book,writer=checked_browser(root,expected)
        keys=worlds(book)
        require(0<=index<len(keys))
        key=keys[index]
        run=book["runs"][key]
        require(run["campaign"]==("con" if con else "rta"))
        party=list(filter(None,run["party"]))
        require(0<=mask<1<<len(party))
        remove={h for j,h in enumerate(party) if mask & (1<<j)}
        require(remove<=exclusive_heroes(book),"A hero still has another save.")
        del book["runs"][key]
        for hero in remove:
            del book["heroes"][hero]
        for name in ("visible","kelethin_slots"):
            if name in book:
                book[name]=[None if k==key else k for k in book[name]]
        # Reopen with an unbound card. Never let a later write target a
        # different world that happened to occupy the same physical slot.
        bind_world(book,-1,card_con,True)
        for name in ("world_mount","slot_revisions","unmarked"):
            book.pop(name,None)
        book.update(last={},last_con=card_con)
        items=projection(book,REGIONS[os.environ["RTA_LIBRARY_GAME"]],con=card_con)
        card=mc.make_card(time.localtime(),items=items,prefix=True)
        commit(root,book,expected,writer)
        return card


def mount_world(root, expected, index, con, saving, *, lobby=False, with_defeats=False,
                active=None, with_binding=False):
    """Bind one checked world to the native browser without deleting other runs."""
    with locked(root):
        if active is not None:
            require(saving and with_binding and not lobby and (active=="-" or re.fullmatch("[0-9a-f]{32}",active)))
            expected=pointer(root) or "0"*19
        book,_=checked_browser(root,expected,lobby_read=lobby and not saving)
        if active is not None:
            # Resolve under the same lock as projection. A deleted world
            # becomes a new save, never the next row or another hero's run.
            index=worlds(book).index(active) if active in book["runs"] else -1
        if con:
            require(check_con_session(book,root)==ROUTE_LAYOUT)
        bind_world(book,index,con,saving)
        def result(data):
            key=native_slots(book,con)[0]
            if with_defeats:
                kills=b"" if saving else decode(book["runs"][key].get("defeats_v1",""))
                data=struct.pack("<I",len(kills))+kills+data
            if with_binding:
                # Reserve the first save's ID without publishing an empty run.
                return struct.pack("<19si32s?",expected.encode(),index,(key or identifier()).encode(),not book["runs"])+data
            return data
        if lobby:
            # Serialize only the selected world. Never install a guest card or
            # persist the temporary binding on the hosting player's library.
            require(not saving and index>=0)
            key=native_slots(book,con)[0]
            return result(con_slot(book,key) if con else resume(book,key))
        items=projection(book,REGIONS[os.environ["RTA_LIBRARY_GAME"]],con=con)
        return result(mc.make_card(time.localtime(),items=items,prefix=True))


def manage(root, action, key="", expected="", *, native=False):
    with locked(root):
        version = pointer(root)
        book = read(root, version)
        if action == "list":
            return dict(version=version, runs=list(choices(book)))
        require(expected == version, "The library changed. Reopen the save browser.")
        require(action in ("continue", "new", "create", "duplicate"))
        writer = ""
        if native:
            writer = os.environ["RTA_LIBRARY_SESSION"]
            require(os.environ.get("RTA_READONLY") != "1" and re.fullmatch("[0-9a-f]{32}", writer))
            require(book["writer"] == writer or book.get("guest_write",{}).get("session")==writer or
                    version == os.environ.get("RTA_LIBRARY_BASE", ""),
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
                    hero = copy_hero(book,hero)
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
        launcher=sys.argv[2:]==["--launcher"]
        version = prepare(root,launcher=launcher)
        if len(sys.argv) > 2 and not launcher:
            print(json.dumps(manage(root, *sys.argv[2:])))
        else:
            print(version)
    except (ValueError, OSError, KeyError, TypeError) as exc:
        sys.exit(f"Save library: {exc}")
