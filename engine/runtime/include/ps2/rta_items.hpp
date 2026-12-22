#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace ps2::room::items {
using Word = std::uint16_t;
using Byte = unsigned char;
constexpr unsigned stride=72, count=607;
constexpr Word signature=0x5242; // unused third argument of damageincrease
struct Variant {
    std::string title;
    unsigned base, loot, shop;
    std::array<Word,8> effects;
};

class Collection {
    std::vector<Variant> variants;
public:
    bool load(std::string_view rows) {
        std::vector<Variant> next;
        std::string_view previous;
        while(!rows.empty()){
            auto end=rows.find(';');
            auto row=rows.substr(0,end);
            auto comma=row.find(',');
            auto id=row.substr(0,comma);
            auto dot=id.find('.');
            if(next.size()>=32 || comma==row.npos || dot<1 || dot>31 || id<=previous ||
               id.size()-dot<2 || id.size()-dot>25 ||
               id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.")!=id.npos ||
               id.find('.',dot+1)!=id.npos)return false;
            previous=id;
            std::array<unsigned,8> values{};
            for(auto &v:values){
                row.remove_prefix(comma+1);
                comma=row.find(',');
                if((comma==row.npos)!=(&v==&values.back()))return false;
                auto field=row.substr(0,comma);
                auto limit=field.data()+field.size();
                auto parsed=std::from_chars(field.data(),limit,v);
                if(parsed.ec!=std::errc{} || parsed.ptr!=limit || v>10000)return false;
            }
            auto [base,tier,loot,shop,damage,element,low,high]=values;
            if(base>44 || base==10 || tier<1 || tier>3 || !(loot||shop) ||
               damage<1 || damage>50 || element<21 || element>24 ||
               low<1 || low>high || high>50)return false;
            auto lootTotal=loot, shopTotal=shop;
            for(auto &v:next)if(v.base==base){
                if(v.effects[1]==damage && v.effects[4]==element &&
                   v.effects[5]==low && v.effects[6]==high)return false;
                lootTotal+=v.loot;
                shopTotal+=v.shop;
            }
            if(lootTotal>10000 || shopTotal>10000)return false;
            std::string title;
            for(char c:id.substr(dot+1)){
                if(c=='_')c=' ';
                if((title.empty() || title.back()==' ') && c>='a' && c<='z')c-=32;
                title+=c;
            }
            title+=tier==1?" (Uncommon)":tier==2?" (Rare)":" (Epic)";
            next.push_back({title,base,loot,shop,{35,Word(damage),0,signature,Word(element),Word(low),Word(high),0}});
            if(end==rows.npos)break;
            rows.remove_prefix(end+1);
            if(rows.empty())return false;
        }
        variants.swap(next);
        return true;
    }
    bool empty() const {return variants.empty();}
    static bool marked(const Byte *p){
        Word tag;
        std::memcpy(&tag,p+42,2);
        return tag==signature && p[36]==35 && !p[37];
    }
    const Variant *identify(unsigned base,const Byte *p) const {
        if(marked(p))for(auto &v:variants)
            if(v.base==base && !std::memcmp(p+36,v.effects.data(),16))return &v;
        return nullptr;
    }
    // Preserve the disc's requirements, sockets, model variation, flags and price inputs.
    // Native level restrictions also occupy effect slots. Keep their relative order.
    bool roll(unsigned base,Byte *p,bool merchant,std::uint32_t seed) const {
        if(base>44 || marked(p))return false;
        std::array<Word,8> kept{65535,0,0,0,65535,0,0,0};
        unsigned used=0;
        for(unsigned i=36;i<68;i+=8){
            unsigned effect=p[i]+256u*p[i+1];
            // This is a fresh generator candidate, never owned gear. The named
            // roll supplies its own damage pair in place of random damage affixes.
            if(effect==65535 || effect==35 || (effect>=21 && effect<=24))continue;
            if(used==2)return false;
            std::memcpy(kept.data()+4*used++,p+i,8);
        }
        // Mix the post-roll disc seed without advancing the shared random sequence.
        seed^=base*0x9e3779b9u;
        seed^=seed>>16; seed*=0x7feb352du;
        seed^=seed>>15; seed*=0x846ca68bu;
        unsigned ticket=(seed^(seed>>16))%10000;
        for(auto &v:variants)if(v.base==base){
            unsigned weight=merchant?v.shop:v.loot;
            if(ticket<weight){
                std::memcpy(p+36,v.effects.data(),16);
                std::memcpy(p+52,kept.data(),16);
                return true;
            }
            ticket-=weight;
        }
        return false;
    }
};
}
