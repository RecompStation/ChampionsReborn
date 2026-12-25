"""Read-only campaign bridge survey. Emits metadata only, never installs a disc."""
import argparse
from collections import Counter, defaultdict
from contextlib import closing
import hashlib
import json
from pathlib import Path
import re
import struct

import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import disc
import rta_assets as assets
import rta_scene as scene


def members(stream, start, size):
    stream.seek(start)
    data = stream.read(min(size, 1 << 20))
    count, = struct.unpack_from("<I", data)
    if count > 65536 or 4 + 12*count > len(data):
        raise ValueError("Missing member table")
    for i in range(count):
        key, pos, length = struct.unpack_from("<III", data, 4+12*i)
        end = data.find(b"\0", key, key+256)
        if end <= key or key < 4+12*count or pos+length > size:
            raise ValueError("Bad member extent")
        yield data[key:end].decode("ascii").lower(), start+pos, length


def script(data):
    # All offsets are relative to the payload following the 96-byte prefix.
    count, table, imports, offset = struct.unpack_from("<4I", data, 128)
    if offset != table+24*count or 96+offset+24*imports > len(data):
        raise ValueError("Unknown script directory")
    def names(first, n):
        return [data[i+4:i+24].split(b"\0")[0].decode("ascii")
                for i in range(96+first, 96+first+n*24, 24)]
    return names(table, count), names(offset, imports)


def handlers(elf):
    """Locate the contiguous name/function table containing addQuest."""
    if elf[:6] != b"\x7fELF\x01\x01" or struct.unpack_from("<H", elf, 18)[0] != 8:
        raise ValueError("Expected little-endian MIPS ELF32")
    ph, = struct.unpack_from("<I", elf, 28)
    step, num = struct.unpack_from("<HH", elf, 42)
    loads = []
    for i in range(num):
        kind, pos, addr, _, size, _, flags = struct.unpack_from("<7I", elf, ph+i*step)
        if kind == 1 and size:
            if pos+size > len(elf):
                raise ValueError("Truncated ELF segment")
            loads.append((pos, addr, size, flags))

    def entry(i):
        if i < 0 or i+8 > len(elf):
            return None
        key, fn = struct.unpack_from("<II", elf, i)
        if fn % 4 or not any(a <= fn < a+n and flags & 1 for _, a, n, flags in loads):
            return None
        for pos, a, n, _ in loads:
            if a <= key < a+n:
                p = pos+key-a
                end = elf.find(b"\0", p, min(pos+n, p+64))
                if end > p and re.fullmatch(rb"[A-Za-z_]\w*", elf[p:end]):
                    return elf[p:end].decode("ascii"), fn

    tables = []
    for match in re.finditer(b"addQuest\0", elf):
        for pos, a, n, _ in loads:
            if pos <= match.start() < pos+n:
                ptr = struct.pack("<I", a+match.start()-pos)
                for ref in re.finditer(re.escape(ptr), elf):
                    i = ref.start()
                    if i % 4 or not entry(i):
                        continue
                    while entry(i-8):
                        i -= 8
                    result = {}
                    while pair := entry(i):
                        result[pair[0]] = pair[1]
                        i += 8
                    tables.append(result)
    if not tables:
        raise ValueError("Script bindings not located")
    table = max(tables, key=len)
    zero = []
    for name, fn in table.items():
        for pos, addr, size, flags in loads:
            if flags & 1 and addr <= fn <= addr + size - 8:
                # jr ra with daddu v0,zero,zero in the delay slot
                if struct.unpack_from("<II", elf, pos + fn - addr) == (0x03e00008, 0x102d):
                    zero.append(name)
                break
    return table, sorted(zero)


def objects(data):
    count, strings = struct.unpack_from("<II", data)
    pos = 8
    types = set()
    for _ in range(count):
        key, size = struct.unpack_from("<IH", data, pos)
        if size < 24 or pos+size > strings or strings+key >= len(data):
            raise ValueError("Bad object extent")
        start = strings+key
        types.add(data[start:data.index(b"\0", start)].decode("ascii"))
        pos += size
    if pos != strings:
        raise ValueError("Unconsumed object records")
    return count, types


def bank_groups(reader, bank_path):
    # Some CON directories occupy several sectors. Payloads need not
    # follow key order, so track the lowest payload offset while walking.
    at, size = reader.files[bank_path]
    raw = reader.read(at, min(size, 1 << 20))
    limit = len(raw)
    groups = {}
    for i in range(4, len(raw)-11, 12):
        if i+12 > limit:
            break
        key, offset, length = struct.unpack_from("<III", raw, i)
        if key == 0xfffffffe or not length:
            break
        if offset < i+12 or offset+length > size or length < 4 or key in groups:
            raise ValueError("Invalid bank extent")
        limit = min(limit, offset)
        groups[key], = struct.unpack("<I", reader.read(at+offset, 4))
    return groups


