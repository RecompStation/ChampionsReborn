#include "ps2/rta_pack_art.hpp"
#include "ps2/rta_items.hpp"
#include "ps2/rta_skills.hpp"
#include <cassert>
#include <sstream>

int main(){
    using namespace ps2;
    art::Entry armor;
    armor.b.resize(40+3*24);
    armor.b[0]=5;
    assert(armor.decode()); // Legacy joint words
    armor.b[60]=63;
    armor.b[61]=std::uint8_t(-127);
    assert(armor.decode());
    armor.b[60]=64;
    assert(!armor.decode());
    armor.b[60]=0;
    armor.b[61]=1;
    assert(!armor.decode());
    auto profile=skills::registry().profile(8);
    assert(profile && profile->assetId=="spellblade.spellblade");
    auto portrait=art::get(profile->assetId,"portrait",2);
    assert(portrait && portrait->w==2 && portrait->h==1);
    auto skill=skills::registry().find(102);
    assert(skill && art::get(skill->id,"icon",0));
    auto payload=std::string_view(std::getenv("RTA_CONTENT_V1"));
    payload=payload.substr(0,payload.find('~'));
    room::items::Collection items;
    assert(items.load(payload.substr(payload.find('|',2)+1)));
    bool found=false;
    for(unsigned area=0;area<65536 && !found;area++)items.restock(area,0,1,[&](unsigned,const auto& item,unsigned){
        if(item.assetId!="vanguard.dawnstrike")return true;
        auto weapon=art::get(item.assetId,"model",3);
        assert(weapon && weapon->f(64)==10.f && art::byId(weapon->id)==weapon);
        assert(art::get(item.assetId,"texture",1)->pixels[0][0]==255);
        found=true;return true;
    });
    assert(found);
    art::trigger(skill->id,0,"cast",0,0,0);
    unsigned count=0;
    art::particles([&](auto...){++count;});
    assert(count==3);
    struct Pose {unsigned count=1;float bones[64][16]{};} pose;
    for(unsigned i=0;i<4;i++)pose.bones[0][5*i]=1;
    art::clips[0].start=art::now()-.5;
    assert(art::animate(pose,0));
    assert(std::abs(pose.bones[0][12]-.5f)<.05f);
    // Exercise the mixer with scalar sentinels and no audio device.
    struct Mix {
        int l{},r{},calls{};
        void add(int x,int y){l=x;r=y;++calls;}
    } mix;
    art::Entry sound;
    sound.b.resize(52);
    sound.b[0]=8;
    auto put=[&](unsigned pos,auto value){std::memcpy(sound.b.data()+pos,&value,sizeof value);};
    put(32,.5f);put(40,24000u);put(44,2u);
    put(48,int16_t(200));put(50,int16_t(-100));
    assert(sound.decode());
    art::play(&sound);
    for(int i=0;i<3;i++)art::audio(mix);
    assert(mix.calls==2 && mix.l==100 && mix.r==-50);
    put(40,48000u);put(44,1u);
    assert(sound.decode());
    art::play(&sound);
    art::audio(mix);
    assert(mix.l==100 && mix.r==100);
    art::audio(mix);art::audio(mix);
    assert(mix.calls==4 && mix.l==-50 && mix.r==-50);
    put(44,3u);
    assert(!sound.decode());
    std::istringstream invalid("RBA1bad");
    assert(art::read(invalid).empty());
}
