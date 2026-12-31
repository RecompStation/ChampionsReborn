"""Replay projected enemies in synthetic RAM without a launcher or disc."""
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]


def check():
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")

    def block(start, stop, offset=0):
        first = source.index(start, offset)
        return source[first:source.index(stop, first)]

    # Compile the production routines verbatim. Exclude the unrelated wallet,
    # transport and launcher, which normally require a complete runner.
    begin = source.index("namespace projection {")
    parts = [
        "namespace battle {",
        block("static float distance2(", "static bool same("),
        "}",
        block("namespace projection {", "namespace wallet {"),
        block("struct Observed {", "static void separateSpawn(", begin),
        block("static Observed* match(", "constexpr unsigned stride=", begin),
        "}",
    ]
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as temp:
        root = Path(temp)
        (root / "projection.inc").write_text("\n".join(parts), encoding="utf-8")
        exe = root / "test.exe"
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe",
                        "-std=c++20", "-static", "-O1", "-Iruntime/include",
                        "-I", root, "tests/rta_five_combat.cpp", "-o", exe],
                       cwd=ENGINE, check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    check()
