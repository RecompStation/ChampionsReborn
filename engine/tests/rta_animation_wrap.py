"""Exercise animation clocks, angle correction and IPU DMA with stalled inputs."""
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]
TEST = r"""
#include "ps2/generated.hpp"
#include "ps2/rta_player.hpp"
#include <cassert>
#include <cstring>
using namespace ps2;

namespace dma {
// DMA_FIXTURE
std::uint64_t tags[16]{};
unsigned reads=0,finished=0;
auto source(unsigned address){
    assert(++reads<64 && address<sizeof tags && !(address%16));
    return tags+address/8;
}
void finish(int ch){
    assert(ch==4);
    g_ch[ch].chcr&=~0x100u;
    ++finished;
}
// DMA_PULL
void check(){
    auto start=[](){
        g_ch[4]={};
        g_ch[4].chcr=0x104;
        reads=finished=0;
    };
    auto jump=[](unsigned to){return (std::uint64_t(to)<<32) | 0x20000000u;};
    std::uint8_t word[16]{};
    start();
    tags[0]=jump(0);
    assert(!ipu_pull(word) && finished==1 && reads==1);
    start();
    tags[0]=jump(16);tags[2]=jump(32);tags[4]=jump(48);tags[6]=jump(16);
    assert(!ipu_pull(word) && finished==1 && reads<16);
    start();
    tags[6]=0x70000001;tags[8]=0x1234;
    assert(ipu_pull(word) && finished==1 && word[0]==0x34 && word[1]==0x12);
    // NEXT with a real payload can legally return to the same address.
    start();
    tags[0]=jump(0)|1;
    for(unsigned i=0;i<8;++i)assert(ipu_pull(word) && !finished);
}
}

void angles(){
    Cpu c{};
    for(unsigned turn:{0x40c90fdau,0x47800000u}){
        for(bool up:{true,false}){
            const float step=std::bit_cast<float>(turn);
            auto move=[&](unsigned value){
                return up?fp::ee::add(c.fcr31,value,turn):fp::ee::sub(c.fcr31,value,turn);
            };
            unsigned ref=0,normal=std::bit_cast<unsigned>(up?-2.25f*step:2.25f*step);
            assert(motion_player::angleStep(normal,ref,move(normal),turn,1)==move(normal));
            unsigned stuck=std::bit_cast<unsigned>(up?-1e20f:1e20f);
            assert(move(stuck)==stuck);
            auto recovered=motion_player::angleStep(stuck,ref,move(stuck),turn,2);
            assert(std::abs(std::bit_cast<float>(recovered))<=0.5f*step);
            ref=0x7fc00000u;
            assert(motion_player::angleStep(normal,ref,move(normal),turn,3)==0 && !ref);
        }
    }
}

float advance(float time, int duration){
    Cpu c{};
    c.f[21]=std::bit_cast<unsigned>(time);
    for(unsigned i=0;i<1024;++i){
        c.f[0]=fp::cvt_s_w(unsigned(duration));
        c.f[1]=fp::ee::sub(c.fcr31,c.f[21],c.f[0]);
        bool repeat=motion_player::wrapAgain(c,fp::key(c.f[0])<=fp::key(c.f[1]));
        c.f[21]=c.f[1];
        if(!repeat)return std::bit_cast<float>(c.f[1]);
    }
    std::abort();
}
// WATCH_FIXTURE
int main(){
    HeldFrameWatch watch{};
    HeldFrameWatch::Site frozen{213,23,0x16de18,0x1b95ec,0x1ffe4a0,1};
    for(unsigned i=0;i<900;++i)assert(!watch.observe(frozen,i*16));
    assert(watch.observe(frozen,15000));
    assert(!watch.observe(frozen,75000)); // suspend does not count
    for(unsigned i=1;i<2000;++i){
        frozen.pc^=4;
        assert(!watch.observe(frozen,75000+i*16));
    }
    frozen.tick++;
    assert(!watch.observe(frozen,107000) && watch.held==1);
    frozen.input++;
    assert(!watch.observe(frozen,107016) && watch.held==1);
    dma::check();
    angles();
    assert(advance(24,24)==0);
    assert(advance(73.25f,24)==1.25f);
    assert(advance(12,0)==0);
    assert(advance(12,-1)==0);
    assert(advance(INFINITY,3)==0);
    assert(advance(NAN,3)==0);
    assert(advance(1e30f,3)==std::fmod(1e30f,3.f));
    assert(advance(32769,32)==1);
}
"""

if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as temp:
        cpp = Path(temp) / "wrap.cpp"
        dma = (ENGINE / "runtime/src/dmac.cpp").read_text(encoding="utf-8")
        fixture = dma[dma.index("struct Channel {"):dma.index("std::uint32_t g_ctrl")]
        fixture += dma[dma.index("bool chain_mode("):dma.index("bool stall_checked(")]
        pull = dma[dma.index("bool ipu_pull("):dma.index("\nnamespace {", dma.index("bool ipu_pull("))]
        room = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")
        watch = room[room.index("struct HeldFrameWatch {"):room.index("struct DiscLoop {")]
        cpp.write_text(TEST.replace("// DMA_FIXTURE", fixture).replace("// DMA_PULL", pull)
                       .replace("// WATCH_FIXTURE", watch), encoding="utf-8")
        exe = cpp.with_suffix(".exe")
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20",
                        "-static", "-O1", "-Iruntime/include", cpp, "-o", exe],
                       cwd=ENGINE, check=True)
        subprocess.run([exe], check=True, timeout=10)
