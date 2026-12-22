"""Compare the Windows runner's compiled armor lookup to the editor and local ISO.

Run with the portable Python and a built ISO path as the argument. Uses isolated
guest RAM, without loading a player save or launching the campaign.
"""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
ENGINE = ROOT/'engine'
sys.path.insert(0, str(ROOT/'ContentEditor'))
import preview
import rta_profile

# Invoke the game's own filename function with a synthetic item instance.
PROBE = r"""#include "ps2/generated.hpp"
#include "ps2/system.hpp"
#include "ps2/rta_room.hpp"
#include <cstdio>

void register_generated_code();
int main(int argc,char** argv){
    using namespace ps2;
    unsigned entry;
    if(argc!=3 || !load_elf(argv[1],entry))return 1;
    register_generated_code();
    bool pal=argv[2][0]=='1';
    room::destinationAddress=pal?0x41cfd0:0;
    auto hero=pal?0x4da3f0:0x4d8af0;
    std::memcpy(g_ram+(pal?0x41d021:0x41b721),"hub",4);
    Cpu merchant{};
    room::rebornMerchant(merchant);
    auto shop=pal?0x869878:0x866e78;
    if(ld32(shop+4608)!=2 || ld32(shop+4616+4608)!=4)return 4;
    unsigned masks[]={127,17,4,64,127,17};
    for(unsigned n=0;n<6;n++){
      unsigned desc=shop+(n<2?72*n:4616+72*(n-2));
      Cpu name{};
      unsigned dest=pal?0x566e20:0x564420;
      set32(name.r[19],desc);
      set32(name.r[2],dest);
      st16(dest,0);
      room::rebornItemName(name);
      for(char ch:"Warden's Guard, Mk II"){
          if(ld16(dest)!=ch)return 6;
          dest+=2;
      }
      for(unsigned job=0;job<7;job++)for(unsigned level:{1u,10u}){
        st32(hero+0x50,job);
        st8(hero+0x58,level);
        Cpu c{};
        c.pc=pal?0x1c5640:0x1c4948;
        c.budget=1000000;
        set32(c.r[4],0);
        set32(c.r[5],desc);
        set32(c.r[29],0x1fe0000);
        set32(c.r[31],kHandlerReturn);
        dispatch(c,0,0);
        unsigned expected=level<10?2:((masks[n]>>job)&1)?0:1;
        if(c.pc!=kHandlerReturn || c.r[2].w[0]!=expected){
            std::fprintf(stderr,"armor %u job %u level %u expected %u got %u at %x\n",
                         n,job,level,expected,c.r[2].w[0],c.pc);
            return 5;
        }
      }
    }
    constexpr unsigned item=0x90000,out=0x90100;
    for(unsigned i=175;i<607;i++){
        auto row=(pal?0x3f8f50:0x3f7650)+64*i;
        if(ld8(row+29)!=1 || ld8(row+28)==3)continue;
        st32(item,row);
        st64(item+8,ld64(row+40)&~(31ull<<11));
        st8(item+32,255);
        auto original=ld64(item+8);
        for(unsigned race=0;race<12;race++){
            Cpu c{};
            c.pc=pal?0x107f04:0x107edc;
            c.budget=1000000;
            set32(c.r[4],out);
            set32(c.r[5],race);
            set32(c.r[6],item);
            set32(c.r[29],0x1fe0000);
            set32(c.r[31],kHandlerReturn);
            st8(out,0);
            dispatch(c,0,0);
            if(c.pc!=kHandlerReturn){std::fprintf(stderr,"stopped at %x\n",c.pc);return 2;}
            if(ld32(item)!=row || ld64(item+8)!=original)return 3;
            std::printf("%u %u %s\n",i,race,g_ram+out);
        }
    }
}
"""


def check(iso):
    profile=next(p for p in rta_profile.catalog() if p['size']==iso.stat().st_size)
    game=profile['game']
    boot=ENGINE/'games'/game/'disc'/profile['boot']
    rta_profile.verify_boot(profile,boot)
    cache=ROOT/'.rta-build/win32'
    tree=json.loads((cache/(game+'.json')).read_bytes())['dir']
    if not re.fullmatch(r'b-[a-z0-9_]{8}',tree):
        raise ValueError('Invalid build cache pointer')
    build=cache/tree/'build'/('native-'+game)
    # Link the same objects as ps2run, substituting only the test entry point.
    ninja=(build/'build.ninja').read_text()
    libs=re.findall(r'^  LINK_LIBRARIES = (.*)$',ninja,re.M)[-1].split()
    host=[p for p in (build/'CMakeFiles/ps2run.dir/host').glob('*.cpp.obj')
          if p.name!='main.cpp.obj']
    compiler=ENGINE/'tools/portable/llvm-mingw/bin/clang++.exe'
    with tempfile.TemporaryDirectory() as tmp:
        exe=Path(tmp)/'armor.exe'
        src=Path(tmp)/'armor.cpp'
        src.write_text(PROBE)
        subprocess.run([compiler,'-std=c++20','-mavx2','-O2','-static','-I',ENGINE/'runtime/include',
                        src,*host,build/'libps2game.a',*libs,'-lwinmm','-o',exe],check=True)
        c=preview.content
        items={}
        for i,(base,mask) in enumerate([(15,127),(549,17),(175,4),(240,64),(127,127),(434,17)]):
            uid=f'test.armor{i}'
            extra=dict(element='fire',min=2,max=5) if i==1 else {}
            items[uid]=c.advanced(dict(id=uid,type=c.family(base),base=c.BASES[base],rarity='rare',
                requirements={'level':10},lootBP=0,shopBP=0,classMask=mask,**extra),{})
        names=dict.fromkeys(items,"Warden's Guard, Mk II")
        content=b'1|'+c.weapon_rows(items,names)+c.merchant_rows([(0,i,100,1) for i in range(len(items))],items)
        gameplay,titles=c.split_names(content)
        output=subprocess.check_output([exe,boot,'1' if profile['video']=='PAL' else '0'],
                  env=dict(os.environ,PATH=str(build)+os.pathsep+os.environ['PATH'],
                           RTA_CONTENT_V1=gameplay.decode(),RTA_ITEM_NAMES=titles),text=True,timeout=30)

    lib=preview.Library(iso)
    try:
        expected={}
        for i,base in enumerate(preview.content.BASES):
            if preview.content.family(i)=='armor':
                choices=lib.choices(base)
                for race,prefix in enumerate(preview.PREFIXES):
                    expected[i,race]=choices[prefix]
        count=len(expected)
        for line in output.splitlines():
            i,race,name=line.split()
            key,variants=expected.pop((int(i),int(race)))
            if name not in {f'{key}{v}.tex' for v in variants}:
                raise AssertionError((line,key,variants))
        if expected:
            raise AssertionError(f'Missing {len(expected)} lookups')
        print(game,count,'armor lookups passed')
    finally:
        lib.disc.file.close()


if __name__=='__main__':
    check(Path(sys.argv[1]).resolve())
