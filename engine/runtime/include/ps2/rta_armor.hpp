#pragma once
#include "memory.hpp"
#include <string>
#include <string_view>

namespace ps2::armor {
inline constexpr std::string_view families[][2]={
    {"leth","cloth1"},{"chain","cloth2"},{"plate","cloth3"},{"champ","cloth4"}
};
inline constexpr std::string_view prefixes[]={
    "bm_","bf_","wem_","wef_","hem_","hef_","em_","ef_","dem_","def_","vm_","im_"
};
inline constexpr unsigned familyIndex(unsigned race){return race==6 || race==7;}

// EQCACHE uses the body index, independent of class. Preserve the complete
// slot and tier suffix, including the two-digit circlet styles.
inline std::string inventoryKey(unsigned race,std::string_view mesh){
    if(race>=std::size(prefixes))return {};
    for(auto& pair:families)for(auto source:pair){
        if(mesh.starts_with(source)){
            std::string result(prefixes[race]);
            result+=pair[familyIndex(race)];
            result+=mesh.substr(source.size());
            return result;
        }
    }
    return {};
}

// The stack contains an unprefixed mesh name such as cloth1body1.tex.
// Only edit this call's scratch string. Item definitions can be shared by
// several local players with different skeletons.
inline bool fit(unsigned race,unsigned address){
    if(race>=12 || address<32 || address>kRamSize-32)return false;
    char buffer[32];
    unsigned size=0;
    for(;size<sizeof buffer;++size){
        buffer[size]=char(ld8(address+size));
        if(!buffer[size])break;
    }
    if(size==sizeof buffer)return false;
    std::string_view name(buffer,size);
    unsigned target=familyIndex(race);
    for(auto& pair:families){
        auto source=pair[1-target];
        if(!name.starts_with(source))continue;
        auto tail=name.substr(source.size());
        if(tail.size()<6 || !tail.ends_with(".tex"))return false;
        auto part=tail.substr(0,tail.size()-5);
        if(part!="body" && part!="boots" && part!="leggings" && part!="helmet" && part!="gloves")return false;
        char tier=tail[part.size()];
        if(tier<'1' || tier>'4')return false;
        for(char ch:pair[target])st8(address++,ch);
        for(char ch:tail)st8(address++,ch);
        st8(address,0);
        return true;
    }
    return false;
}
}
