"""Recover the verified startup VU recordings from the player's own boot image."""
import hashlib
from pathlib import Path
import sys

# Byte offsets in the two verified ELFs. Both editions upload the same
# programs. Keys and entry PCs are the recording identifiers used by vurecomp.
OFFSETS = {"rta": 3042384, "rta-eu-101": 3048784}
RECORDINGS = {
    "1be463848ed795044e20c1b93c92a4dddbd5217f7abcabc2d2e16d3fea74f0c0": (
        "1E30C28E1EFEC3CA_0020", "5589C7F45CDF7CD1_0010", "C3B8CF43CBB5E445_0000",
    ),
    "852e8cb54e4ae72e5f418a950e8164a578c4eba2e97f0b984c21ffb34a38238c": (
        "08AD434689607408_00F0", "0961DF2B5A1F8260_0000", "10A4DFB05C8C6AF4_0120",
        "2BCDE6A987B6CCB0_00A0", "380961C8F7AF749F_0210", "43F107E25EDE4F63_0010",
        "4FF29E3D6CE1B7B8_0110", "57D7C28AFB6B0A39_0080", "61373E49F47BE385_01D0",
        "640DA4EE6521FCC6_0160", "68EA38C8FC5D6EF1_01A0", "8F91BF7711E2FF79_0230",
        "958B3C63ED11F42F_0060", "A8740207648799D8_00B0", "B21F90CDF8284DE7_0020",
        "C45EBFA187639A34_0070", "C55A7E0E50AADDFF_0180", "D44EE81A0F2D6219_0250",
    ),
    "8a7db3fbe67c83efe067954a76e236dd0d3f7a50c8b958a57e7e6722449972eb": (
        "7B1D1734E3E55604_0220", "F430A9CF7DB31D29_00D0",
    ),
}


def recover(profile, elf, folder):
    offset = OFFSETS.get(profile)
    if offset is None:
        return False
    data = elf.read_bytes()
    # Each 2 KiB MPG transfer has an eight-byte command between payloads.
    start = offset + 640
    main = b"".join(data[i:i+2048] for i in range(start, start+8*2056, 2056))
    images = (data[offset:offset+616].ljust(4096, b"\0"),
              main[:14944].ljust(16384, b"\0"))
    images += (images[1][:15600] + data[offset+124160:offset+124944],)
    records = {}
    for image in images:
        key = hashlib.sha256(image).hexdigest()
        if key not in RECORDINGS:
            return False
        unit = "vu0" if len(image) == 4096 else "vu1"
        for name in RECORDINGS[key]:
            records[folder/unit/(name+".bin")] = image
    if len(records) != 23:
        return False
    for path in folder.glob("vu[01]/*.bin"):
        if path not in records or path.read_bytes() != records[path]:
            return False
    for path, image in records.items():
        if not path.exists():
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(image)
    return True


if __name__ == "__main__":
    sys.exit(0 if recover(sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])) else 1)
