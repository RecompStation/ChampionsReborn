// Run against a prepared campaign folder. No audio or save files are written.
#include "ps2/rta_con_music.hpp"
#include <cassert>
#include <filesystem>
#include <set>

int main(int argc,char** argv){
    assert(argc==2);
    auto path=std::filesystem::path(argv[1])/"music.bin";
    ps2::campaign::LevelMusic player;
    assert(player.load(std::ifstream(path,std::ios::binary)));
    std::ifstream file(path,std::ios::binary);
    std::uint32_t count{};
    file.seekg(4);
    assert(file.read(reinterpret_cast<char*>(&count),4));
    std::set<std::uint64_t> slots;
    for(unsigned i=0;i<count;++i){
        std::uint64_t slot{};
        assert(file.read(reinterpret_cast<char*>(&slot),8));
        slots.insert(slot);
        file.seekg(8,std::ios::cur);
    }
    assert(slots.size()==58 && count==63);
    constexpr std::uint64_t hub=0x627568;
    assert(slots.contains(hub));
    std::int16_t samples[2048]{};
    auto audible=[&](unsigned batches){
        bool left=false,right=false;
        for(unsigned i=0;i<batches;++i){
            std::fill_n(samples,2048,0);
            player.render(samples);
            for(unsigned j=0;j<2048;j+=2){
                left|=samples[j]!=0;
                right|=samples[j+1]!=0;
            }
        }
        return left && right;
    };
    auto silent=[&]{
        std::fill_n(samples,2048,0);
        player.render(samples);
        assert(std::all_of(samples,samples+2048,[](auto v){return !v;}));
    };
    silent();
    for(auto slot:slots){
        player.select(slot);
        assert(audible(240));
    }
    player.select(hub);
    // More frames than both compressed hub tracks combined.
    assert(audible(9600));
    assert(audible(240));
    player.select(0);
    silent();
    player.select(hub);
    assert(audible(240));
    player.stop();
    silent();
    std::puts("Verified 58 stereo playlists, looping, unmapped areas and stop");
}
