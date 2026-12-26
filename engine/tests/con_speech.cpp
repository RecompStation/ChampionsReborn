// Exercise the mounted CUTs and the real mixer without a save or a scene selector.
#include "ps2/rta_speech.hpp"
#include <cassert>
#include <filesystem>
#include <string>

int main(int argc,char** argv){
    assert(argc==2);
    const std::filesystem::path root(argv[1]);
    std::ifstream manifest(root/"campaign.txt");
    std::string slot,room;
    unsigned size,offset,length,pages;
    while(manifest>>slot>>room>>size>>offset>>length>>pages)
        if(room=="actintro")break;
    assert(room=="actintro");
    std::vector<std::uint8_t> ram(0x1000000);
    constexpr unsigned base=0x100000;
    assert(size<=ram.size()-base);
    std::ifstream file(root/("campaign-"+slot+".bin"),std::ios::binary);
    assert(file.read(reinterpret_cast<char*>(ram.data()+base),size));
    auto word=[&](unsigned at){
        unsigned v;
        std::memcpy(&v,ram.data()+at,4);
        return v;
    };
    auto put=[&](unsigned at,unsigned value){std::memcpy(ram.data()+at,&value,4);};
    for(bool pal:{false,true}){
        ps2::campaign::Speech s;
        assert(s.load(std::ifstream(root/"speech.bin",std::ios::binary),pal));
        assert(s.narrations==7);
        unsigned seen=0;
        for(unsigned i=0;i<word(base);++i){
            unsigned entry=base+4+12*i;
            std::string key(reinterpret_cast<char*>(ram.data()+base+word(entry)));
            if(!key.ends_with(".cut"))continue;
            unsigned cut=base+word(entry+4),events=cut+word(cut+4);
            put(s.cutSlot+4,cut);
            unsigned cursor=0;
            while(cursor<word(cut+8) && word(events+20*cursor+4)!=0xff9d)++cursor;
            assert(cursor+1<word(cut+8));
            put(s.cutSlot+0x1c,cursor+1);
            s.update(ram.data(),ram.size(),true);
            unsigned id=s.command.load()&65535;
            assert(id && id<=7 && !(seen&(1u<<id)));
            seen|=1u<<id;
            bool left=false,right=false;
            for(unsigned n=0;n<s.clips[id-1].samples && !(left && right);++n){
                champions::platform::StereoMix mix;
                s.audio(mix);
                left|=mix.left!=0;
                right|=mix.right!=0;
            }
            assert(left && right);
            s.update(ram.data(),ram.size(),false);
            champions::platform::StereoMix mix;
            s.audio(mix);
            assert(!mix.left && !mix.right && !s.current);
        }
        assert(seen==254);
    }
    std::puts("All seven stereo CUTs passed on both host layouts");
}
