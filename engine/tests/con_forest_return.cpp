// Pass faydark.bin from a local CON build. Exercise split disc reads.
#include "ps2/rta_campaign.hpp"
#include <cassert>
#include <fstream>

int main(int argc,char** argv){
    assert(argc==2);
    ps2::campaign::Entry game;
    game.forestOffset=2048;
    game.forest.resize(1543668);
    std::ifstream file(argv[1],std::ios::binary);
    file.seekg(4);
    file.read(reinterpret_cast<char*>(game.forest.data()),game.forest.size());
    assert(file);
    auto word=[](const unsigned char* p){unsigned v;std::memcpy(&v,p,4);return v;};
    auto base=game.forest.data();
    unsigned object=0;
    for(unsigned i=0;i<word(base);i++){
        auto e=base+4+i*12;
        if(!std::strcmp(reinterpret_cast<const char*>(base+word(e)),"objects.ob"))object=word(e+4);
    }
    assert(object);
    using Spawn=ps2::campaign::Entry::Spawn;
    auto roster=[&](const unsigned char* data){
        auto src=data+object;
        std::vector<std::pair<std::string,Spawn>> rows;
        unsigned at=8;
        for(unsigned i=0;i<word(src);i++){
            Spawn spawn;
            std::memcpy(spawn.data(),src+at+8,12);
            rows.emplace_back(reinterpret_cast<const char*>(src+word(src+4)+word(src+at)),spawn);
            at+=word(src+at+4)&65535;
        }
        assert(at==word(src+4));
        return rows;
    };
    game.select(true);
    auto expected=roster(base);
    for(auto name:{"goblinsoldier","goblinarcher","goblinrecruit","firebeetle"}){
        auto it=std::find_if(expected.begin(),expected.end(),[&](auto& row){return row.first==name;});
        assert(it!=expected.end());
        game.defeat(game.forestOffset,game.forest.size(),it->second,"fay1");
        game.defeat(game.forestOffset,game.forest.size(),it->second,"fay1");
        expected.erase(it);
    }
    auto read=[&](std::uint64_t level){
        std::vector<unsigned char> result(game.forest.size());
        for(std::size_t at=0;at<result.size();at+=2048)
            game.overlay(level+at,result.data()+at,std::min<std::size_t>(2048,result.size()-at));
        return result;
    };
    assert(roster(read(game.forestOffset).data())==expected);
    // Reused coordinates on a different floor must not inherit kills.
    auto& cave=game.caves[0];
    cave.offset=2000000;
    cave.archive=game.forest;
    assert(read(cave.offset)==game.forest);
    auto original=roster(base);
    auto first=std::find_if(original.begin(),original.end(),[](auto& row){return row.first=="firebeetle";});
    assert(first!=original.end());
    auto spawn=first->second;
    original.erase(first);
    game.defeat(cave.offset,cave.archive.size(),spawn,cave.slot);
    assert(roster(read(cave.offset).data())==original);
    auto& room=game.rooms.emplace_back();
    room.offset=4000000;
    room.archive=game.forest;
    room.onlineArchive=game.forest;
    room.slot="fay2";
    game.defeat(room.offset,room.archive.size(),spawn,room.slot);
    assert(roster(read(room.offset).data())==original);
    game.onlineForest=game.forest;
    game.onlineSimulation=true;
    assert(roster(read(game.forestOffset).data())==expected);
    assert(roster(read(room.offset).data())==original);
    auto saved=game.snapshotDefeats();
    auto resolve=[&](std::string slot){
        return std::pair{slot=="fay1"?game.forestOffset:slot=="fay2"?room.offset:cave.offset,
                         unsigned(game.forest.size())};
    };
    game.clearDefeats();
    game.forestOffset+=2048;
    assert(game.restoreDefeats(*saved,resolve));
    assert(!game.restoreDefeats(saved->substr(0,saved->size()-1),resolve));
    game.entered("fire5");
    assert(roster(read(game.forestOffset).data())==expected);
    assert(roster(read(room.offset).data())==original);
    game.entered("drundar");
    assert(game.snapshotDefeats()->empty());
    game.select(false);
    auto native=[&]{
        auto result=game.forest;
        for(std::size_t at=0;at<result.size();at+=2048){
            game.nativeObjects(cave.offset+at,result.data()+at,std::min<std::size_t>(2048,result.size()-at),
                [&](std::uint64_t start,void* out,std::size_t n){
                    assert(start>=cave.offset && start-cave.offset+n<=game.forest.size());
                    std::memcpy(out,base+(start-cave.offset),n);
                    return n;
                });
        }
        return result;
    };
    assert(native()==game.forest);
    game.defeat(cave.offset,cave.archive.size(),spawn,cave.slot);
    assert(roster(native().data())==original);
    game.clearDefeats();
    assert(native()==game.forest);
    assert(game.restoreDefeats(*saved,resolve));
    assert(roster(native().data())==original);
    assert(game.restoreDefeats("",resolve));
    assert(native()==game.forest);
    std::string packet(0x4bc78,0),history(65000,'x'),received;
    packet[0x320+0x4c3e]=42;
    auto clean=packet;
    assert(ps2::campaign::transferDefeats(packet,history,true));
    assert(packet[0x320+0x4c3e]==42);
    assert(ps2::campaign::transferDefeats(packet,received,false));
    assert(received==history && packet==clean);
    game.select(true);
    assert(read(game.forestOffset)==game.forest);
}
