"""Read-only eight-seat memory experiment for both built RTA editions.

Run with python -B engine/tests/rta_native_memory.py. No game or save is
opened for writing. All instruction substitutions and test records are private
to this process. The virtual bases are deliberately outside guest RAM.
"""
import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from rta_fifth_layout import EDITIONS, actor_link


NETWORK = {
    # Local flag lookup, first row, dispatch table
    "rta": (0x131B9C, 0x5BF838, 0x5D1498),
    "rta-eu-101": (0x131BAC, 0x5C2238, 0x5D3E98),
}
HERO, NET = 0x4C30, 0x44E0
LINK, LOCAL = 0x43D8, 0x44D4
SLOTS = 8


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


class Rows:
    """Typed backing with one canary before and after the entire array."""
    def __init__(self, base, stride):
        self.base, self.stride = base, stride
        self.guard = bytes(range(32))
        self.data = bytearray(self.guard + bytes(SLOTS * stride) + self.guard)

    def row(self, slot):
        if not 0 <= slot < SLOTS:
            raise IndexError(slot)
        begin = len(self.guard) + slot * self.stride
        return memoryview(self.data)[begin:begin + self.stride]

    def at(self, address, size):
        slot, offset = divmod(address - self.base, self.stride)
        if size < 1 or offset + size > self.stride:
            raise IndexError(address)
        return self.row(slot)[offset:offset + size]

    def verify(self):
        require(self.data.startswith(self.guard) and self.data.endswith(self.guard), "guard changed")
        for addr in (self.base - 1, self.base + self.stride - 1, self.base + SLOTS * self.stride):
            try:
                self.at(addr, 4)
            except IndexError:
                continue
            raise ValueError("invalid or cross-record access accepted")


def pair(base):
    # ADDIU sign-extends its low half.
    return ((base + 0x8000) >> 16) & 65535, base & 65535


def redirect(words, old, new, high, low):
    """Verify the specific LUI and ADDIU pair before replacing immediates."""
    copy = words.copy()
    for index, op, before, after in zip((1, 3), (high, low), pair(old), pair(new)):
        pc, original = words[index]
        require(original == op | before, f"unexpected base instruction at {pc:#x}")
        copy[index] = pc, op | after
    return copy


def local_flag(words, seat):
    # Validate the entire indexed LB sequence before evaluating its address.
    op = [word for _, word in words]
    require((op[0], op[2], op[4], op[5], op[6]) ==
            (0x240244E0, 0x02623818, 0x24E244D0, 0x00481021, 0x80430004),
            "unexpected network address sequence")
    base = ((op[1] & 65535) << 16) + ((op[3] & 65535) ^ 32768) - 32768
    return base + seat * (op[0] & 65535) + (op[4] & 65535) + (op[6] & 65535)


def check(games, edition, setup, bind, base, skills):
    lookup, network, dispatch = NETWORK[edition]
    with (games / edition / "explore_ram.bin").open("rb") as image:
        def code(start, count):
            image.seek(start)
            words = struct.unpack(f"<{count}I", image.read(4 * count))
            return [(start + 4 * i, word) for i, word in enumerate(words)]

        constructor = code(setup, 13) + code(bind, 4)
        transport = code(lookup, 7)
        # An instruction-pattern inventory, not a control-flow disassembly.
        # Match ADDIU from zero with each row stride in the same address window.
        image.seek(0x100000)
        block = image.read(0x300000)
        require(len(block) == 0x300000, "truncated image")
        counts = {HERO: [], NET: []}
        for i, (op,) in enumerate(struct.iter_unpack("<I", block)):
            if op >> 21 == 9 << 5 and op & 65535 in counts:
                counts[op & 65535].append(0x100000 + 4 * i)
        require(setup in counts[HERO] and lookup in counts[NET], "missing stride sites")

    old_end = base + 4 * HERO
    require(skills <= old_end + LINK < skills + 0xA88, "skill collision changed")
    require(network + 4 * NET <= dispatch < network + 5 * NET, "network collision changed")
    require(0x320 + 4 * (HERO + 14) == 0x13418, "world layout changed")
    # Exercise both signs of the ADDIU immediate. These addresses are keys
    # into private bytearrays and must never be used by a live EE.
    heroes = Rows(0x10008AF0, HERO)
    sessions = Rows(0x11002238, NET)
    moved = redirect(constructor, base, heroes.base, 0x3C090000, 0x25360000)
    moved_net = redirect(transport, network, sessions.base, 0x3C030000, 0x24680000)
    for seat in range(SLOTS):
        before, _, first, second = actor_link(constructor, seat)
        require(before == base + seat * HERO, "initial hero index")
        require(local_flag(transport, seat) == network + seat * NET + LOCAL, "initial owner index")
        record, link, a, b = actor_link(moved, seat)
        require((first, second) == (a, b) == (old_end + 4, old_end + 8), "globals moved")
        require(record == heroes.base + HERO * seat and link == record + LINK, "wrong hero")
        heroes.at(link, 4)[:] = struct.pack("<I", 0x1000000 + seat * 0x600)
        sessions.row(seat)[LOCAL] = seat + 1
    # Read every record after all writes to detect aliases.
    for seat in range(SLOTS):
        actor, = struct.unpack_from("<I", heroes.row(seat), LINK)
        require(actor == 0x1000000 + seat * 0x600, "actor alias")
        require(sessions.at(local_flag(moved_net, seat), 1)[0] == seat + 1, "network alias")
    heroes.verify()
    sessions.verify()
    print(f"{edition}: {SLOTS} independent hero links and network flags, globals and guards intact")
    for stride, sites in counts.items():
        print(f"  {stride:#x}: {len(sites)} stride candidates, first {sites[0]:#x}, last {sites[-1]:#x}")
    return counts


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--games", type=Path, default=Path(__file__).resolve().parents[1] / "games")
    parser.add_argument("--sites", action="store_true", help="print every stride candidate PC")
    args = parser.parse_args()
    for profile in EDITIONS:
        inventory = check(args.games, *profile)
        if args.sites:
            for stride, pcs in inventory.items():
                print(f"{profile[0]} {stride:#x}", *(hex(pc) for pc in pcs))
