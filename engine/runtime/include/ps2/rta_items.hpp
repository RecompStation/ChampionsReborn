#pragma once
#include <array>
#include <algorithm>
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
constexpr bool weaponBaseId(unsigned b){
    return (b<=121 && b!=10) || (b>=549 && b<=562);
}
constexpr bool enhancement(unsigned b){
    return (b>=330 && b<=413) || (b>=470 && b<=528);
}
constexpr bool supportedBase(unsigned b){
    return b<=562 || b==606;
}
constexpr unsigned offerUnits(unsigned b){
    return b==10?20u:(b>=414 && b<=433?40u:1u);
}
constexpr bool projectile(unsigned b){
    return b==10 || (b>=122 && b<=126) || (b>=414 && b<=433) || b==606;
}
constexpr Word signature=0x5242; // unused third argument of damageincrease
constexpr Word extendedSignature=0x5243;
struct SetBonus {
    unsigned pieces,stat,amount;
    bool operator==(const SetBonus &) const = default;
};
struct Variant {
    std::string title;
    unsigned base, loot, shop, tier;
    int price; // -1 uses the native valuation
    // PS2 packed ABGR. Rare uses the game's magic item blue.
    unsigned nameColor() const {
        if(colorOverride)return colorOverride;
        if(tier==7)return 0x80808080u;
        if(tier==4)return 0x800e4280u;
        if(tier==5)return 0x80004444u; // Native special item yellow
        if(tier==6)return 0x80687020u;
        return tier==1 ? 0x80286822u : tier==2 ? 0x805c2913u : 0x80743364u;
    }
    std::array<Word,16> effects{};
    unsigned group{};
    std::string setTitle;
    std::string assetId{};
    unsigned colorOverride{};
    std::vector<SetBonus> bonuses;
    bool addBonus(unsigned n,unsigned k,unsigned value){
        if(n<2 || n>17 || k<7 || k>10 || !value || value>50)return false;
        if(!bonuses.empty()){
            auto last=bonuses.back();
            if(n<last.pieces || (n==last.pieces && k<=last.stat))return false;
        }
        bonuses.push_back({n,k,value});
        return true;
    }
    std::array<unsigned,3> areas{};
    unsigned classMask{}; // zero preserves the native rules in earlier packs
    unsigned bag() const {return weaponBaseId(base) || projectile(base)?0u:((base>=307 && base<=329) || enhancement(base)?2u:1u);}
    bool potion() const {return (base>=307 && base<=324) || base==329;}
    bool advanced() const {return effects[3]==extendedSignature;}
    bool allowed(unsigned area) const {
        return !areas[0] || (area && (area==areas[0] || area==areas[1] || area==areas[2]));
    }
};

