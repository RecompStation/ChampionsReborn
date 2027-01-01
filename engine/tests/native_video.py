"""Exercise the bundled decoder and SDL clock without a display or save data."""
from pathlib import Path
import os
import re
import subprocess
import sys
import time

ENGINE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ENGINE / "scripts"))
import rta_profile


def check(iso):
    profile = rta_profile.identify(iso)
    runner = ENGINE / "build" / ("native-" + profile["game"]) / ("ps2run.exe" if os.name == "nt" else "ps2run")
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", SDL_RENDER_DRIVER="software")
    def run(option):
        output = subprocess.run([runner, option, iso.resolve()], env=env, cwd=ENGINE, timeout=60,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if output.returncode:
            raise RuntimeError((output.returncode, output.stdout[-1000:]))
        return output.stdout
    log = run("--check-disc-movie")
    if profile["game"] in ("rta", "rta-eu-101"):
        assert b"[video] 640x448 30000/1001 frames=350 " in log, log[-500:]
        assert b"stereo=654472" in log, log[-500:]
    start = time.monotonic()
    playback = run("--play-disc-movie")
    elapsed = time.monotonic() - start
    assert elapsed >= (13.5 if b"stereo=654472" in log else 11.6), elapsed
    def verify_clock(output, device):
        match = re.search(rb"\[media\] presented=(\d+) dropped=(\d+) audio=(\d+) device=(\d+)", output)
        assert match, output[-500:]
        shown, dropped, cursor, opened = map(int, match.groups())
        assert shown > 0 and shown + dropped == 350 and opened == device, match.groups()
        assert cursor == (654472 if device else 0), match.groups()
        print(profile["id"], "device", device, "presented", shown, "dropped", dropped, "audio", cursor, flush=True)
    if profile["game"] in ("rta", "rta-eu-101"):
        verify_clock(playback, 1)
        env["SDL_AUDIODRIVER"] = "unavailable-test-device"
        verify_clock(run("--play-disc-movie"), 0)
    print(profile["id"], log.split(b"[video]")[-1].strip(), round(elapsed, 2), flush=True)


def scripted(iso):
    """Compare the original US logo with Native using disposable progress."""
    import shutil
    import tempfile
    game = rta_profile.identify(iso)["game"]
    runner = ENGINE / "build" / ("native-" + game) / ("ps2run.exe" if os.name == "nt" else "ps2run")
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        def capture(name, presses=()):
            folder = base / name
            folder.mkdir()
            if name != "seed":
                shutil.copytree(base / "seed" / "progress", folder / "progress")
            env = dict(os.environ, RTA_SAVES=str(folder / "progress"), RTA_ENGINE_STATS="1",
                       RTA_VISUAL="65552", RTA_FRAME_AUDIT="1",
                       CHAMPIONS_DEV_ORIGINAL="0" if name.startswith("native") else "1",
                       PS2_AUDIO_DUMP=str(folder / "audio.wav"))
            args = [runner, "--disc", iso.resolve(), "--game-dir", "games/" + game,
                    "--memcard", folder / "card.ps2", "--no-record", "--frames-dir", folder,
                    "--frames", "1500" if name == "seed" else "1250",
                    "--frame-every", "1500" if name == "seed" else "25"]
            for press in presses:
                args.extend(["--press", press])
            return subprocess.check_output(args, env=env, cwd=ENGINE, stderr=subprocess.STDOUT, timeout=300)

        capture("seed", ["300:start"] + [f"{i}:cross" for i in range(600, 1500, 100)])
        assert (base / "seed/progress/current").exists()
        for presses in ([(), ("800:start:8",)] if game == "rta" else [()]):
            suffix = "-skip" if presses else ""
            ref = capture("reference" + suffix, presses)
            log = capture("native" + suffix, presses)
            a, b = base / ("reference" + suffix), base / ("native" + suffix)
            # EU has no movie handoff. Check that the two runs actually
            # selected different scene paths even for the static logo.
            assert b"[frame-audit]" in log and b"[frame-audit]" not in ref
            sound = (a / "audio.wav").read_bytes()
            assert len(sound) > 44 and sound == (b / "audio.wav").read_bytes()
            switches = re.findall(rb"\[scripted-video\] source=ipu active=(\d) serial=(\d+)", log)
            if game == "rta-eu-101":
                assert not switches and all(b"out 0 qwords" in s for s in (ref, log))
                print(game, "static logo route, equal PCM")
                continue
            assert [v for v, _ in switches] == [b"1", b"0"], switches
            start, end = [int(n) for _, n in switches]
            counts = [re.search(rb"\[ipu\].*?out (\d+) qwords", s) for s in (ref, log)]
            assert all(counts) and int(counts[0][1]) > 0 and counts[0][1] == counts[1][1]
            pictures = set()
            for path in a.glob("frame_*.ppm"):
                if start < int(path.stem[6:]) < end:
                    pixels = path.read_bytes()
                    assert pixels == (b / path.name).read_bytes(), path.name
                    if len(set(pixels[64:])) > 8:
                        pictures.add(hash(pixels))
            assert len(pictures) >= 4
            print(game, suffix, start, end, len(pictures), "distinct pictures, equal PCM")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("Supply at least one supported disc path")
    live = sys.argv[1] == "--scripted"
    names = sys.argv[2:] if live else sys.argv[1:]
    if not names:
        raise SystemExit("Supply a supported disc path")
    for name in names:
        (scripted if live else check)(Path(name))
