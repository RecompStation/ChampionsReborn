"""Run isolated multiplayer scenarios from the project checkout. See docs/native-party.md."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "engine/build"
CASES = ("offline", "network", "regression", "authority", "disconnect", "roster", "interaction", "menus", "revive", "wipe", "save", "endurance",
         "loot", "dialogue", "gate", "shop", "isolate", "all-menus", "level-menu", "options-menu", "defer", "survivor-save", "solo", "parity", "recovery")


def audit_repair(trace, players):
    # The probe disturbs 15 consecutive checks. Only count the host's own
    # refreshes, not requests or the periodic inventory sampling.
    sweep = re.search(r"\[room\] host state sweep tick=(6\d\d) peers=[0-9a-f]+ bags=(\d+)", trace)
    if not sweep or int(sweep[2]) != players * 3:
        return "Missing full-party inventory sweep"
    start, count = map(int, sweep.groups())
    bags = {int(detail) for tick, detail in re.findall(
        r"\[room\] host refresh tick=(\d+) flags=[0-9a-f]+ detail=(\d+)", trace)
        if start <= int(tick) < start + 36 and int(detail) < count}
    if len(bags) != count:
        return f"Only {len(bags)} of {count} inventory bags refreshed"
    for seat in range(2, players+1):
        if not re.search(rf"\[room\] host convergence P{seat} tick=62\d\b", trace):
            return f"Missing host confirmation after prolonged drift on P{seat}"
    return None


def audit_soak(folder, minutes, expected):
    """Check the full paced window independently of movement fixture assertions."""
    end = 1200 + minutes * 1200
    reference = None
    seats = set()
    profile = json.loads((folder / "stress-summary.json").read_text())
    if len(profile["clients"]) != expected:
        raise ValueError("Missing performance samples")
    for client in profile["clients"]:
        if client["seconds"] < minutes * 60:
            raise ValueError(f"Short client run for PID {client['pid']}")
        path = folder / f"client-{client['pid']}.log"
        data = path.read_text(encoding="utf-8", errors="replace")
        heaps = re.findall(r"heap verified P(\d+) tick=(\d+) ", data)
        if not heaps or len({seat for seat, _ in heaps}) != 1:
            raise ValueError(f"Missing or changed player in {path}")
        seats.add(int(heaps[0][0]))
        world = re.findall(r"^\[room\] disc world .+$", data, re.M)
        samples = [s for s in world if 0 < int(s.split()[3]) <= end]
        ticks = list(range(300, end+1, 300))
        if ([int(s.split()[3]) for s in samples] != ticks or
                [int(t) for _, t in heaps if 0 < int(t) <= end] != ticks or
                (reference is not None and samples != reference)):
            raise ValueError(f"World or heap sample gap or disagreement in {path}")
        reference = samples
        checks = set(re.findall(r"disc checks verified (\d+) tick (\d+)", data))
        if any((str(t * (expected-1)), str(t+1)) not in checks for t in ticks):
            raise ValueError(f"Missing peer comparisons in {path}")
        if (re.search(r"heap invalid|native wait |disc checksum mismatch|character check mismatch mask [1-9]|"
                      r"five native stopped|native controller error|disc scheduler invalid|"
                      r"recovered (animation|angle) wrap|cyclic empty IPU DMA tags", data) or
                any(int(t) <= end for t in re.findall(r"connection ended at input (\d+)", data))):
            raise ValueError(f"Early disconnect or simulation failure in {path}")
    if seats != set(range(1, expected+1)):
        raise ValueError("Incomplete party")
    print(f"{expected} clients agreed through tick {end}, {len(reference)} world and heap samples per client")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cases", nargs="+", choices=CASES, default=CASES)
    parser.add_argument("--campaign", choices=("rta", "con", "both"), default="both")
    parser.add_argument("--players", type=int, choices=range(2, 9), nargs="+", default=list(range(2, 9)))
    parser.add_argument("--crash-seat", type=int, choices=range(2, 9), help="Guest to stop in expanded disconnect tests (default last seat)")
    parser.add_argument("--minutes", type=int, choices=range(1, 61), default=30, metavar="1..60")
    parser.add_argument("--full-timeout", action="store_true", help="Use the shipping 30s input deadline for every network test")
    parser.add_argument("--all-regions", action="store_true", help="Also test US-only and EU-only relay rooms")
    parser.add_argument("--chat", action="store_true", help="Assert delivery of full-length messages from every client in live native rooms")
    parser.add_argument("--shots", action="store_true", help="Keep periodic gameplay frames for visual checks")
    parser.add_argument("--no-build", action="store_true", help="Use existing Release test and relay binaries")
    parser.add_argument("--lockstep", action="store_true", help="Exercise legacy gameplay without host state updates")
    parser.add_argument("--test-bin", type=Path, help="Use a separate RoomTests output folder for concurrent runs")
    parser.add_argument("--audit", type=Path, help="Recheck an existing endurance test directory")
    args = parser.parse_args()
    if args.lockstep and {"authority","isolate","defer","survivor-save","parity","recovery"}.intersection(args.cases):
        parser.error("Choose non-authority cases for --lockstep")
    if args.crash_seat and (not {"disconnect","isolate","survivor-save"}.intersection(args.cases) or min(args.players)<max(5,args.crash_seat)):
        parser.error("--crash-seat requires expanded disconnect tests containing that seat")
    if args.audit:
        audit_soak(args.audit, args.minutes, max(args.players))
        return 0
    BUILD.mkdir(exist_ok=True)
    reports = Path(tempfile.mkdtemp(prefix="stress-", dir=BUILD))
    print("Reports", reports, flush=True)
    results = []
    # Do not inherit a public URL, a library, a custom pack or another replay.
    clean = {k: v for k, v in os.environ.items() if not k.upper().startswith(("RTA_", "ROOM_", "PS2_"))}
    clean.update(ROOM_LOOPBACK_ONLY="1", RTA_DISC_SHOTS="1" if args.shots else "0", RTA_DISC_TRAVEL="0",
                 RTA_FIFTH_TRACE="1", RTA_LAYOUT_TRACE="1")
    if args.lockstep:
        clean["RTA_HOST_AUTHORITY"]="0"
    test_bin = args.test_bin or Path("Tests/RoomTests/bin/Release/net10.0")
    dll = ["dotnet", str(test_bin / "RoomTests.dll")]

    def run(name, command, **env):
        if (args.chat and "--game" in command and any(arg.startswith("--native-count=") for arg in command)
                and "--crash-guest" not in command and "--desync-guest" not in command):
            env["RTA_DISC_CHAT"]="1"
        if "--authority-drift" in command:
            env["RTA_TEST_DROP_REPAIR"]="1"
        log = reports / (name + ".log")
        start = time.monotonic()
        print("Running", name, flush=True)
        with log.open("wb") as out:
            code = subprocess.run(command, cwd=ROOT, env={**clean, **env}, stdout=out,
                                  stderr=subprocess.STDOUT).returncode
        entry = dict(name=name, command=command, exit=code, seconds=round(time.monotonic()-start, 2))
        with log.open(encoding="utf-8", errors="replace") as stream:
            for line in stream:
                match = re.fullmatch(r"\[stress\] directory (.+)", line.strip())
                if match:
                    folder = Path(match[1]).resolve()
                    if folder.parent != (ROOT / "engine/games/rta/room-tests").resolve():
                        raise ValueError("Unexpected fixture directory")
                    entry["directory"] = str(folder)
                    summary = folder / "stress-summary.json"
                    if summary.exists():
                        entry["metrics"] = json.loads(summary.read_text())
                    break
        if "--game" in command and not code:
            with log.open(encoding="utf-8", errors="replace") as stream:
                for line in stream:
                    if re.search(r"\[room\] (recovered (animation|angle) wrap|cyclic empty IPU DMA tags|native wait .*action=disconnect)", line):
                        entry["audit_error"] = line.strip()
                        code = entry["exit"] = 1
                        break
        if not code and "--authority-drift" in command:
            trace = log.read_text(errors="replace")
            repair = audit_repair(trace, int(name.split("-")[1]))
            if repair:
                entry["audit_error"] = repair
                code = entry["exit"] = 1
            resumed = re.findall(r"forced reconnect resumed P(\d+) serial=(\d+)", trace)
            if "native drop repair verified" not in trace:
                entry["audit_error"] = "Missing native drop creation/removal"
                code = entry["exit"] = 1
            if sorted(resumed) != [("1", "600"), (name.split("-")[1], "300")]:
                entry["audit_error"] = "Missing host or guest reconnect confirmation"
                code = entry["exit"] = 1
        if not code and env.get("RTA_COMMAND_FAULT") == "1":
            trace = log.read_text(errors="replace")
            held = re.findall(r"host deferred P(\d+) tick=(\d+) channel=(\d+)", trace)
            resumed = [(seat, str(int(tick)-int(age)), channel) for seat, tick, age, channel in
                       re.findall(r"host resumed P(\d+) tick=(\d+) age=(\d+) channel=(\d+)", trace)]
            if not held or sorted(held) != sorted(resumed):
                entry["audit_error"] = f"Deferral mismatch: {held} vs {resumed}"
                code = entry["exit"] = 1
        if not code and name.endswith("-endurance"):
            try:
                audit_soak(Path(entry["directory"]), args.minutes, max(args.players))
            except (KeyError, ValueError, OSError) as exc:
                code = entry["exit"] = 1
                entry["audit_error"] = str(exc)
                print(exc)
        results.append(entry)
        (reports / "results.json").write_text(json.dumps(results, indent=2))
        print(name, "FAIL" if code else "PASS", log, flush=True)
        return entry

    if not args.no_build:
        for project in ("Rooms", "Tests/RoomTests"):
            output = ["-o", str(test_bin)] if args.test_bin and project=="Tests/RoomTests" else []
            if run("build-" + Path(project).name, ["dotnet", "build", project, "-c", "Release", "--no-restore"] + output)["exit"]:
                return 1
    if "offline" in args.cases:
        for name in ("rta_animation_wrap", "rta_native_battle", "rta_authority_heroes", "rta_authority_world", "rta_authority_combat",
                     "rta_authority_scripts", "rta_authority_lifecycle",
                     "rta_save_privacy", "rta_library_test"):
            run(name, [sys.executable, "-B", f"engine/tests/{name}.py"])
        run("launcher", dll + ["--launcher-modes"])
    for campaign in (("rta", "con") if args.campaign == "both" else (args.campaign,)):
        con = ["--native-con"] if campaign == "con" else []
        if "solo" in args.cases:
            for region, flags in (("us", []), ("eu", ["--eu-host", "--eu-guest", "--con-eu"])):
                run(f"{campaign}-1-solo-{region}", dll + ["--game", "--launcher-defaults", "--profile",
                    "--small-party-stress", "--host-only", "--keep-artifacts"] + con + flags)
        for n in sorted(set(args.players)):
            prefix = f"{campaign}-{n}-"
            size = f"--native-count={n}"
            if "network" in args.cases:
                regions = {"mixed": ["--mixed"]}
                if args.all_regions:
                    regions.update(us=[], eu=["--eu"])
                for region, switches in regions.items():
                    full = args.full_timeout or (n == 8 and region == "mixed")
                    run(prefix+"network-"+region, dll + ["--network-stress", "--adjustable", size] + switches + con +
                        (["--network-full-timeout"] if full else []))
            game = dll + ["--game", "--launcher-defaults", "--profile", "--mixed", "--keep-artifacts"] + con
            if "options-menu" in args.cases:
                seats = (["--small-party-stress"] + {2:["--party-pair"], 3:["--party-trio"], 4:[]}[n]
                         if n <= 4 else ["--native-distinct", size])
                run(prefix+"options-menu", game + seats + ["--all-menus"], RTA_TEST_OPTIONS_MENU="1")
            if n <= 4:
                small = game + ["--small-party-stress"] + {2:["--party-pair"], 3:["--party-trio"], 4:[]}[n]
                if "all-menus" in args.cases:
                    run(prefix+"all-menus", small + ["--all-menus"])
                if n == 2 and "level-menu" in args.cases:
                    run(prefix+"level-menu", small + ["--all-menus"], RTA_TEST_LEVEL_MENU="1")
                if "parity" in args.cases:
                    run(prefix+"parity", small + ["--all-menus", "--authority-drift"],
                        RTA_TEST_RECONNECT="1", RTA_COMMAND_FAULT="1", RTA_DISC_SKILLS="1")
                if "defer" in args.cases:
                    run(prefix+"defer", small, RTA_COMMAND_FAULT="1", RTA_DISC_SKILLS="1")
                if "survivor-save" in args.cases:
                    flags = {2:["--party-trio", "--last-guest"], 3:["--party-trio"], 4:[]}[n]
                    run(prefix+"survivor-save", game + ["--small-party-stress", "--crash-guest", "--small-save-replay"] + flags)
                if "regression" in args.cases:
                    run(prefix+"regression", small)
                if "authority" in args.cases:
                    run(prefix+"authority", small + ["--authority-drift"], RTA_TEST_RECONNECT="1")
                if "isolate" in args.cases:
                    flags = {2:["--party-trio", "--last-guest"], 3:["--party-trio"], 4:[]}[n]
                    run(prefix+"isolate", game + ["--small-party-stress", "--desync-guest"] + flags)
                if "disconnect" in args.cases:
                    flags = {2:["--party-trio", "--last-guest"], 3:["--party-trio"], 4:[]}[n]
                    run(prefix+"guest-crash", game + ["--small-party-stress", "--crash-guest"] + flags)
                continue
            game += ["--native-distinct", size]
            if "parity" in args.cases:
                run(prefix+"parity", game + ["--all-menus", "--authority-drift"],
                    RTA_TEST_RECONNECT="1", RTA_COMMAND_FAULT="1")
            if "all-menus" in args.cases:
                run(prefix+"all-menus", game + ["--all-menus"])
            if "defer" in args.cases:
                run(prefix+"defer", game + ["--native-interaction-replay", "--mixed-classes"], RTA_COMMAND_FAULT="1")
            if "authority" in args.cases:
                duel = campaign == "rta"
                run(prefix+"authority", game + ["--authority-drift"] +
                    (["--five-duel", "--revive-p5"] if duel else ["--mixed-classes"]),
                    RTA_DISC_TRAVEL="1" if duel else "0", RTA_TEST_RECONNECT="1")
            if "roster" in args.cases and n == 8:
                run(prefix+"roster", game + ["--varied-roster"])
            if "revive" in args.cases and campaign == "rta":
                run(prefix+"revive", game + ["--five-duel", "--revive-p5"], RTA_DISC_TRAVEL="1")
            if "menus" in args.cases:
                run(prefix+"menus", game + ["--native-menu-replay"])
            game += ["--mixed-classes"]
            if "recovery" in args.cases:
                run(prefix+"recovery", game + ["--native-interaction-replay", "--native-wipe-replay",
                    "--authority-drift"], RTA_TEST_RECONNECT="1", RTA_COMMAND_FAULT="1")
            if "survivor-save" in args.cases:
                seat = [f"--crash-seat={args.crash_seat}"] if args.crash_seat else []
                run(prefix+"survivor-save", game + ["--native-save-replay", "--crash-guest"] + seat)
            if "loot" in args.cases:
                run(prefix+"loot", game + ["--native-loot-replay"])
            if campaign == "rta":
                for case in ("dialogue", "gate", "shop"):
                    if case in args.cases:
                        run(prefix+case, game + [f"--native-{case}-replay"],
                            RTA_DISC_TRAVEL="1" if case=="gate" else "0")
            if "isolate" in args.cases:
                seat = [f"--crash-seat={args.crash_seat}"] if args.crash_seat else []
                run(prefix+"isolate", game + ["--desync-guest"] + seat)
            if "disconnect" in args.cases:
                seat = [f"--crash-seat={args.crash_seat}"] if args.crash_seat else []
                run(prefix+"guest-crash", game + ["--crash-guest"] + seat)
            if "interaction" in args.cases:
                run(prefix+"interaction", game + ["--native-interaction-replay"])
            if "wipe" in args.cases:
                run(prefix+"wipe", game + ["--native-wipe-replay"])
            if "save" in args.cases:
                saved = run(prefix+"save", game + ["--native-save-replay"])
                if saved["exit"] == 0:
                    library = Path(saved["directory"]) / "peer0/Universal"
                    run(prefix+"reload", [x for x in game if x != "--mixed-classes"] + ["--world-picker"],
                        RTA_TEST_WORLD_LIBRARY=str(library))
            if "endurance" in args.cases and n == max(args.players):
                run(prefix+"endurance", game + [f"--soak-minutes={args.minutes}"])
    if not any(not r["name"].startswith("build-") for r in results):
        parser.error("No selected case applies to the requested party sizes")
    return int(any(r["exit"] for r in results))


if __name__ == "__main__":
    sys.exit(main())
