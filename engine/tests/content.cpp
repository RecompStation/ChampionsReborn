#include "ps2/content.hpp"
#include "ps2/rta_items.hpp"
#include <cassert>
using namespace ps2::room::items;
static void rarityColors(){
    Variant v{};
    unsigned expected[]={0,0x80286822,0x805c2913,0x80743364,0x800e4280,0x80004444,0x80687020,0x80808080};
    for(unsigned i=1;i<=7;i++){v.tier=i;assert(v.nameColor()==expected[i]);}
    Collection test;
    constexpr auto simple="demo.test,15,7,100,0,8,21,2,5|0,0,100,1";
    constexpr auto advanced="demo.test,15,7,100,0,0,44,0,0,0,0,0,0,0,7,3,14,4,35,8,65535,0|0,0,100,1";
    for(auto row:{simple,advanced}){
        for(auto name:{"-#abc","-#1234567","-#12345z","#FFFFFF"})assert(!test.load(row,name));
        assert(test.load(row,"54657374#FF8000"));
        assert(test.restock(0,0,1,[](unsigned,const Variant& item,unsigned){
            return item.tier==7 && item.nameColor()==0x80004080 && item.title=="Test";
        })==1);
    }
}
static void weapons(){
    Collection mixed;
    std::string blade="demo.blade,15,2,10000,0,0,44,0,0,0,0,0,0,0,7,3,14,4,35,8,65535,0";
    assert(mixed.load(blade+",21,2,5"));
    std::array<Byte,stride> item{};
    for(unsigned i=36;i<68;i+=8)item[i]=item[i+1]=255;
    assert(mixed.roll(15,item.data(),false,0));
    auto variant=mixed.identify(15,item.data());
    assert(variant && variant->advanced());
    std::array<Byte,stride> starter{};
    assert(!mixed.applyStartingItem(0,15,starter.data()));
    assert(!mixed.applyStartingItem(2,15,starter.data()));
    assert(!mixed.applyStartingItem(1,16,starter.data()));
    assert(mixed.applyStartingItem(1,15,starter.data()));
    assert(mixed.identify(15,starter.data())==variant);
    assert(item[36]==7 && item[38]==3 && item[44]==14 && item[46]==4);
    assert(item[52]==35 && item[54]==8 && item[60]==21 && item[62]==2 && item[64]==5);
    assert(!mixed.load(blade+",21,5,2"));
    assert(!mixed.load(blade+",25,2,5"));
    assert(mixed.load(blade));
    assert(!mixed.identify(15,item.data()));
    assert(mixed.load("demo.bow,15,2,10000,0,0,44,0,0,0,0,0,0,0,35,8,65535,0,65535,0,65535,0,24,1,9"));
    Collection c;
    constexpr auto rows="reborn.emberfang,15,2,3000,2500,8,21,2,5;reborn.sunbrand,15,3,1000,0,9,24,2,6";
    assert(c.load(rows));
    assert(!c.load("reborn.x,10,1,1,1,1,21,1,1"));
    assert(!c.load("reborn.x,1,1,1,1,1,21,2,1"));
    assert(!c.load("a.x,1,1,1,1,1,21,1,1;a.y,1,2,2,2,1,21,1,1"));
    std::array<Byte,stride> original{};
    original[4]=1;
    original[36]=14; original[38]=4;
    for(unsigned i=44;i<68;i+=8)original[i]=original[i+1]=255;
    for(bool shop:{true,false}){
        unsigned hits=0,epic=0;
        for(unsigned seed=0;seed<10000;seed++){
            auto us=original,eu=original;
            us[0]=80; eu[0]=81;
            bool hit=c.roll(15,us.data(),shop,seed);
            assert(c.roll(15,eu.data(),shop,seed)==hit);
            assert(!std::memcmp(us.data()+4,eu.data()+4,68));
            if(!hit)continue;
            ++hits;
            auto saved=us;
            saved[0]=15;
            auto v=c.identify(15,saved.data());
            assert(v && !c.identify(16,saved.data()));
            if(v->title=="Sunbrand")++epic;
            else assert(v->title=="Emberfang");
            assert(saved[52]==14 && saved[54]==4);
            assert(!c.roll(15,saved.data(),shop,seed));
            saved[38]++;
            assert(!c.identify(15,saved.data()));
        }
        assert(shop?(hits>2200 && hits<2800 && !epic):(hits>3700 && hits<4300 && epic>800));
    }
    Collection priced;
    assert(priced.load(std::string(rows)+"|0,0,100,1"));
    auto checkPrice=[&](int expected){
        assert(priced.restock(0,0,1,[&](unsigned,const Variant &v,unsigned){
            assert(v.title=="Emberfang" && v.tier==2 && v.nameColor()==0x805c2913u);
            return v.price==expected;
        })==1);
    };
    checkPrice(-1);
    for(int amount:{0,1,123,9999999}){
        assert(priced.load(std::string(rows).insert(std::string(rows).find(';'),","+std::to_string(amount))+"|0,0,100,1"));
        checkPrice(amount);
    }
    for(auto price:{"-1","","1.5","10000000","0,0"})
        assert(!priced.load(std::string(rows)+","+price));
    Collection shops;
    assert(shops.load(std::string(rows)+"|0,0,100,2;1,1,25,1"));
    for(auto bad:{"4,0,100,1","0,2,100,1","0,0,101,1","0,0,100,0","0,0,100,3;0,1,100,2","0,0,1,1;0,0,1,1"})
        assert(!shops.load(std::string(rows)+"|"+bad));
    unsigned written=0;
    auto add=[&](unsigned slot,const Variant &v,unsigned){
        assert(slot==63 && v.title=="Emberfang");
        ++written;
        return true;
    };
    assert(shops.restock(0,63,1,add)==64);
    assert(shops.restock(0,64,1,add)==64);
    assert(shops.restock(2,20,1,add)==20 && written==1);
    auto accept=[](unsigned,const Variant &,unsigned){return true;};
    assert(shops.restock(0,20,1,accept)==22);
    unsigned successes=0;
    for(unsigned seed=0;seed<10000;++seed){
        unsigned count=shops.restock(1,20,seed,accept);
        assert(count==shops.restock(1,20,seed,accept));
        successes+=count-20;
    }
    assert(successes>2200 && successes<2800);
    auto candidate=original;
    candidate[44]=35;candidate[45]=0;
    candidate[46]=231;candidate[47]=255;
    candidate[52]=24;candidate[53]=0;
    candidate[60]=13;candidate[61]=0;
    Collection certain;
    assert(certain.load("reborn.emberfang,15,2,10000,10000,8,21,2,5"));
    assert(certain.roll(15,candidate.data(),true,1));
    assert(candidate[36]==35 && candidate[38]==8 && candidate[44]==21);
    assert(candidate[52]==14 && candidate[60]==13);
    assert(!certain.roll(15,candidate.data(),true,1));
    original[44]=2; original[52]=3;
    assert(!c.roll(15,original.data(),false,0));
}
static void projectiles(){
    for(unsigned base=0;base<count;++base){
        if(!(base==10 || (base>=122 && base<=126) || (base>=414 && base<=433) || base==606))continue;
        unsigned batch=base==10?20:(base>=414 && base<=433?40:1);
        Collection c;
        auto row=std::to_string(base)+",2,10000,0,1,3,0,0,0,0,0,0,0,9,2,14,1,65535,0,65535,0";
        auto stock="v.a,"+row+"|0,0,100,2,";
        assert(!c.load(stock+"0"));
        assert(!c.load(stock+std::to_string(batch+1)));
        assert(c.load(stock+std::to_string(batch)));
        auto write=[&](unsigned,const Variant& v,unsigned units){return units==batch && v.bag()==0;};
        assert(c.restock(0,0,1,write)==2);
        std::array<Byte,stride> plain{};
        plain[4]=batch;
        for(unsigned i=36;i<68;i+=8)plain[i]=plain[i+1]=255;
        auto a=plain;
        assert(c.roll(base,a.data(),false,0) && a[4]==batch);
        auto b=a;
        b[4]=1;
        assert(!c.separate(base,a.data(),b.data()));
        assert(c.separate(base,a.data(),plain.data()));
        assert(c.separate(base,plain.data(),a.data()));
        b[38]++;
        assert(c.separate(base,a.data(),b.data()));
        b=a;b[4]=b[5]=255;
        assert(c.separate(base,a.data(),b.data()));
    }
}
static void equipment(){
    for(unsigned base=330;base<607;++base){
        Collection stock;
        bool weapon=base>=549 && base<=562;
        bool component=(base<=413 || (base>=470 && base<=528));
        if(component){
            Collection invalid;
            assert(!invalid.load("v.gear,"+std::to_string(base)+
                ",2,10000,0,1,3,0,0,0,0,0,0,0,9,2,14,1,65535,0,65535,0"));
        }
        bool supported=base<=562 || base==606;
        bool loaded=stock.load("v.gear,"+std::to_string(base)+
            ",2,10000,0,1,3,0,0,0,0,0,0,0,"+(component?"14,1,65535,0":"9,2,14,1")+
            ",65535,0,65535,0|0,0,100,1");
        assert(loaded==supported);
        if(!supported)continue;
        auto append=[&](unsigned,const Variant &v,unsigned){return v.base==base && !v.potion();};
        bool hand=weapon || projectile(base);
        assert(stock.restock(0,0,1,append,hand?0:component?2:1)==1);
        assert(stock.restock(0,0,1,append,hand?1:0)==0);
        std::array<Byte,stride> item{};
        for(unsigned i=36;i<68;i+=8)item[i]=item[i+1]=255;
        assert(stock.roll(base,item.data(),false,0));
        assert(stock.identify(base,item.data()));
        Collection elemental;
        assert(elemental.load("v.blade,"+std::to_string(base)+",2,100,0,1,21,1,2")==weapon);
    }
    Collection c;
    assert(c.load("v.boots,176,6,10000,0,1,3,12,2,10,6,123,0,0,9,2,14,1,65535,0,65535,0;"
                  "v.coat,175,6,0,0,0,8,12,2,10,6,0,0,0,5,12,14,1,65535,0,65535,0;"
                  "v.tonic,308,2,0,0,1,9,0,0,0,0,0,0,0,14,1,65535,0,65535,0,65535,0"
                  "|0,0,100,1;0,1,100,1;0,2,100,1"));
    std::array<Byte,stride> a{};
    for(unsigned i=36;i<68;i+=8)a[i]=a[i+1]=255;
    assert(!c.roll(176,a.data(),false,0,122));
    auto restricted=a;
    restricted[36]=14;restricted[37]=0;restricted[38]=4;
    assert(!c.roll(176,restricted.data(),false,0,123));
    assert(c.roll(176,a.data(),false,0,123));
    auto boots=c.identify(176,a.data());
    assert(boots && boots->price==0 && c.hasSets());
    a[62]^=1;
    assert(!c.identify(176,a.data()));
    std::array<const Variant*,17> gear{boots,boots};
    auto checkSet=[&](unsigned count,bool coat){
        unsigned members=0;
        assert(Collection::worn(gear,boots->group)==count);
        c.setMembers(*boots,gear,[&](const Variant &v,bool equipped){
            ++members;
            if(v.title=="Boots")assert(equipped);
            else assert(v.title=="Coat" && equipped==coat);
        });
        assert(members==2);
    };
    checkSet(1,false);
    unsigned bonus=0;
    auto apply=[&](unsigned stat,unsigned n){assert(stat==10);bonus+=n;};
    Collection::bonuses(gear,apply);
    assert(!bonus);
    auto append=[&](unsigned slot,const Variant &v,unsigned){gear[slot]=&v;return true;};
    assert(c.restock(0,0,1,append)==0);
    assert(c.restock(0,2,1,append,1)==4);
    assert(c.restock(0,4,1,append,2)==5 && gear[4]->potion());
    checkSet(2,true);
    Collection::bonuses(gear,apply);
    assert(bonus==6);
    gear[3]=nullptr;
    checkSet(1,false);
    Collection::bonuses(gear,apply);
    assert(bonus==6);

    std::string rows="v.blade,15,6,0,0,1,2,12,2,10,6,0,0,0,9,2,14,1,65535,0,65535,0,21,1,5,3,3,7,8;"
                     "v.boots,176,6,0,0,1,3,12,2,10,6,0,0,0,9,2,14,1,65535,0,65535,0,0,0,0,0,3,7,8;"
                     "v.coat,175,6,0,0,1,8,12,2,10,6,0,0,0,5,12,14,1,65535,0,65535,0,0,0,0,0,3,7,8";
    assert(!c.load(rows+",3,7,9"));
    assert(!c.load(rows+"0"));
    assert(c.load(rows+"|0,0,100,1;0,1,100,1;0,2,100,1","41:4f617468,-:4f617468,-:4f617468"));
    gear={};
    assert(c.restock(0,0,1,append)==1);
    assert(c.restock(0,1,1,append,1)==3);
    assert(gear[0]->title=="A" && gear[0]->classMask==3 && gear[0]->effects[8]==21);
    assert(gear[1]->title=="Boots" && gear[1]->setTitle=="Oath");
    unsigned stamina=0,strength=0;
    auto gain=[&](unsigned stat,unsigned n){(stat==10?stamina:strength)+=n;};
    Collection::bonuses(gear,gain);
    assert(stamina==6 && strength==8);
    gear[2]=gear[1];
    stamina=strength=0;
    Collection::bonuses(gear,gain);
    assert(stamina==6 && !strength);
}
using namespace ps2::content;
int main(){
    rarityColors();
    weapons();
    projectiles();
    equipment();
    Registry rules;
    auto pickup=[&](unsigned n){return rules.apply(Event::pickup,Stat::gold,n,99999999);};
    assert(rules.load("1|") && pickup(100)==100);
    assert(rules.load("1|reborn.test,3,500") && pickup(100)==108);
    assert(rules.load("1|base.a,3,500;reborn.b,-3,0") && pickup(100)==105);
    assert(!rules.load("1|x.a,1,0;x.a,1,0") && pickup(100)==105);
    assert(!rules.load("1|other.b,0,10001"));
    assert(pickup(0)==0 && pickup(99999998)==99999996);
}
