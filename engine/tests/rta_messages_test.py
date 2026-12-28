"""Run generated UI lookups against the player's local US or PAL text banks."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
from con_entry_assets import vocabulary
from rta_messages import TEXT, hook
from rta_motion import models


# Model only the registers and memory touched by a successful lookup. Check
# writes against the original string boundary, including the terminating zero.
HARNESS = r"""
#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <string_view>
struct Reg { unsigned w[1]{}, d[1]{}; };
struct Cpu { Reg r[32]{}; } c;
std::string keyBytes;
std::u16string value;
unsigned ld8(unsigned i){return keyBytes.at(i);}
unsigned ld32(unsigned){return 0;}
unsigned ld16(unsigned a){return value.at((a-2)/2);}
void st16(unsigned a,unsigned ch){value.at((a-2)/2)=ch;}
void lookup(){
HOOK
}
int main(){
    std::string line;
    while(std::getline(std::cin,line)){
        keyBytes=line+'\0';
        auto read=[](){
            std::u16string s;
            unsigned ch;
            do {std::cin>>ch; assert(std::cin); s.push_back(ch);} while(ch);
            std::cin.get();
            return s;
        };
        value=read();
        auto before=value, expected=read();
        c.r[2].d[0]=1;
        lookup();
        assert(value==before);
        c.r[2].d[0]=0;
        lookup();
        lookup();
        if(!value.starts_with(expected)){std::cerr<<line<<'\n';return 1;}
    }
}
"""


def check(iso, compiler):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/"check.exe"
        code = HARNESS.replace("HOOK", hook(iso, models))
        subprocess.run([compiler, "-std=c++20", "-static", "-x", "c++", "-", "-o", exe],
                       input=code.encode(), check=True)
        lines = []
        count = 0
        for lang, bank in enumerate(models(iso, ["gtext", "gtext_fr", "gtext_de", "gtext_sp"], ".uni")):
            for raw, entry in vocabulary(bank["gtext"]):
                key = raw.decode("ascii")
                original = entry[(len(raw)+2)&~1:-2].decode("utf-16le")
                options = TEXT.get(key) or TEXT.get(key.removesuffix("PAL"))
                expected = options[lang] if options else original
                if key != "networkText37":  # Keep the original trademark notice.
                    assert not re.search(r"play.?station|dual.?shock|memory card|multitap|DNAS|SOEGAMES|"
                                         r"carte mémoire|speicherkarte|tarjeta de memoria", expected, re.I), key
                count += bool(options)
                lines.append(key)
                for text in (original, expected):
                    lines.append(" ".join(map(str, map(ord, text)))+" 0")
        subprocess.run([exe], input=("\n".join(lines)+"\n").encode(), check=True)
        print(iso.name, count, "replacements checked in", len(lines)//3, "lookups")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("iso", type=Path, nargs="+")
    parser.add_argument("--compiler", default="c++")
    args = parser.parse_args()
    for iso in args.iso:
        check(iso, args.compiler)
