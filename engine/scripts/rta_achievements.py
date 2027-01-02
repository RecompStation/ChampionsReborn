"""Local, profile-wide achievements. The Universal library lock serializes updates."""
import base64
import json
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
import time


CATALOG = Path(__file__).resolve().parents[1] / "achievements.json"
RACES = ("Barbarian", "Barbarian", "Wood Elf", "Wood Elf", "High Elf", "High Elf",
         "Erudite", "Erudite", "Dark Elf", "Dark Elf", "Vah Shir", "Iksar")
METRICS = ("kills", "bosses", "deaths", "gold", "distance", "minutes", "level",
           "completed", "party_size", "online_kills", "online_bosses", "classes_at_80")
IDENTIFIER = re.compile("[a-z][a-z0-9_]{0,47}")


def validate(definitions):
    """Shared by the game and content editor. Reject ambiguous or unrenderable rows."""
    # Original catalogues stored reward text inline. Resolve shared titles
    # before passing entries to the same evaluator and unlock ledger.
    if isinstance(definitions, dict):
        titles = definitions.get("titles")
        definitions = definitions.get("achievements")
        if not isinstance(titles, list) or len(titles) > 200 or not isinstance(definitions, list):
            raise ValueError("Expected achievements and up to 200 titles.")
        by_id, names = {}, set()
        for i, title in enumerate(titles, 1):
            if not isinstance(title, dict):
                raise ValueError(f"Title {i}: expected an object.")
            key, name = title.get("id"), title.get("name")
            if not isinstance(key, str) or not IDENTIFIER.fullmatch(key) or key in by_id:
                raise ValueError(f"Title {i}: invalid or duplicate ID.")
            if (not isinstance(name, str) or not re.fullmatch("[ -~]{1,20}", name)
                    or not name.strip() or name.strip().lower() in names):
                raise ValueError(f"Title {i}: use a unique name of 1 to 20 printable ASCII characters.")
            if title.get("position") not in ("above", "below"):
                raise ValueError(f"Title {i}: choose above or below the name.")
            by_id[key] = title
            names.add(name.strip().lower())
        resolved = []
        for i, item in enumerate(definitions, 1):
            key = item.get("title") if isinstance(item, dict) else None
            if not isinstance(key, str) or (key and key not in by_id):
                raise ValueError(f"Achievement {i}: unknown title.")
            title = by_id.get(key, {})
            resolved.append(dict(item, title=title.get("name", ""), position=title.get("position", "above")))
        definitions = resolved
    if not isinstance(definitions, list) or len(definitions) > 200:
        raise ValueError("Expected a list of at most 200 achievements.")
    ids = set()
    for i, item in enumerate(definitions, 1):
        def check(ok, message):
            if not ok:
                raise ValueError(f"Achievement {i}: {message}")
        check(isinstance(item, dict), "expected an object.")
        key = item.get("id")
        check(isinstance(key, str) and IDENTIFIER.fullmatch(key), "invalid ID.")
        check(key not in ids, f"duplicate ID {key}.")
        ids.add(key)
        for field, size in (("name", 24), ("description", 120), ("category", 16), ("title", 20)):
            text = item.get(field)
            check(isinstance(text, str) and (field == "title" or text.strip()) and
                  len(text) <= size and re.fullmatch("[ -~]*", text),
                  f"{field} must use printable ASCII and fit in {size} characters.")
        for field in ("enabled", "hidden"):
            check(type(item.get(field)) is bool, f"{field} must be a boolean.")
        check(item.get("scope") in ("profile", "character"), "invalid scope.")
        check(item.get("match") in ("all", "any"), "invalid match.")
        check(item.get("icon") in ("sword", "shield", "star", "crown"), "invalid icon.")
        check(item.get("race") in ("", *RACES), "unknown race.")
        job = item.get("class")
        check(type(job) is int and -1 <= job <= 255 and job != 7, "invalid class.")
        check(type(item.get("points")) is int and 0 <= item["points"] <= 9999, "invalid points.")
        rules = item.get("conditions")
        check(isinstance(rules, list) and 1 <= len(rules) <= 8, "expected 1 to 8 conditions.")
        for rule in rules:
            check(isinstance(rule, dict) and rule.get("metric") in METRICS, "invalid metric.")
            check(rule.get("campaign") in ("any", "con", "rta"), "invalid campaign.")
            if rule["metric"] == "classes_at_80":
                check(item["scope"] == "profile" and job == -1,
                      "class mastery requires Across characters and Any class.")
            limit = {"completed": 1, "party_size": 8, "classes_at_80": 7}.get(rule["metric"], 2147483647)
            check(type(rule.get("target")) is int and 1 <= rule["target"] <= limit,
                  f"target must be 1 to {limit}.")
            diff = rule.get("difficulty")
            check(type(diff) is int and 0 <= diff <= 3 and (not diff or rule["metric"] == "completed"),
                  "difficulty applies only to campaign completion.")
    return definitions


