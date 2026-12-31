"""Replay RTA's lobby item rebinding and actor-link instructions off-line.

Only reads generated explore_ram.bin files. The fixed PC substitutions here
are local to this scratch interpreter. There is no guest RAM reservation.
See engine/docs/native-init.md for coverage, omitted routines and addresses.
"""
import argparse
from pathlib import Path
import struct


# Profile, stock party, card fixup, item pass, item decoder, actor constructor,
# dynamic spawn calls, regular level spawn, post-bind setup, party update.
EDITIONS = (
    ("rta", 0x4D8AF0, 0x216EA8, 0x1BE1D8, 0x107EC0, 0x1A1D28,
     (0x1BD154, 0x1BD1B8, 0x30604C), 0x321414, 0x1B2470, 0x1B6458),
    ("rta-eu-101", 0x4DA3F0, 0x217AD8, 0x1BEEF8, 0x107EE8, 0x1A2680,
     (0x1BDE74, 0x1BDED8, 0x3071BC), 0x322684, 0x1B31B8, 0x1B7180),
)
STRIDE = 0x4C30
SHADOW = 0x10000000
STACK = 0x20000000
MASK = 0xFFFFFFFF


def check(test, reason):
    if not test:
        raise ValueError(reason)


def signed(value):
    return (value ^ 0x80000000) - 0x80000000


