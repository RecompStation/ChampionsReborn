"""Optional Windows US 2.00 guest-function probe for either campaign.

Run from engine with portable Python and a matching, fully linked Ninja tree.
For example, with the isolated performance build and a new output directory:
    python -B tests/performance_spatial.py build build/perf5/native-rta build/spatial-test
Run build/spatial-test/ps2run.exe with the same single-player replay arguments
as the reference runner. Capture stderr to run.log and allow normal exit.
    python -B tests/performance_spatial.py report run.log 3010 5000

The standalone executable times cross-unit entries, including their callees.
The controller is the innermost wrapped caller containing an enemy update.
It can include movement and combat. Targeting is the function containing the
enemyTarget hook. Neither isolates pathfinding. Do not sum overlapping rows.
Local calls within a translated unit bypass the linker wrapper. Unwinds stop
timing at the first return to the host, even if the guest continues later.
"""
import argparse
from pathlib import Path
import re
import shutil
import statistics
import subprocess


ENGINE = Path(__file__).resolve().parents[1]
LIMIT = 60000
ENTRIES = {
    'enemy': 0x110D30, 'support': 0x1834A8, 'grid': 0x183248, 'target': 0x10DED0,
}
NAMES = [*ENTRIES, 'controller']
PROBE = r"""
#include "ps2/system.hpp"
#include <chrono>
#include <cstdio>
using Clock = std::chrono::steady_clock;
using C = ps2::Cpu;
struct Count { long long calls, ns, unwinds; };
static Count rows[LIMIT][5];
static long long controllers;
static struct Dump {
    ~Dump(){
        for(unsigned i=0;i<LIMIT;i++)for(unsigned j=0;j<5;j++){
            auto &a=rows[i][j];
            if(a.calls)std::fprintf(stderr,"[spatial] %u %u %lld %lld %lld\n",
                i,j,a.calls,a.ns,a.unwinds);
        }
    }
} dump;
template<class F> void measure(int kind,F f,C& c,unsigned entry,unsigned depth){
    auto tick=ps2::frame_count();
    if(tick>=LIMIT)return f(c,entry,depth);
    auto ret=c.r[31].w[0];
    auto updates=rows[tick][0].calls,prev=controllers;
    auto start=Clock::now();
    f(c,entry,depth);
    if(kind==4){
        if(updates==rows[tick][0].calls || controllers!=prev)return;
        ++controllers;
    }
    auto &a=rows[tick][kind];
    a.ns+=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
    ++a.calls;
    a.unwinds+=ret!=c.pc;
}
"""


def build(tree, out):
    tree, out = tree.resolve(), out.resolve()
    ninja = ENGINE/'tools/portable/ninja/ninja.exe'
    commands = subprocess.check_output([ninja, '-C', tree, '-t', 'commands', 'ps2run.exe'], text=True)
    command = commands.splitlines()[-1].split(' && ')[1]
    link = [token.strip('"') for token in re.findall(r'"[^"]+"|\S+', command)]
    if 'libps2game.a' not in link or link[link.index('-o')+1] != 'ps2run.exe':
        raise ValueError('Expected the native MinGW ps2run.exe link command')
    binary = out/'ps2run.exe'
    link[link.index('-o')+1] = str(binary)
    link = [s for s in link if not s.startswith('-Wl,--out-implib,')]
    source, flags = PROBE, []
    found = set()
    # An isolated build can have its own generated tree. Match the actual
    # translation units used by Ninja, since their entry numbers can differ.
    rule = re.search(r'^build .*/unit_0004\.cpp\.obj: \S+ (.+?/generated/rta)/unit_0004\.cpp ',
                     (tree/'build.ninja').read_text(), re.MULTILINE)
    if not rule:
        raise ValueError('Expected US 2.00 Ninja source paths')
    generated = tree / rule[1].replace('$:', ':').replace('$ ', ' ')
    for path in sorted(generated.glob('unit_*.cpp')):
        body = path.read_text()
        unit = path.stem
        symbol = f'_ZN3gen9{unit}ERN3ps23CpuEjj'
        calls = []
        for k, pc in enumerate(ENTRIES.values()):
            match = re.search(fr'case (\d+)u: goto L_{pc:08X};', body)
            if match:
                found.add(k)
                calls.append(f'if(e=={match[1]})return measure({k},__real_{symbol},c,e,d);')
        if '0x00110D30u' in body:
            calls.append(f'return measure(4,__real_{symbol},c,e,d);')
        elif calls:
            calls.append(f'[[clang::musttail]] return __real_{symbol}(c,e,d);')
        else:
            continue
        flags.append('-Wl,--wrap,'+symbol)
        source += f'extern "C" void __real_{symbol}(C&,unsigned,unsigned);\n'
        source += f'extern "C" void __wrap_{symbol}(C& c,unsigned e,unsigned d){{\n'
        source += '\n'.join(calls)+'\n}\n'
    if len(found) != len(ENTRIES) or len(flags) <= len(found):
        raise ValueError('Expected US 2.00 generated units and direct enemy callers')
    out.mkdir(parents=True)
    obj = out/'probe.o'
    subprocess.run([link[0], '-std=c++20', '-I', ENGINE/'runtime/include', '-mavx2', '-O3',
                    f'-DLIMIT={LIMIT}', '-x', 'c++', '-c', '-', '-o', obj],
                   input=source, text=True, check=True)
    subprocess.run([link[0], obj, *flags, *link[1:]], cwd=tree, check=True)
    for dll in tree.glob('*.dll'):
        shutil.copy2(dll, out)
    print(binary)


def report(log, start, end):
    if not 0 <= start < end < LIMIT:
        raise ValueError(f'Expected at least two ticks in 0..{LIMIT-1}')
    rows = [dict() for name in NAMES]
    with log.open(errors='replace') as stream:
        for line in stream:
            if line.startswith('[spatial] '):
                tick, kind, calls, ns, unwind = map(int, line.split()[1:])
                if start <= tick <= end:
                    rows[kind][tick] = (calls, ns, unwind)
    if not any(rows):
        raise ValueError('No spatial probe records in this window')
    print('routine calls peak_calls_per_tick mean_us_per_tick p95_us_per_tick unwinds')
    for name, data in zip(NAMES, rows):
        ticks = [data.get(i, (0, 0, 0)) for i in range(start, end+1)]
        count, times, unwinds = zip(*ticks)
        p95 = statistics.quantiles(times, n=20, method='inclusive')[-1]
        print(name, sum(count), max(count), round(statistics.mean(times)/1000, 3),
              round(p95/1000, 3), sum(unwinds))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(required=True)
    make = sub.add_parser('build')
    make.add_argument('tree', type=Path)
    make.add_argument('out', type=Path, help='New directory for the isolated probe')
    read = sub.add_parser('report')
    read.add_argument('log', type=Path)
    read.add_argument('start', type=int)
    read.add_argument('end', type=int)
    args = parser.parse_args()
    if hasattr(args, 'tree'):
        build(args.tree, args.out)
    else:
        report(args.log, args.start, args.end)
