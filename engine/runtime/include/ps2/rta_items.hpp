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
    unsigned base, loot, shop, tier;
    int price; // -1 uses the native valuation
    // PS2 packed ABGR. Rare uses the game's magic item blue.
    unsigned nameColor() const {
        return tier==1 ? 0x80286822u : tier==2 ? 0x805c2913u : 0x80743364u;
    }
    std::array<Word,8> effects;
};

class Collection {
    struct Offer {unsigned area,index,chance,quantity;};
    std::vector<Variant> variants;
    std::vector<Offer> offers;
    template<std::size_t N>
    static bool numbers(std::string_view row,std::array<unsigned,N> &values){
        for(auto &v:values){
            auto comma=row.find(',');
            if((comma==row.npos)!=(&v==&values.back()))return false;
            auto field=row.substr(0,comma);
            auto limit=field.data()+field.size();
            auto parsed=std::from_chars(field.data(),limit,v);
            if(parsed.ec!=std::errc{} || parsed.ptr!=limit || v>10000)return false;
            if(comma!=row.npos)row.remove_prefix(comma+1);
        }
        return true;
    }
public:
    bool load(std::string_view rows) {
        std::vector<Variant> next;
        auto divider=rows.find('|');
        auto stock=divider==rows.npos?std::string_view{}:rows.substr(divider+1);
        if(divider!=rows.npos && stock.empty())return false;
        rows=rows.substr(0,divider);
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
            auto fields=row.substr(comma+1);
            int price=-1;
            if(!numbers(fields,values)){
                auto split=fields.rfind(',');
                if(split==fields.npos || !numbers(fields.substr(0,split),values))return false;
                auto cost=fields.substr(split+1);
                unsigned amount=0;
                auto end=cost.data()+cost.size();
                auto parsed=std::from_chars(cost.data(),end,amount);
                if(parsed.ec!=std::errc{} || parsed.ptr!=end || amount>9999999)return false;
                price=int(amount);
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
            next.push_back({title,base,loot,shop,tier,price,{35,Word(damage),0,signature,Word(element),Word(low),Word(high),0}});
            if(end==rows.npos)break;
            rows.remove_prefix(end+1);
            if(rows.empty())return false;
        }
        std::vector<Offer> additions;
        unsigned totals[4]{};
        while(!stock.empty()){
            auto end=stock.find(';');
            std::array<unsigned,4> values{};
            if(!numbers(stock.substr(0,end),values))return false;
            auto [area,index,chance,quantity]=values;
            if(area>=4 || index>=next.size() || !chance || chance>100 ||
               !quantity || (totals[area]+=quantity)>4)return false;
            if(!additions.empty()){
                const auto &last=additions.back();
                if(area<last.area || (area==last.area && index<=last.index))return false;
            }
            additions.push_back({area,index,chance,quantity});
            if(end==stock.npos)break;
            stock.remove_prefix(end+1);
            if(stock.empty())return false;
        }
        offers.swap(additions);
        variants.swap(next);
        return true;
    }
    bool hasOffers() const {return !offers.empty();}
    // One chance check per offer, with quantity applied only on success.
    // Do not advance the disc's random state or evict any existing entries.
    template<class Append>
    unsigned restock(unsigned area,unsigned used,std::uint32_t seed,Append append) const {
        for(auto offer:offers){
            if(offer.area!=area || used>=64)continue;
            auto &v=variants[offer.index];
            std::uint32_t ticket=seed^(v.base*0x9e3779b9u)^(offer.index*0x85ebca6bu);
            ticket^=ticket>>16;ticket*=0x7feb352du;ticket^=ticket>>15;
            if(ticket%100>=offer.chance)continue;
            for(unsigned i=0;i<offer.quantity && used<64;++i){
                if(!append(used,v))break;
                ++used;
            }
        }
        return used;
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
