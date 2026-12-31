"""Check the native P4 and hypothetical P5 actor-link addresses in both RTA builds.

Run python -B engine/tests/rta_fifth_layout.py after building both editions.
Use --games DIR for an alternate parent of rta/ and rta-eu-101/. Each must
contain its generated explore_ram.bin. Only the relevant code is read.

Replay two straight-line address calculations, skipping model loading and
other constructor work. The actor and stores exist only in a Python mapping.
This demonstrates the collision in the unchanged layout, not a live spawn.
"""
import argparse
from pathlib import Path
import struct


# Folder, address setup, actor link, player records, skill table.
# Compare rta_scene.hpp Roster::from and rta_room.cpp native skill lookup.
EDITIONS = (
    ("rta", 0x1A2154, 0x1A2210, 0x4D8AF0, 0x4EF538),
    ("rta-eu-101", 0x1A2AAC, 0x1A2B68, 0x4DA3F0, 0x4F0E38),
)


def actor_link(instructions, seat, isolated=False):
    actor = 0x1000000 + seat * 0x600
    regs = [0] * 32
    regs[21], regs[23], regs[29] = actor, seat, 0x1FF0000
    stores = {}
    for pc, op in instructions:
        if isolated and seat >= 4 and pc == instructions[-4][0]:
            # Test the smallest possible change at the actor-link boundary.
            # This is an abstract address in the scratch mapping, not free
            # guest RAM. Redirect only the record pointer and binder base.
            regs[17] = 0x10000000 + (seat - 4) * 0x4C30
            regs[22] = regs[17] - seat * 0x4C30
        code, fn = op >> 26, op & 63
        rs, rt, rd = (op >> 21) & 31, (op >> 16) & 31, (op >> 11) & 31
        imm = (op & 0xFFFF) - (0x10000 if op & 0x8000 else 0)
        address = (regs[rs] + imm) & 0xFFFFFFFF
        if code == 15:  # lui
            regs[rt] = (imm << 16) & 0xFFFFFFFF
        elif code == 9:  # addiu
            regs[rt] = address
        elif code == 0 and fn == 24:  # EE mult, low word into rd
            regs[rd] = (regs[rs] * regs[rt]) & 0xFFFFFFFF
        elif code == 0 and fn == 33:  # addu
            regs[rd] = (regs[rs] + regs[rt]) & 0xFFFFFFFF
        elif code == 35 and address == actor + 968:  # lw actor seat
            regs[rt] = seat
        elif code == 43 and not stores:  # sw actor pointer
            stores[address] = regs[rt]
        else:
            raise ValueError(f"Unexpected operation {op:#010x} at {pc:#x}")
        regs[0] = 0
    if stores != {regs[17] + 0x43D8: actor}:
        raise ValueError("Actor store no longer matches the hero record layout")
    return regs[17], next(iter(stores)), regs[20], regs[19]


def check(games, edition, setup, bind, records, skills):
    instructions = []
    with (games / edition / "explore_ram.bin").open("rb") as ram:
        for start, count in ((setup, 13), (bind, 4)):
            ram.seek(start)
            words = struct.unpack(f"<{count}I", ram.read(count * 4))
            instructions.extend((start + i * 4, op) for i, op in enumerate(words))
    for seat in (3, 4):
        hero, link, first, second = actor_link(instructions, seat)
        collision = skills <= link < skills + 0xA88
        globals_inside = all(hero <= a < hero + 0x4C30 for a in (first, second))
        print(f"{edition} P{seat + 1} hero={hero:#x} actor_link={link:#x} "
              f"globals={first:#x},{second:#x} skill_overlap={collision}")
        if hero != records + seat * 0x4C30 or collision != (seat == 4) or globals_inside != (seat == 4):
            raise ValueError(f"{edition} P{seat + 1} unexpected layout, review before extending")
    # Replay the store for all five owners. Neither the four existing links
    # nor the constructor's global addresses may move.
    links = set()
    for seat in range(5):
        hero, link, a, b = actor_link(instructions, seat, isolated=True)
        expected = records + seat * 0x4C30 if seat < 4 else 0x10000000
        if hero != expected or link in links or (a,b) != (first,second):
            raise ValueError(f"{edition} P{seat + 1} isolated owner mismatch")
        links.add(link)
    print(f"{edition} five distinct actor links in scratch memory, constructor globals preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--games", type=Path, default=Path(__file__).resolve().parents[1] / "games")
    args = parser.parse_args()
    for profile in EDITIONS:
        check(args.games, *profile)
    print("Confirmed both native P5 collisions. Keep extra players outside these arrays.")
