// Run against the output directory of con_entry_assets.py.
#include "ps2/rta_campaign.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>

int main(int argc, char** argv) {
    assert(argc==2);
    const std::filesystem::path root(argv[1]);
    std::ifstream manifest(root/"campaign.txt");
    ps2::campaign::Entry entry;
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