def load(path):
    definitions = json.loads(path.read_text(encoding="utf-8-sig"))
    return validate(definitions)


def characters(book):
    # The roster is authoritative. A single character can appear in many saves
    # and both campaigns. A deliberate copy starts with its own empty counters.
    roster = {}
    for key, entry in book["heroes"].items():
        record = base64.b64decode(entry["record"], validate=True)
        job, race = struct.unpack_from("<II", record, 80)
        tag, = struct.unpack_from("<I", record, 19500)
        # Custom classes and specializations carry the actual job in the low
        # byte. The ordinary class field can instead identify the donor class.
        if tag >> 8 == 0x434c53 or tag >> 16 == 0x5350:
            job = tag & 255
        stats = {}
        for campaign in ("con", "rta"):
            values = dict(entry.get("statistics", {}).get(campaign, {}))
            values["minutes"] = entry.get("playtime_ms", {}).get(campaign, 0)
            stats[campaign] = values
        roster[key] = (RACES[race] if race < len(RACES) else None, job, record[88], stats)
    # Legacy completed worlds may predate the counters. Only a saved finale
    # proves completion. Do not infer difficulty or victory from hero level.
    for run in book["runs"].values():
        if run["checkpoint"] != "gameComplete" or run["campaign"] not in ("con", "rta"):
            continue
        difficulty = max(1, base64.b64decode(run["world"][:148])[0x6c])
        if difficulty > 3:
            continue
        for hero in filter(None, run["party"]):
            stats = roster[hero][3][run["campaign"]]
            stats["completed"] = stats.get("completed", 0) | (1 << (difficulty - 1))
    return list(roster.values())


def measure(rule, heroes):
    metric, campaign = rule["metric"], rule["campaign"]
    if metric == "classes_at_80":
        # A class counts once across the roster, even with multiple heroes
        # or campaign records. Custom classes cannot stand in for a base class.
        level_rule = dict(metric="level", campaign=campaign, target=80)
        classes = {hero[1] for hero in heroes if 0 <= hero[1] < 7
                   and measure(level_rule, [hero]) == 80}
        return min(len(classes), rule["target"])
    total = 0
    for _, _, level, stats in heroes:
        if metric == "level" and campaign == "any":
            total = max(total, level)
        for name, values in stats.items():
            if campaign not in ("any", name):
                continue
            value = values.get(metric, 0)
            if metric == "completed":
                diff = rule["difficulty"]
                if value & (1 << (diff - 1) if diff else 7):
                    return 1
            elif metric in ("level", "party_size"):
                total = max(total, value)
            else:
                total += value
    if metric == "minutes":
        total //= 60000
    return min(total, rule["target"])


