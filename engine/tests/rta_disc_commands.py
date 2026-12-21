"""Read-only Phase 3 audit. Run after setup with the locally extracted discs."""
from hashlib import sha256
import json
from pathlib import Path
import struct

engine = Path(__file__).resolve().parents[1]


def inspect(profile):
    path = engine / "games" / profile["game"] / "disc" / profile["boot"]
    if not path.exists():
        print("Missing local disc", profile["id"])
        return False
    data = path.read_bytes()
    assert sha256(data).hexdigest() == profile["elfSha256"].lower()
    text = data.lower()
    assert b"menu_net_importplayer" in text and b"menu_loadsavedgame" in text
    # Missing literal keys do not exclude dynamically assembled names.
    for key in (b"menu_net_importgame", b"menu_net_newgame", b"menu_trade"):
        print(profile["id"], key.decode(), "literal present", key in text)

    ph = struct.unpack_from("<I", data, 28)[0]
    size, count = struct.unpack_from("<HH", data, 42)
    headers = [struct.unpack_from("<8I", data, ph + size * i) for i in range(count)]
    segments = [h for h in headers if h[0] == 1]
    _, offset, base, _, length, _, _, _ = next(h for h in segments if h[6] & 1)

    def word(pc):
        for _, start, addr, _, span, *_ in segments:
            if addr <= pc <= addr + span - 4:
                return struct.unpack_from("<I", data, start + pc - addr)[0]
        raise ValueError(hex(pc))

    # The menu projects labels over native records. Verify the router's
    # offsets and the solo versus party restrictions on both discs.
    def menu(address, names):
        for i, name in enumerate(names):
            key = word(address + 16*i)
            expected = ("menu_" + name).encode() + b"\0"
            assert all(word(key+j) & 255 == c for j, c in enumerate(expected)), name
        assert word(address + len(names)*16) == 0

    addr = {k: int(v, 16) for k, v in profile["addresses"].items() if k in
            ("title", "gameType", "difficulty", "nextMenu")}
    assert addr["title"] + 7*16 == addr["gameType"]
    menu(addr["title"], ["startnewgame", "loadsavedgame", "options", "credits"])
    menu(addr["gameType"], ["normalgame", "netgame"])
    menu(addr["difficulty"]+3*16, ["oneplayer", "twoplayer", "threeplayer", "fourplayer"])
    menu(addr["nextMenu"], ["playmissions", "arena_coop", "arena_vs"])
    menu(addr["nextMenu"]+4*16, ["playmissions", "arena"])
    # Campaign keeps these model IDs and borrows the class byte during allocation.
    templates = int(profile["addresses"]["templates"], 16)
    stats = int(profile["addresses"]["baseStats"], 16)
    pairs = [0x60b, 0x50a, 0, 1, 0x302, 0x303, 0x104, 0x105, 0x406, 0x407, 0x208, 0x209]
    assert [word(templates + i*620 + 16) & 0xffff for i in range(1, 13)] == pairs
    assert [[word(stats + j*16 + i*4) for i in range(4)] for j in range(7)] == [
        [35, 20, 25, 35], [26, 36, 27, 26], [28, 30, 27, 30], [28, 25, 35, 27],
        [23, 39, 25, 28], [32, 22, 31, 30], [26, 37, 24, 28]]
    create = int(profile["hooks"]["sandboxCreate"], 16)
    assert word(create-4) == 0xac620000  # sw v0,0(v1) stores the default class
    assert word(create) == 0x3c020042
    assert word(int(profile["hooks"]["sandboxLook"], 16)-40) == 0xa0620025
    hooks = {k: int(v,16) for k,v in profile["hooks"].items()}
    # Native stat writes, healing operands, resistance accumulator and crit roll.
    assert word(hooks["sandboxMaxima"]-4) == 0xe60100b0
    assert word(hooks["sandboxRegen"]+16) == 0x46140000
    assert word(hooks["sandboxHeal"]+24) == 0x46040000
    assert word(hooks["sandboxResist"]) == 0x8e6843d8
    assert word(hooks["sandboxAttack"]+4) == 0x46160034
    assert word(hooks["sandboxTraits"]+48) == 0x27a60010
    # The lobby must use the same menu-space centering as the character sheet.
    assert int(profile["addresses"]["centerText"], 16) == hooks["centerText"]
    # Draw the passive after the native centered level and class line.
    assert word(hooks["passiveSheet"]-8) == 0x0c000000 | (hooks["centerText"] >> 2)
    assert word(hooks["passiveSheet"]-4) == 0x2692008f
    # The queued browser seek is relative to the 14-byte slot prefix.
    assert word(hooks["summaryRead"]-4) == 0x24a50062
    assert word(hooks["summaryRead"]+8) == 0x24060004
    assert word(hooks["summaryRace"]) == 0x8e020000
    assert word(hooks["summaryRace"]+16) & 0xffff == int(profile["addresses"]["summaryRows"],16) & 0xffff
    # Slot, stance and native animation pointer used by the Slam call.
    ret = hooks["slamReturn"]
    assert word(ret-8) == 0x0c000000 | (hooks["playMotion"] >> 2)
    assert word(ret-4) == 0x8c450064
    assert word(ret-36) & 0xffff == 0x4a86
    assert int(profile["addresses"]["playerRecords"],16) == int(profile["addresses"]["count"],16)+16
    if profile["id"] != "usa-2.00":
        return False

    calls = {}
    for pc in range(base, base + length, 4):
        op = struct.unpack_from("<I", data, offset + pc - base)[0]
        if op >> 26 == 3:
            calls.setdefault((op & 0x3ffffff) << 2, []).append(pc)

    assert len(calls[0x13db38]) == 43
    for name, target, sites in (
        ("player exit", 0x1de16c, [0x134288, 0x13dedc]),
        ("disconnect", 0x1de1e0, [0x1dbe14]),
        ("check request", 0x1de430, [0x1e3eb4]),
        ("check reply", 0x1de46c, [0x1e3e78]),
        ("online travel", 0x1d9250, [0x18dd5c]),
        ("offline gateway", 0x1de598, [0x18dd70]),
        ("inventory removal", 0x1c59d0, [0x1ba050, 0x1ba430, 0x1ceb1c, 0x1d0fbc]),
        ("inventory type 10", 0x1c55e0, []),
        ("load browser", 0x2176e0, [0x18d9a4, 0x1e166c, 0x1e1fac, 0x219a3c]),
    ):
        actual = calls.get(target, [])
        print(name, "direct callers", *map(hex, actual))
        assert actual == sites, name

    for case, handler in {4: 0x1d8e40, 6: 0x1d8f5c, 9: 0x1d908c,
                          10: 0x1d90a4, 11: 0x1d920c}.items():
        assert word(0x53c350 + 4 * case) == handler
    assert word(0x537cc0) == 0x1bfde8 and word(0x537cc0 + 40) == 0x1bff78
    # Camera heading, view flag and confirmed predictor copies.
    # Validate both branches of the camera mode test, the confirmed
    # local codec and the initializer for all four controller histories.
    assert 0x13e6bc in calls[0x13d760]
    for start, end, expected in (
        (0x1397a0, 0x139d9c, 0x3897aa86),
        (0x1375e0, 0x1376a4, 0x3c2bd268),
        (0x135408, 0x135424, 0x8fad4b72),
        (0x137464, 0x1375a4, 0xe678207b),
        (0x1ec300, 0x1ec35c, 0x85d283ec),
        (0x1be0fc, 0x1be19c, 0x8ac20641),
        (0x1bfa74, 0x1bfabc, 0x0e16bf31),
        (0x1e2244, 0x1e2260, 0xa4dcc6d6),
        (0x1e3e4c, 0x1e3ec0, 0x0216d6f3),
        (0x1ec5d8, 0x1ec65c, 0x5f3ca0e3),
        (0x1d90a4, 0x1d91dc, 0x80243d8e),
        (0x1c55e0, 0x1c5624, 0x82aade43),
        (0x1bff78, 0x1bffb4, 0x223c6bf4),
        (0x31da74, 0x31db4c, 0xadbf49a4),
        (0x31d82c, 0x31d9bc, 0x6bf970c0),
        (0x13346c, 0x1334a0, 0x4428ee72),
        (0x13a040, 0x13ac64, 0x5fdb744f),
        (0x13d760, 0x13da90, 0xb555fe0d),
    ):
        fingerprint = 2166136261
        for pc in range(start, end, 4):
            fingerprint = ((fingerprint ^ word(pc)) * 16777619) & 0xffffffff
        assert fingerprint == expected
    assert 0x134e28 in calls[0x1be0d0] and 0x137398 in calls[0x1bfa38]
    assert 0x137554 in calls[0x1ec300] and 0x1e3e58 in calls[0x1ec5d8]
    assert 0x1d91d4 in calls[0x13de68] and 0x1bffac in calls[0x1b9cb8]
    assert 0x31da58 in calls[0x13da98] and word(0x31da5c) == 0x2484d82c
    assert 0x31db18 in calls[0x13db38] and word(0x31de70) == 0x2c42007a
    assert word(0x137ed8) == 0x27d313a0
    assert word(0x137d64) == 0x27bdeb40 and word(0x138450) == 0xa66a0040
    assert 0x1745a0 in calls[0x174ce0] and 0x1745b4 in calls[0x174ce0]
    assert 0x13decc in calls[0x13d668] and 0x1e3ea4 in calls[0x13d668]
    assert 0x1e3e78 in calls[0x1de46c] and 0x1e3eb4 in calls[0x1de430]
    # Command 12 uses the selected owner, which defaults to seat zero.
    assert word(0x232040) == 0xa0867148 and word(0x1e6208) == 0xa0407148
    assert word(0x141810) == word(0x141c54) == 0x90507148
    assert 0x14183c in calls[0x1de5ec] and 0x141c80 in calls[0x1de5ec]
    assert word(0x1d9224) == 0xac627140
    assert 0x133464 in calls[0x207450] and word(0x207454) == 0x84820068
    assert word(0x133480) == 0xafc313e8 and word(0x133494) == 0x34620001
    assert word(0x13b344) == 0x2464f798 and word(0x13b3f4) == 0x2465f7e8
    # The local-player branch controls the two additional HUD bars.
    assert 0x1d9d60 in calls[0x13e150] and word(0x1d9d90) == 0xafa20210
    assert word(0x1da1e4) == 0x8fa20210 and word(0x1da2c0) == 0x8fa20210
    # Original keyboard input prompt and exit countdown.
    assert word(0x31d650) == 0x2403003e and word(0x31d510) == 0x2404007c
    assert word(0x18d108) == 0x2402001e and word(0x18d110) == 0xa4626948
    assert 0x1d8ff4 in calls[0x13de68] and word(0x1dbe80) == 0xac62b508
    # NetLaunch uses the hub selector for Play Missions, then overrides
    # that destination for Arena. Scramble forces a single player.
    assert 0x137554 in calls[0x1ec300] and 0x13757c in calls[0x304bc8]
    assert 0x137504 in calls[0x1ec830] and 0x1e204c in calls[0x1ec830]
    assert word(0x1e198c) == 0x24020001 and word(0x1e1990) == 0xac628ae0
    assert [word(0x4f6c28 + 16 * i) for i in range(3)] == [0x53cac0, 0x53cad8, 0x53cae8]
    assert word(0x503798) == 0x551c60 and word(0x5037dc) == 0x551c60
    assert 0x1dbe6c in calls[0x1378e0] and word(0x1dbe74) == 0xa2200000
    # Both menus test the online byte. Pause Load branches to row flag 5.
    assert word(0x18dd4c) == 0x80422791 and word(0x18dd50) == 0x10400006
    assert word(0x18d33c) == 0x80422791 and word(0x18d340) == 0x14400042
    assert word(0x18d44c) == 0x24030005 and word(0x18d458) == 0xac430004
    assert word(0x4f6b98) == 0x53ca68 and word(0x4f6c28) == 0x53cac0
    return True


if __name__ == "__main__":
    results = [inspect(p) for p in json.loads((engine / "profiles.json").read_text())]
    if not any(results):
        raise SystemExit("USA v2.00 is required for the command audit")
