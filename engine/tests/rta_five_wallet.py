"""Exercise the five-seat wallet synchronization against fake native records."""
import os
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]
PREAMBLE = r"""
#include <array>
#include <bit>
#include <cassert>
#include <cstdio>
#include <cstring>
namespace discAddr { unsigned party(){return 0;} }
namespace five { unsigned local; }
unsigned areaKey=1234, sequence=160;
bool loadingArea=false;
struct State { unsigned owner=4; } privateSave,importSignal;
unsigned ram[4*0x4c30/4]{};
unsigned ld32(unsigned p){assert(p<sizeof ram);return ram[p/4];}
unsigned ld16(unsigned p){return ld32(p)&65535;}
void st32(unsigned p,unsigned value){assert(p<sizeof ram);ram[p/4]=value;}
struct Enemy { float unused[8],damage; unsigned id; };
struct Extension { Enemy actors[3]; };
"""

CASES = r"""
int main(){
    using namespace wallet;
    Extension rows[5]{};
    st32(record(0)+228,109);
    st32(record(3)+228,777);
    pickup(0,9,0x157b38);
    for(five::local=0;five::local<4;++five::local)send(rows[five::local]);
    five::local=4;
    sequence+=3;
    rolls={};
    pickup(0,11,0x157b38);
    pickup(3,42,0x157b38);
    auto reject=[&](unsigned amount=111){
        st32(record(0)+228,amount);
        receive(rows);
        assert(ld32(record(0)+228)==amount && rolls[0].sum==11);
    };
    for(unsigned i=0;i<4;++i){
        auto saved=rows[i];
        rows[i]={}; // old client or missing proof
        reject();
        rows[i]=saved;
    }
    reject(112); // wallet difference exceeds actual pickup difference
    ++rolls[0].sites;reject();--rolls[0].sites;
    ++rolls[0].count;reject();--rolls[0].count;
    ++areaKey;reject();--areaKey;
    sequence+=16;reject();sequence-=16;
    privateSave.owner=0;reject();privateSave.owner=4;
    st32(record(0)+92,20);reject();st32(record(0)+92,0);
    for(five::local=0;five::local<4;++five::local)reject();
    five::local=4;
    receive(rows);
    assert(ld32(record(0)+228)==109 && rolls[0].sum==9);
    assert(ld32(record(3)+228)==777);
    st32(record(0)+228,111);
    receive(rows);
    assert(ld32(record(0)+228)==111); // same evidence cannot apply twice
    pickup(0,limit,0x157b38);
    assert(rolls[0].sum>limit);
}
"""


if __name__ == "__main__":
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")
    first = source.index("namespace wallet {")
    last = source.index("} // namespace wallet", first) + 1
    compiler = ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe" if os.name == "nt" else "c++"
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as temp:
        exe = Path(temp) / "test.exe"
        subprocess.run([compiler, "-std=c++20", "-static", "-x", "c++", "-", "-o", exe],
                       input=PREAMBLE + source[first:last] + CASES, text=True, check=True)
        subprocess.run([exe], check=True)