def progress(item, roster):
    heroes = [hero for hero in roster if (not item["race"] or item["race"] == hero[0])
              and item["class"] in (-1, hero[1])]
    rules = item["conditions"]
    # All requirements of a character achievement must be met by one hero.
    # Prefer more finished requirements, breaking ties by fractional progress.
    groups = [[h] for h in heroes] if heroes and item["scope"] == "character" else [heroes]

    def score(group):
        pairs = [(measure(rule, group), rule["target"]) for rule in rules]
        if len(pairs) == 1 or item["match"] == "any":
            current, target = max(pairs, key=lambda p: p[0] / p[1])
            rank = (current / target, 0)
        else:
            current, target = sum(n == goal for n, goal in pairs), len(pairs)
            rank = (current, sum(n / goal for n, goal in pairs))
        return rank, current, target, pairs

    _, current, target, pairs = max(map(score, groups), key=lambda result: result[0])
    parts = []
    for rule, (n, goal) in zip(rules, pairs):
        prefix = "" if rule["campaign"] == "any" else rule["campaign"].upper() + " "
        if rule["difficulty"]:
            prefix += ("", "Adventurous", "Courageous", "Champion")[rule["difficulty"]] + " "
        label = {"classes_at_80":"Classes at level 80", "kills":"Enemies defeated", "party_size":"Party size", "completed":"Campaign clears",
                 "online_kills":"Online kills", "online_bosses":"Online bosses"}.get(
                     rule["metric"], rule["metric"].capitalize())
        parts.append(f"{prefix}{label} {n}/{goal}")
    return current, target, (" + " if item["match"] == "all" else " or ").join(parts)


def evaluate(definitions, book, unlocked, date):
    roster = characters(book)
    rows = []
    for item in definitions:
        if not item["enabled"]:
            continue
        key = item["id"]
        current, target, summary = progress(item, roster)
        if current == target:
            unlocked.setdefault(key, date)
        stamp = unlocked.get(key, "")
        if item["hidden"] and not stamp:
            fields = (key, "Hidden Achievement", "", "", "star", 0, "", 0, 0, "", 1, "", "", -1, "")
        else:
            fields = (key, item["name"], item["description"], item["category"], item["icon"],
                      item["points"], item["title"], target if stamp else current, target, stamp,
                      0, "" if stamp else summary, item["race"], item["class"], item["scope"])
            if item.get("position") == "below":
                fields += ("below",)
        rows.append("\t".join(map(str, fields)) + "\n")
    return "".join(rows).encode("ascii")


def replace(path, data):
    if path.exists() and path.read_bytes() == data:
        return
    fd, tmp = tempfile.mkstemp(dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            if path.suffix == ".json":
                stream.flush()
                os.fsync(stream.fileno())
        os.replace(tmp, path)
    finally:
        Path(tmp).unlink(missing_ok=True)


def refresh(root, book, *, retroactive):
    # The caller holds the Universal lock. Keep unlocks outside the rotating
    # generations so loading an older world cannot revoke earned titles.
    if os.environ.get("RTA_READONLY") == "1":
        return
    definitions = load(CATALOG)
    ledger = root / "achievements.json"
    unlocked = json.loads(ledger.read_bytes()) if ledger.exists() else {}
    if not isinstance(unlocked, dict) or any(
            not IDENTIFIER.fullmatch(key) or not isinstance(value, str) or not
            re.fullmatch(r"Retroactive|[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}", value)
            for key, value in unlocked.items()):
        raise ValueError("Unreadable achievement history.")
    date = "Retroactive" if retroactive else time.strftime("%Y-%m-%d %H:%M", time.gmtime())
    data = evaluate(definitions, book, unlocked, date)
    if unlocked:
        replace(ledger, json.dumps(unlocked, sort_keys=True).encode("ascii"))
    replace(root / "achievements.tsv", data)


if __name__ == "__main__":
    try:
        load(Path(sys.argv[1]))
    except (OSError, ValueError) as exc:
        sys.exit(str(exc))
