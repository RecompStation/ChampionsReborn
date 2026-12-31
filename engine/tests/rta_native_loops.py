"""Offline RTA party investigation. No writes to the game, saves, or RAM files.

Read the two local explore_ram.bin images. Replay just the original enemy
credit search in a sparse test mapping and check surrounding loop contracts.
The extra addresses in this mapping are NOT allocations in the live game.
"""
import argparse
from pathlib import Path
import struct


def require(ok, message):
    if not ok:
        raise ValueError(message)


def credit(word, pc, party, count, actor, relocate):
    """Run from the credit reference load until the result test, including delay slots."""
    base = 0x10000000 if relocate else party
    ref, enemy = 0x20000000, 0x30000000
    memory = {party-16: count, enemy+740: ref if actor else 0, ref+12: actor}
    # The relocated test changes the materialized party pointer only.
    # count remains at its ordinary address. Null and unknown are controls.
    for slot in range(8 if relocate else 4):
        memory[base+slot*0x4c30+0x43d8] = 0x40000000+slot*0x600
    start = pc
    regs = [0]*32
    regs[18], regs[19] = enemy, 0xffffffff
    pending = None
    for _ in range(100):
        if pc == start+0x80:
            return regs[19] if regs[19] != 0xffffffff else None
        code = word(pc)
        op, s, t, d = code >> 26, code >> 21 & 31, code >> 16 & 31, code >> 11 & 31
        fn, imm = code & 63, ((code+0x8000) & 0xffff)-0x8000
        x, y = regs[s], regs[t]
        target = None
        if op == 35:
            regs[t] = memory[x+imm]
        elif op == 17 and pc in (start+4, start+8):
            pass  # FP state is not an input to the pointer search.
        elif op == 15:
            regs[t] = imm << 16
        elif op == 9:
            regs[t] = (x+imm) & 0xffffffff
            if pc == start+0x18:
                require(regs[t] == party, "Unexpected native roster")
                regs[t] = base
        elif op == 13:
            regs[t] = x | (code & 0xffff)
        elif op == 10:
            regs[t] = int(x < imm)  # positive count
        elif op in (4, 5):
            if (x == y) == (op == 4):
                target = pc+4+4*imm
        elif op == 0 and fn in (33, 45):
            regs[d] = x+y
        elif op == 0 and fn == 38:
            regs[d] = x ^ y
        elif op == 0 and fn == 10:
            if y == 0:
                regs[d] = x
        elif op == 0 and fn == 42:
            regs[d] = int(x < y)
        else:
            raise ValueError(f"Unexpected instruction at {pc:#x}")
        regs[0] = 0
        pc, pending = pending if pending is not None else pc+4, target
    raise ValueError("Credit scan did not terminate")


def check(path, eu):
    with path.open("rb") as image:
        def word(pc):
            image.seek(pc)
            return struct.unpack("<I", image.read(4))[0]

        party = 0x4da3f0 if eu else 0x4d8af0
        shift = 0x10 if eu else 0
        ai = 0x18 if eu else 0
        hp = 0x1a5b8c if eu else 0x1a525c
        xp = 0x1d3e84 if eu else 0x1d3150
        pad = 0x174f9c if eu else 0x174cb8
        mirror = 0x4041d0 if eu else 0x4028d0
        config = 0x404330 if eu else 0x402a30
        # Check actual EE instructions, not just constants from the C++ adapter.
        for pc, opcode in {
            0x10de50+ai: 0x8c8203c8, 0x10de88+ai: 0x8ca203c8,
            0x10de64+ai: 0x80e70000 | ((party+0x4c24) & 0xffff),
            0x10de98+ai: 0x81080000 | ((party+0x4c24) & 0xffff),
            hp: 0x8fc203c8, hp+4: 0x24034c30, hp+32: 0xc6e000ac,
            xp+4: 0x24024c30, xp+60: 0x8e02005c,
            0x116750+shift: 0x46140841, 0x116754+shift: 0x46140000,
            0x139f54+shift: 0x27c20010, 0x139f7c+shift: 0x29030004,
            0x13ac40+shift: 0x27c20020, 0x13ac9c+shift: 0xa42235c0 if eu else 0xa4220bc0,
            0x13ad6c+shift: 0x8c8240c4 if eu else 0x8c8227c4, 0x13ad84+shift: 0x1440fc98,
            0x13afc4+shift: 0x254743d8, 0x13afd4+shift: 0x24e74c30,
            0x1347f0+shift: 0x28c20004, 0x13ad70+shift: 0x24c60058,
            0x13ad74+shift: 0x24e744e0, 0x13b13c+shift: 0x24030003,
            0x13b180+shift: 0x27ca0010, 0x13b1ac+shift: 0x28e30004,
            0x13b1c0+shift: 0x24c60058, pad: 0x2a420004, pad+8: 0x26310058,
        }.items():
            require(word(pc) == opcode, f"Review changed instruction at {pc:#x}")
        for pc in (0x13b140+shift, 0x13b184+shift, pad-0xdc):
            require(word(pc) & 0xffff == mirror & 0xffff, f"Unexpected pad mirror at {pc:#x}")
        require(mirror+4*88 == config, "Review pad collision")
        for count in (1, 4, 5, 8):
            for slot in range(-1, 9):
                owner = 0x40000000+slot*0x600 if slot >= 0 else 0
                result = credit(word, 0x111ea8+ai, party, count, owner, count > 4)
                require(result == (slot if 0 <= slot < count else None),
                        f"Credit mismatch {count=} {slot=} {result=}")
            marker = (((1 << count)-1) << 4) | (count-1)
            require((marker <= 255) == (count <= 4), "BD3F mask width changed")
        print(f"{path.parent.name}: credit 1/4 native and 5/8 relocated passed in scratch. "
              f"P5 mirror aliases config {config:#x}. BD3F presence exceeds four bits.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--games", type=Path, default=Path(__file__).resolve().parents[1]/"games")
    args = parser.parse_args()
    for name in ("rta", "rta-eu-101"):
        check(args.games/name/"explore_ram.bin", name != "rta")