def probe(games, profile, party, fix, items, decoder, ctor, respawns, spawn, setup, update):
    code = (games / profile / "explore_ram.bin").read_bytes()

    def word(pc):
        return struct.unpack_from("<I", code, pc)[0]

    def call(pc, target):
        check(word(pc) == (0x0C000000 | (target >> 2)), f"{profile} changed call at {pc:#x}")

    for pc in (*respawns, spawn):
        call(pc, ctor)
    call(ctor + 0x610, setup)
    call(ctor + 0x730, update)
    call(fix + 0x6C, decoder)
    check(word(spawn - 0x18) == 0x24040590, "actor size changed")
    check(word(ctor + 0x4D8) == 0xAEB703C8, "actor seat store changed")
    check(word(ctor + 0x4F4) == 0xAC5543D8, "actor link changed")

    # The production binary is unchanged. Redirect the high part of the
    # party base only at identified address-building instructions.
    redirects = {fix + 0x24, items + 0x3C, items + 0x68, setup + 0x0C}
    redirects.update(ctor + offset for offset in (0x68, 0x2B0, 0x370, 0x430, 0x738, 0x778))
    for pc in redirects:
        check(word(pc) >> 26 == 15 and word(pc) & 65535 == 0x4E, f"unexpected LUI at {pc:#x}")
    memory = {}
    decoded = []

    def run(start, args, stop=None):
        # The test paths have no overlapping access of different widths.
        # Each stack save and item flag occupies one dictionary entry.
        regs = [0] * 32
        regs[29] = STACK
        for index, value in args.items():
            regs[index] = value
        pc, following = start, start + 4
        for _ in range(10000):
            if pc == stop or not pc:
                return regs
            if pc == decoder:
                # Catalog deserialization belongs to the disc asset layer.
                decoded.append(regs[4])
                pc = regs[31]
                following = pc + 4
                continue
            op = word(pc)
            kind, fn = op >> 26, op & 63
            s, t, d = (op >> 21) & 31, (op >> 16) & 31, (op >> 11) & 31
            imm = (op & 65535) - (65536 if op & 32768 else 0)
            dest = following + 4
            a, b = regs[s], regs[t]
            addr = (a + imm) & MASK
            if kind == 0:
                if fn == 8:
                    dest = a
                elif fn in (0, 56):
                    regs[d] = b << ((op >> 6) & 31)
                elif fn in (33, 45):
                    regs[d] = (a + b) & MASK
                elif fn == 24:
                    regs[d] = (a * b) & MASK
                elif fn == 42:
                    regs[d] = int(signed(a) < signed(b))
                elif fn == 36:
                    regs[d] = a & b
                else:
                    raise ValueError(f"unknown function {op:#x} at {pc:#x}")
            elif kind == 15:
                regs[t] = (imm << 16) + (SHADOW if pc in redirects else 0)
            elif kind == 9:
                regs[t] = addr
            elif kind == 10:
                regs[t] = int(signed(a) < imm)
            elif kind == 13:
                regs[t] = a | (op & 65535)
            elif kind in (32, 35, 55):
                regs[t] = memory[addr]
            elif kind in (40, 43, 63):
                check(row <= addr < row + STRIDE or STACK - 0x100 <= addr < STACK or addr == actor + 968,
                      f"unexpected store to {addr:#x} at {pc:#x}")
                memory[addr] = b
            elif kind == 3:
                regs[31] = pc + 8
                dest = stop if stop == pc + 8 else (op & 0x3FFFFFF) << 2
            elif kind in (1, 4, 5, 6, 21):
                check(kind != 1 or t == 1, f"unknown branch at {pc:#x}")
                if {1: signed(a) >= 0, 4: a == b, 5: a != b, 6: signed(a) <= 0, 21: a != b}[kind]:
                    dest = pc + 4 + 4 * imm
                elif kind == 21:
                    following += 4
                    dest += 4
            else:
                raise ValueError(f"unknown instruction {op:#x} at {pc:#x}")
            regs[0] = 0
            pc, following = following, dest
        raise ValueError(f"execution budget exceeded at {pc:#x}")

    # Two synthetic items per bag. Use occupied and empty equipment slots.
    # The names/flags triggering item removal are intentionally absent.
    for seat in range(8):
        row = SHADOW + party + STRIDE * seat
        actor = 0x30000000 + seat * 0x590
        memory[row + 0x43D8] = MASK
        decoded.clear()
        expected = {}
        for bag in range(3):
            memory[row + 0x1330 + bag * 0x1208] = 2
            for item in range(2):
                at = row + 0x130 + bag * 0x1208 + item * 72
                memory[at + 8] = 0
                expected[1000 * bag + item] = at
        slots = list(expected) + [MASK] * 14
        for i, key in enumerate(slots):
            memory[row + 0x43F0 + i * 4] = key
        run(fix, {4: seat})
        check(decoded == list(expected.values()), "item traversal crossed records")
        check(memory[row + 0x43D8] == 0, "previous actor was retained")
        for i, key in enumerate(slots):
            check(memory[row + 0x43F0 + i * 4] == expected.get(key, 0), "wrong item pointer")
        run(items, {4: seat})
        # The three model lookups use distinct base loads. Earlier reads
        # must land in the same record as the eventual actor link.
        memory[row + 0x54] = seat + 1
        race = run(ctor + 0x68, {3: seat * STRIDE}, ctor + 0x74)
        check(race[2] == seat + 1, "race read from a different seat")
        for offset, field in ((0x2AC, 0x20), (0x36C, 0x22)):
            memory[row + field] = seat
            lookup = run(ctor + offset, {23: seat}, ctor + offset + 32)
            check(lookup[7] == seat, "wrong appearance selector")
        regs = run(ctor + 0x42C, {21: actor, 23: seat}, ctor + 0x460)
        check(regs[17] == row and regs[16] == row + 0x50, "wrong model origin")
        check((regs[20], regs[19]) == (party + 4 * STRIDE + 4, party + 4 * STRIDE + 8),
              "redirected a shared resource global")
        run(ctor + 0x4D8, {21: actor, 23: seat}, ctor + 0x4DC)
        run(ctor + 0x4E8, {21: actor, 22: regs[22], 30: regs[30]}, ctor + 0x4F8)
        bound = run(setup, {4: seat}, setup + 0x28)
        check(bound[8] == actor, "post-constructor lookup failed")
        # Reach the memset call's delay slot, stopping before the callee.
        for index in range(2):
            clear = run(ctor + 0x738, {16: index, 18: STRIDE, 21: actor}, ctor + 0x768)
            check(clear[4] == row + 0x4A88 + index * 64 and clear[6] == 64, "bad reset range")
        run(ctor + 0x774, {2: seat}, ctor + 0x790)
        check(memory[row + 0x4BC8] == 0, "wrong final flag")
    for seat in range(8):
        check(memory[SHADOW + party + seat * STRIDE + 0x43D8] == 0x30000000 + seat * 0x590,
              "actor link overwritten by another seat")
    print(f"{profile}: 8 scratch rows, 48 item visits, 160 equipment references, 8 distinct links")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--games", type=Path, default=Path(__file__).resolve().parents[1] / "games")
    options = parser.parse_args()
    for edition in EDITIONS:
        probe(options.games, *edition)