class Collection {
    struct Offer {unsigned area,index,chance,quantity,units;};
    std::vector<Variant> variants;
    std::vector<Offer> offers;
    bool sets=false;
    template<std::size_t N>
    static bool numbers(std::string_view row,std::array<unsigned,N> &values){
        for(auto &v:values){
            auto comma=row.find(',');
            if((comma==row.npos)!=(&v==&values.back()))return false;
            auto field=row.substr(0,comma);
            auto limit=field.data()+field.size();
            auto parsed=std::from_chars(field.data(),limit,v);
            if(parsed.ec!=std::errc{} || parsed.ptr!=limit || (N<21 && v>10000))return false;
            if(comma!=row.npos)row.remove_prefix(comma+1);
        }
        return true;
    }
    template<std::size_t N>
    static bool extended(std::string_view fields,Variant &v,bool padded=false){
        std::array<unsigned,N> a{};
        if(!numbers(fields,a))return false;
        auto b=a[0];
        if constexpr(N==22 || N==25)if(!padded || a.back()){
            bool gear=weaponBaseId(b) || (b>=127 && b<=306) || (b>=434 && b<=469) || (b>=529 && b<=548);
            if(!gear || !a.back() || a.back()>65535 || (a.back()>127 && !(a.back()&128)))return false;
            v.classMask=a.back();
        }
        if(!supportedBase(b) || !a[1] || a[1]>7 ||
           a[2]>10000 || a[3]>10000 || a[4]>10000000 || !a[5] || a[5]>65535)return false;
        v.base=b; v.tier=a[1]; v.loot=a[2]; v.shop=a[3]; v.price=int(a[4])-1;
        v.group=a[6];
        if(v.group){
            if(!v.addBonus(a[7],a[8],a[9]))return false;
        }else if(a[7] || a[8] || a[9] || v.tier==6 || padded || !v.setTitle.empty())return false;
        for(unsigned i=0;i<3;++i){
            v.areas[i]=a[10+i];
            if(v.areas[i] && (!v.loot || (i && (!v.areas[i-1] || v.areas[i-1]>=v.areas[i]))))return false;
        }
        if((v.potion() || enhancement(b)) && (v.group || a[13]!=14 || a[15]!=65535))return false;
        if(enhancement(b) && a[14]!=1)return false;
        for(unsigned i=0;i<4;++i){
            auto k=a[13+2*i], n=a[14+2*i];
            if(v.classMask && k==19)return false;
            if(k==65535){
                if(!i || n)return false;
            }else if((i && k<=a[11+2*i]) || (k>20 && k!=29 && k!=30 && k!=35) ||
                     (k==19 ? (!n || n>7) : (!n || n>((k>=14 && k<=18)?255u:50u))))return false;
            v.effects[4*i]=Word(k);
            v.effects[4*i+1]=Word(n);
        }
        if constexpr(N==24 || N==25)if(!padded || a[21] || a[22] || a[23]){
            // Leave the first modifier's spare words available for the item identity.
            if(!weaponBaseId(b) || a[21]<21 || a[21]>24 || !a[22] || a[22]>a[23] ||
               a[23]>50 || v.effects[12]!=65535)return false;
            unsigned slot=4;
            while(v.effects[slot]!=65535)slot+=4;
            v.effects[slot]=Word(a[21]);
            v.effects[slot+1]=Word(a[22]);
            v.effects[slot+2]=Word(a[23]);
        }
        v.effects[2]=Word(a[5]);
        v.effects[3]=extendedSignature;
        return true;
    }
    static bool decodeTitle(std::string_view hex,std::string &title){
        if(hex.empty() || hex.size()>80 || hex.size()%2)return false;
        for(;!hex.empty();hex.remove_prefix(2)){
            unsigned ch=0;
            auto result=std::from_chars(hex.data(),hex.data()+2,ch,16);
            if(result.ec!=std::errc{} || result.ptr!=hex.data()+2 || ch<32 || ch>126)return false;
            title+=char(ch);
        }
        return title.front()!=' ' && title.back()!=' ';
    }
    // Additional triples follow the fixed 25-field row, with zeros for absent options.
    static bool multiBonus(std::string_view fields,Variant &v){
        auto take=[&](unsigned count){
            std::size_t pos=0;
            while(count--){
                pos=fields.find(',',pos);
                if(pos==fields.npos)break;
                ++pos;
            }
            auto part=fields.substr(0,pos==fields.npos?pos:pos-1);
            fields=pos==fields.npos?std::string_view{}:fields.substr(pos);
            return part;
        };
        if(!extended<25>(take(25),v,true))return false;
        do{
            std::array<unsigned,3> b{};
            if(!numbers(take(3),b) || !v.addBonus(b[0],b[1],b[2]))return false;
        }while(!fields.empty());
        return true;
    }
public:
    bool load(std::string_view rows,std::string_view names={}) {
        std::vector<Variant> next;
        auto divider=rows.find('|');
        auto stock=divider==rows.npos?std::string_view{}:rows.substr(divider+1);
        if(divider!=rows.npos && stock.empty())return false;
        rows=rows.substr(0,divider);
        if(!names.empty() && (names.front()==',' || names.back()==',' || names.find(",,")!=names.npos ||
           std::count(names.begin(),names.end(),',')!=std::count(rows.begin(),rows.end(),';')))return false;
        std::string_view previous;
        while(!rows.empty()){
            auto end=rows.find(';');
            auto row=rows.substr(0,end);
            auto comma=row.find(',');
            auto id=row.substr(0,comma);
            auto dot=id.find('.');
            if(next.size()>=96 || comma==row.npos || dot<1 || dot>31 || id<=previous ||
               id.size()-dot<2 || id.size()-dot>25 ||
               id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.")!=id.npos ||
               id.find('.',dot+1)!=id.npos)return false;
            previous=id;
            std::array<unsigned,8> values{};
            auto fields=row.substr(comma+1);
            std::string title;
            // Local presentation data follows the canonical item order. It cannot change item fields.
            auto sep=names.find(',');
            auto hex=names.substr(0,sep);
            names=sep==names.npos?std::string_view{}:names.substr(sep+1);
            std::string setTitle;
            unsigned color=0;
            if(auto hash=hex.find('#');hash!=hex.npos){
                auto rgb=hex.substr(hash+1);
                hex=hex.substr(0,hash);
                if(hex.empty() || rgb.size()!=6)return false;
                unsigned value=0;
                auto end=rgb.data()+rgb.size();
                auto parsed=std::from_chars(rgb.data(),end,value,16);
                if(parsed.ec!=std::errc{} || parsed.ptr!=end)return false;
                // GS channels use 0x80 for full intensity, with red in the low byte.
                auto channel=[&](unsigned shift){return (((value>>shift)&255)+1)/2;};
                color=0x80000000u | channel(16) | (channel(8)<<8) | (channel(0)<<16);
            }
            auto colon=hex.find(':');
            if(colon!=hex.npos){
                if(!colon || !decodeTitle(hex.substr(colon+1),setTitle))return false;
                hex=hex.substr(0,colon);
            }
            if(!hex.empty() && hex!="-"){
                if(!decodeTitle(hex,title))return false;
            }else for(char c:id.substr(dot+1)){
                if(c=='_')c=' ';
                if((title.empty() || title.back()==' ') && c>='a' && c<='z')c-=32;
                title+=c;
            }
            auto commas=std::count(fields.begin(),fields.end(),',');
            if(!setTitle.empty() && commas<20)return false;
            bool multi=commas>=27 && commas<=213 && commas%3==0;
            if(commas==20 || commas==21 || commas==23 || commas==24 || multi){
                Variant v{};
                v.title=title;
                v.setTitle=setTitle;
                if(!(commas==20?extended<21>(fields,v):commas==21?extended<22>(fields,v):
                     commas==23?extended<24>(fields,v):multi?multiBonus(fields,v):extended<25>(fields,v)))return false;
                unsigned loot=v.loot,shop=v.shop;
                for(auto &other:next){
                    if(other.advanced() && v.effects[2]==other.effects[2])return false;
                    if(v.group && v.group==other.group && (v.bonuses!=other.bonuses || v.setTitle!=other.setTitle))return false;
                    if(other.base==v.base){loot+=other.loot;shop+=other.shop;}
                }
                if(loot>10000 || shop>10000)return false;
                next.push_back(v);
            }else{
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
                if(!weaponBaseId(base) || tier<1 || tier==6 || tier>7 || !(loot||shop) ||
                   damage<1 || damage>50 || element<21 || element>24 ||
                   low<1 || low>high || high>50)return false;
                auto lootTotal=loot, shopTotal=shop;
                for(auto &v:next)if(v.base==base){
                    if(!v.advanced() && v.effects[1]==damage && v.effects[4]==element &&
                       v.effects[5]==low && v.effects[6]==high)return false;
                    lootTotal+=v.loot;
                    shopTotal+=v.shop;
                }
                if(lootTotal>10000 || shopTotal>10000)return false;
                next.push_back({title,base,loot,shop,tier,price,{35,Word(damage),0,signature,Word(element),Word(low),Word(high),0,65535,0,0,0,65535,0,0,0}});
            }
            next.back().assetId=id;
            next.back().colorOverride=color;
            if(end==rows.npos)break;
            rows.remove_prefix(end+1);
            if(rows.empty())return false;
        }
        std::vector<Offer> additions;
        for(auto &v:next)if(v.group && std::count_if(next.begin(),next.end(),
            [&](const Variant &w){return w.group==v.group;})<v.bonuses.back().pieces)return false;
        unsigned totals[4][3]{};
        while(!stock.empty()){
            auto end=stock.find(';');
            auto row=stock.substr(0,end);
            std::array<unsigned,5> values{};
            if(!numbers(row,values)){
                std::array<unsigned,4> single{};
                if(!numbers(row,single))return false;
                std::copy(single.begin(),single.end(),values.begin());
                values[4]=1;
            }
            auto [area,index,chance,quantity,units]=values;
            if(area>=4 || index>=next.size() || !chance || chance>100 ||
               !units || units>offerUnits(next[index].base) ||
               !quantity || (totals[area][next[index].bag()]+=quantity)>4)return false;
            if(!additions.empty()){
                const auto &last=additions.back();
                if(area<last.area || (area==last.area && index<=last.index))return false;
            }
            additions.push_back({area,index,chance,quantity,units});
            if(end==stock.npos)break;
            stock.remove_prefix(end+1);
            if(stock.empty())return false;
        }
        offers.swap(additions);
        variants.swap(next);
        sets=std::any_of(variants.begin(),variants.end(),[](auto &v){return v.group!=0;});
        return true;
    }
    bool hasSets() const {return sets;}
    bool hasOffers() const {return !offers.empty();}
    // One chance check per offer, with quantity applied only on success.
    // Do not advance the disc's random state or evict any existing entries.
    template<class Append>
    unsigned restock(unsigned area,unsigned used,std::uint32_t seed,Append append,unsigned bag=0) const {
        for(auto offer:offers){
            if(offer.area!=area || used>=64)continue;
            auto &v=variants[offer.index];
            if(v.bag()!=bag)continue;
            std::uint32_t ticket=seed^(v.base*0x9e3779b9u)^(offer.index*0x85ebca6bu);
            ticket^=ticket>>16;ticket*=0x7feb352du;ticket^=ticket>>15;
            if(ticket%100>=offer.chance)continue;
            for(unsigned i=0;i<offer.quantity && used<64;++i){
                if(!append(used,v,offer.units))break;
                ++used;
            }
        }
        return used;
    }
    bool applyStartingItem(unsigned variant,unsigned base,Byte *item) const {
        if(!variant || variant>variants.size() || variants[variant-1].base!=base)return false;
        std::memcpy(item+36,variants[variant-1].effects.data(),32);
        return true;
    }
    unsigned position(const Variant *v) const {return unsigned(v-variants.data());}
    bool empty() const {return variants.empty();}
    static bool marked(const Byte *p){
        Word tag;
        std::memcpy(&tag,p+42,2);
        return (tag==signature && p[36]==35 && !p[37]) || (tag==extendedSignature && p[36]<=35 && !p[37]);
    }
    const Variant *identify(unsigned base,const Byte *p) const {
        if(marked(p))for(auto &v:variants)
            if(v.base==base && !std::memcmp(p+36,v.effects.data(),v.advanced()?32:16))return &v;
        return nullptr;
    }
    // Native merging already checks the definition, flags and materials.
    // Keep distinct custom effects separate and avoid wrapping the 16-bit count.
    bool separate(unsigned base,const Byte *a,const Byte *b) const {
        if(unsigned(a[4]+256*a[5])+unsigned(b[4]+256*b[5])>65535)return true;
        if(!marked(a) && !marked(b))return false;
        const auto *v=identify(base,a);
        return !v || v!=identify(base,b);
    }
    using Gear=std::array<const Variant*,17>;
    static unsigned worn(const Gear &gear,unsigned group){
        unsigned count=0;
        for(auto it=gear.begin();it!=gear.end();++it)
            if(*it && (*it)->group==group && std::find(gear.begin(),it,*it)==it)++count;
        return count;
    }
    template<class Visit>
    void setMembers(const Variant &piece,const Gear &gear,Visit visit) const {
        if(piece.group)for(auto &v:variants)if(v.group==piece.group)
            visit(v,std::find(gear.begin(),gear.end(),&v)!=gear.end());
    }
    template<class Apply>
    static void bonuses(const Gear &gear,Apply apply){
        for(unsigned i=0;i<gear.size();++i){
            auto v=gear[i];
            if(!v || !v->group)continue;
            if(std::any_of(gear.begin(),gear.begin()+i,[&](auto w){return w && w->group==v->group;}))continue;
            unsigned count=worn(gear,v->group);
            for(auto b:v->bonuses)if(count>=b.pieces)apply(b.stat,b.amount);
        }
    }
    // Preserve the disc's requirements, sockets, model variation, flags and price inputs.
    // Native level restrictions also occupy effect slots. Keep their relative order.
    bool roll(unsigned base,Byte *p,bool merchant,std::uint32_t seed,unsigned area=0) const {
        if(!supportedBase(base) || marked(p))return false;
        std::array<Word,8> kept{65535,0,0,0,65535,0,0,0};
        unsigned used=0;
        for(unsigned i=36;i<68;i+=8){
            unsigned effect=p[i]+256u*p[i+1];
            // This is a fresh generator candidate, never owned gear. The named
            // roll supplies its own damage pair in place of random damage affixes.
            if(effect==65535 || effect==35 || (effect>=21 && effect<=24))continue;
            if(used==2){++used;break;}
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
                if(!merchant && !v.allowed(area))return false;
                if(v.advanced()){
                    // Never lower an existing restriction on a fresh native roll.
                    for(unsigned i=36;i<68;i+=8){
                        unsigned k=p[i]+256u*p[i+1];
                        if(k<14 || k>19)continue;
                        if(k==19 && v.classMask)continue;
                        unsigned n=p[i+2]+256u*p[i+3],j=0;
                        while(j<16 && v.effects[j]!=k)j+=4;
                        if(j==16 || (k==19 ? v.effects[j+1]!=n : v.effects[j+1]<n))return false;
                    }
                    std::memcpy(p+36,v.effects.data(),32);
                    return true;
                }
                if(used>2)return false;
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