def geometry(world, banks):
    stats = Counter()
    streams = {}
    refs = defaultdict(set)
    for start, end, (bank, texture), _, _ in assets.records(world):
        if not texture:
            continue
        stats["placements"] += 1
        refs[bank].add(texture)
        if (start, end) not in streams:
            try:
                streams[start, end] = sum(len(s["triangles"]) for s in assets.packets(world, start, end))
            except (ValueError, struct.error, IndexError, StopIteration):
                streams[start, end] = -1
        faces = streams[start, end]
        if faces > 0:
            stats["decoded"] += 1
            stats["triangles"] += faces
        else:
            stats["unsupported" if faces < 0 else "empty"] += 1
    if refs:
        if refs.keys() <= banks.keys():
            stats["direct_worlds"] = 1
        elif refs.keys() <= {k//4 for k in banks}:
            stats["grouped_worlds"] = 1
            stats["grouped_placements"] = stats["placements"]
            stats["variant_banks"] = len(banks)
            for key, count in banks.items():
                if count > 65536 or refs[key//4] != set(range(64, (count+1)*64, 64)):
                    stats["variant_mismatch"] += 1
        else:
            stats["unmapped_worlds"] = 1
    return stats


class Survey(assets.Disc):
    def __init__(self, image):
        self.file = image.file
        self.files = {}
        self.layers = []
        self.conflicts = []
        self.duplicates = 0
        for layer in image.layers:
            self.layers.append(dict(base=layer.base, files=0, worlds=0))
        for path, layer, sector, size in image.files():
            path = path.lower()
            at = sector*2048
            if at < 0 or at+size > image.size:
                raise ValueError("File outside disc")
            self.layers[layer.index]["files"] += 1
            self.layers[layer.index]["worlds"] += int(path.endswith(".gob"))
            if path in self.files:
                self.duplicates += 1
                if self.digest(*self.files[path]) != self.digest(at, size):
                    self.conflicts.append(path)
                continue  # first copy for logical comparisons, report differences
            self.files[path] = (at, size)
        self.archives = {k:(a, n) for k, a, n in scene.containers(self.file, self.files)}

    def digest(self, at, size):
        self.file.seek(at)
        h = hashlib.sha256()
        while size:
            block = self.file.read(min(size, 4 << 20))
            if not block:
                raise ValueError("Truncated file")
            h.update(block)
            size -= len(block)
        return h.hexdigest()

    def scan(self, size):
        cnf = self.read(*self.files["system.cnf"]).decode("ascii")
        boot = re.search(r"(?:SLUS|SLES)_\d{3}\.\d{2}", cnf)[0]
        elf = self.read(*self.files[boot.lower()])
        table, zero = handlers(elf)
        counts, errors, formats = Counter(), Counter(), Counter()
        worlds, scripts, gear = {}, {}, {}
        kinds, imports = set(), set()
        stats = Counter()
        for path, (at, length) in self.archives.items():
            for name, a, n in members(self.file, at, length):
                ext = Path(name).suffix
                counts[ext] += 1
                if not n:
                    errors["empty"+ext] += 1
                    continue
                if ext not in (".world", ".ob", ".scr", ".vif", ".anm", ".cut", ".dbin"):
                    continue
                data = self.read(a, n)
                try:
                    if ext == ".world":
                        # EU CON uses data/ on layer two. Keep the GOB directory
                        # and stem even when the nested LMP has a different name.
                        # Standalone RTA archives (e.g. citadel.lmp) use the same rule.
                        bank_path = Path(path.partition(".gob/")[0]).with_suffix(".tex").as_posix()
                        banks = bank_groups(self, bank_path) if bank_path in self.files else {}
                        world = geometry(data, banks)
                        worlds[path] = world
                        stats.update(world)
                    elif ext == ".scr":
                        exports, calls = script(data)
                        imports.update(calls)
                        scripts[path] = dict(exports=len(exports), imports=sorted(calls))
                    elif ext == ".ob":
                        total, types = objects(data)
                        kinds.update(types)
                        stats["objects"] += total
                    elif ext == ".vif":
                        faces = sum(len(s["triangles"]) for s in assets.model(data))
                        stats["models" if faces else "empty_models"] += 1
                    elif ext == ".anm":
                        bones, frames, off, base = struct.unpack_from("<4I", data)
                        if 0 < bones <= 128 and frames > 0 and max(off, base) <= n:
                            formats["animation_header"] += 1
                    elif ext == ".cut":
                        _, first, count, end = struct.unpack_from("<4I", data)
                        if first <= n and end <= n and count <= n:
                            formats["cut_header"] += 1
                    elif ext == ".dbin" and n % 1096 == 0:
                        formats["dialogue_stride"] += 1
                except (ValueError, IndexError, StopIteration, KeyError, struct.error) as exc:
                    errors[ext+" "+str(exc)] += 1
        for path, header in self.files.items():
            if path.endswith(("/eqcache.hdr", "/eqcache2.hdr", "/wcache.hdr")):
                records = list(scene.cache_pairs(self.file, header, self.files[path[:-3]+"dat"]))
                gear[Path(path).stem] = len(records)
        return dict(boot=boot, bytes=size, revision=re.search(r"VER\s*=\s*([\d.]+)", cnf)[1],
                    video=re.search(r"VMODE\s*=\s*(\w+)", cnf)[1], layers=self.layers,
                    iso_sha256=self.digest(0, size), elf_sha256=hashlib.sha256(elf).hexdigest(), files=len(self.files),
                    repeated_paths=self.duplicates, different_copies=self.conflicts,
                    lumps=len(self.archives), members=counts, stats=stats, formats=formats,
                    errors=errors, equipment=gear, worlds=worlds, scripts=scripts,
                    imports=sorted(imports), object_types=sorted(kinds), handlers=table, immediate_zero=zero,
                    unresolved=sorted(imports-table.keys()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("images", nargs="+", type=Path)
    args = parser.parse_args()
    results = {}
    for path in args.images:
        image = disc.Image(path)
        with closing(image.file):
            result = Survey(image).scan(image.size)
        if result["boot"] in results:
            raise ValueError("Duplicate boot ID in survey")
        results[result["boot"]] = result
    for result in results.values():
        result["missing_handlers"] = {k:sorted(set(result["imports"])-v["handlers"].keys())
                                      for k, v in results.items()}
    print(json.dumps(results, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
