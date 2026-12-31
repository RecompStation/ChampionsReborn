"""Offline US 2.00 combat check using the development launcher's disposable hub."""
import os
from pathlib import Path
import struct
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]
RAM = 1476  # PS2STATE v12 EE memory offset


def check():
    hub = ENGINE / "build/fifth-boot/hub.state"
    runner = ENGINE / "build/native-rta/ps2run.exe"
    data = bytearray(hub.read_bytes())
    if data[:12] != b"PS2STATE\x0c\0\0\0" or data[RAM+0x41b6d0:RAM+0x41b6d4] != b"\0ub\0":
        raise ValueError("Expected a v12 RTA USA hub from the 5-player test")
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as work:
        root = Path(work)
        env = {k:v for k,v in os.environ.items() if not k.startswith(("RTA_", "PS2_"))}
        env.update(RTA_READONLY="1", RTA_SAVES=work, PS2_NO_LOG_COPY="1",
                   RTA_FIFTH_PROTOTYPE="1", RTA_VISUAL="65552", RTA_FIFTH_TRACE="1")
        state = root / "test.state"
        args = [runner, "--disc", "games/rta/disc.iso", "--game-dir", "games/rta",
                "--quick-dir", root, "--memcard", root / "test.ps2", "--no-record",
                "--load-state", state]
        # Request ordinary level travel, then move only the disposable party
        # within reach of a spawn. Leave enemy stats, AI and timing untouched.
        data[RAM+0x41b6d0:RAM+0x41b6d7] = b"blood1\0"
        state.write_bytes(data)
        battle = root / "battle.state"
        subprocess.run(args + ["--frames", "24001", "--save-state", f"24000:{battle}"],
                       cwd=ENGINE, env=env, check=True, timeout=180, capture_output=True)
        data = bytearray(battle.read_bytes())
        for seat in range(4):
            actor, = struct.unpack_from("<I", data, RAM+0x4d8af0+seat*0x4c30+0x43d8)
            if actor != 0x6c88c0+seat*3000:
                raise ValueError("Unexpected fixture party")
            at = RAM+actor+16
            x, y = struct.unpack_from("<ff", data, at)
            struct.pack_into("<ff", data, at, x-660, y+207)
        state.write_bytes(data)
        env["RTA_FIFTH_SCRIPT"] = "duel"
        result = subprocess.run(args + ["--press", "24030:start", "--press", "24150:cross",
                                "--frames", "24910"], cwd=ENGINE, env=env, check=True,
                                timeout=180, capture_output=True)
        log = result.stderr.decode(errors="replace")
        for line in log.splitlines():
            if line.startswith("[fifth-combat]"):
                print(line)
        for event in ("target5=1", "hit P5 damage=", "P5 hit enemy=", "damage=13.0 remaining="):
            if event not in log:
                raise AssertionError("Missing combat event " + event)


if __name__ == "__main__":
    check()
