// Run against the output directory of con_entry_assets.py.
#include "ps2/rta_campaign.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>

static void missingLabels(bool pal,bool con){
    ps2::campaign::Entry entry;
    entry.select(con);
    const unsigned ring=pal?0x7cd8a0:0x7caea0,key=0x100000,row=0x120000;
    const unsigned size=0x800000,slot=ring+15*40;
    std::vector<std::uint8_t> ram(size);
    auto lookup=[&](){return entry.missingLabel(ram.data(),size,0,key,slot,pal);};
    std::memcpy(ram.data()+key,"woodelffa1",11);
    std::memcpy(ram.data()+slot,u"NF:woodelffa1",28);
    // The active language has priority even if indexed in another case.
    std::memcpy(ram.data()+ring-4,&row,4);
    std::memcpy(ram.data()+row,"WoodElfFa1",11);
    std::memcpy(ram.data()+row+12,u"Garde",12);
    assert(lookup()==row+12);
    assert(!entry.missingLabel(ram.data(),size,0,key,row+12,pal));
    assert(!entry.missingLabel(ram.data(),size,0,key,slot,!pal));
    assert(!entry.missingLabel(ram.data(),size,0,key,slot+2,pal));
    assert(!entry.missingLabel(ram.data(),slot+39,0,key,slot,pal));
    assert(!entry.missingLabel(ram.data(),size,0,size,slot,pal));
    std::memset(ram.data()+ring-4,0,4);
    assert(!lookup());
    entry.text.resize(16+12+42);
    entry.text[8]=16;entry.text[12]=12+42;
    std::memcpy(entry.text.data()+16,"woodelffa1",11);
    std::memcpy(entry.text.data()+28,u"12345678901234567890",42);
    assert(!lookup()); // too long for a native fallback slot
    ram[slot+40]=0xff;
    std::memcpy(entry.text.data()+28,u"Guard",12);
    assert(lookup()==(con?slot:0u));
    assert(!std::memcmp(ram.data()+slot,con?u"Guard":u"NF:woodelffa1",12));
    assert(ram[slot+40]==0xff && !lookup());
}
int main(int argc, char** argv) {
    for(bool pal:{false,true})for(bool con:{false,true})missingLabels(pal,con);
    std::puts("US/EU missing label recovery, localized precedence and bounds passed");
    if(argc==1)return 0;
    assert(argc==2);
    const std::filesystem::path root(argv[1]);
    std::ifstream manifest(root/"campaign.txt");
    ps2::campaign::Entry entry;
    std::ifstream text(root/"gtext.lmp",std::ios::binary);
    if(text){
        entry.text.assign(std::istreambuf_iterator<char>(text),{});
        entry.select(true);
        std::vector<std::uint8_t> ram(0x800000);
        std::memcpy(ram.data()+16,"woodelffa1",11);
        for(bool pal:{false,true}){
            auto slot=pal?0x7cd8a0:0x7caea0;
            std::memcpy(ram.data()+slot,u"NF:woodelffa1",28);
            assert(entry.missingLabel(ram.data(),unsigned(ram.size()),0,16,slot,pal)==unsigned(slot));
            assert(std::memcmp(ram.data()+slot,u"NF:",6) && ram[slot]);
        }
        std::puts("Mounted guard name recovered on US/EU");
    }
    unsigned pages,checked=0;
    ps2::campaign::CaveFloor room{};
    while(manifest>>room.slot>>room.location>>room.size>>room.worldOffset>>room.worldSize>>pages) {
        std::ifstream file(root/("campaign-"+room.slot+".bin"),std::ios::binary);
        room.archive.resize(room.size);
        file.read(reinterpret_cast<char*>(room.archive.data()),room.size);
        assert(file);
        entry.rooms.push_back(room);
    }
    for(const auto& r:entry.rooms) {
        const auto& b=r.archive;
        auto word=[&](unsigned p){unsigned v;std::memcpy(&v,b.data()+p,4);return v;};
        std::vector<std::uint8_t> ram(512+b.size());
        std::copy(b.begin(),b.end(),ram.begin()+512);
        auto lookup=[&](){return entry.caption(ram.data(),unsigned(ram.size()),512+r.worldOffset,16);};
        for(unsigned i=0;i<word(0);++i) {
            unsigned p=4+12*i;
            if(std::strcmp(reinterpret_cast<const char*>(b.data()+word(p)),"zone.uni"))continue;
            const unsigned start=word(p+4),end=start+word(p+8);
            assert(start>=r.worldOffset && end<=r.worldOffset+r.worldSize);
            for(unsigned j=start;j<end;) {
                unsigned key=j;
                while(b.at(j))++j;
                assert(j>key && j-key<128);
                std::copy(b.begin()+key,b.begin()+j+1,ram.begin()+16);
                j=(j+2)&~1u;
                entry.select(false);
                assert(!lookup());
                entry.select(true);
                assert(lookup()==512+j);
                ram[512+j]^=1;
                assert(!lookup());
                ram[512+j]^=1;
                while(b.at(j)||b.at(j+1))j+=2;
                j+=2;
                ++checked;
            }
        }
    }
    assert(checked);
    std::printf("%u captions passed\n",checked);
}
