// Requested repair uses an entire inventory of settled and airborne drops.
// A delta alone cannot tell a pickup from an object omitted for bandwidth.
namespace dropRecovery {
using namespace worldAuthority;
struct Entry { Drop drop; unsigned placed; };
struct Page {
    unsigned area,tick,last,count;
    Entry rows[512];
};
static Page page;
static_assert(sizeof(Page)<authorityLimit);
static unsigned placedTable(){return regional(0x511c38,0x513e78);}
static bool validPage(unsigned size){
    if(size<16 || page.area!=areaKey || page.tick!=loop.tick || page.count>512 ||
       size!=16+page.count*sizeof(Entry))return false;
    for(unsigned i=0;i<page.count;++i){
        auto row=page.rows[i];
        if(row.placed>1 || !row.drop.serial || row.drop.serial>page.last ||
           !battle::validPosition(row.drop.position) || !decodeItem(row.drop.descriptor))return false;
        for(unsigned j=0;j<i;++j)if(page.rows[j].drop.serial==row.drop.serial)return false;
    }
    return true;
}
static bool exchange(bool host){
    static unsigned char wire[authorityLimit+4];
    unsigned bytes=1;
    if(host){
        page.area=areaKey;page.tick=loop.tick;page.last=worldAuthority::serial;page.count=0;
        for(const auto& item:drops){
            if(!item.object)continue;
            Entry e{};
            if(!sample(item,e.drop))continue;
            e.placed=ld32(item.object+72)==placedTable();
            page.rows[page.count++]=e;
        }
        bytes=16+page.count*sizeof(Entry);
        std::memcpy(wire,&page,bytes);
    }else wire[0]=0;
    if(!++authoritySerial || !callLauncher(22,bytes,areaKey,wire))return false;
    unsigned got;
    std::memcpy(&got,wire+authorityLimit,4);
    if(got>sizeof page || got<16)return false;
    if(host)return got==bytes;
    std::memcpy(&page,wire,got);
    return validPage(got);
}

// Use the same 400-byte placement constructor as a dropped inventory item.
// It owns the model, registration and cleanup. Never copy a host object.
static unsigned place(Drop d){
    if(!decodeItem(d.descriptor))return 0;
    constexpr unsigned top=0x1fff000;
    nativeProbe::Preserve<0x8800> scratch(top-0x8000);
    Cpu c{};c.budget=2000000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    set32(c.r[4],400);
    call(c,regional(0x14fdb8,0x14fda8u),0);
    const auto obj=c.r[2].w[0];
    if(c.pc!=0x100000 || obj<0x100000 || obj>0x2000000-400 || (obj&3))return 0;
    std::memcpy(g_ram+top+16,d.position,12);
    std::memcpy(g_ram+top+32,d.descriptor,72);
    set32(c.r[4],obj);set32(c.r[5],top+16);set32(c.r[6],top+32);set32(c.r[7],0);
    set32(c.r[31],0x100000);
    call(c,regional(0x1590ec,0x1590e0u),0);
    if(c.pc!=0x100000 || ld32(obj+72)!=placedTable() || !itemKey(obj))return 0;
    return obj;
}
static bool retire(unsigned obj){
    // The same local virtual cleanup as 159BA4, without granting the item.
    if(!itemKey(obj))return false;
    const unsigned table=ld32(obj+72);
    const auto entry=ld32(table+12);
    if(entry<0x100000 || entry>=0x400000 || (entry&3) || ld16(table+8))return false;
    constexpr unsigned top=0x1fff000;
    nativeProbe::Preserve<0x8800> scratch(top-0x8000);
    Cpu c{};c.budget=2000000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    set32(c.r[4],obj);set32(c.r[5],3);
    call(c,entry,0);
    if(c.pc!=0x100000)return false;
    forgetLoot(obj);
    return true;
}
static bool restore(unsigned& corrections){
    // Match exact lifetimes first, then repair shifted serials by placement
    // and model. Each local object can satisfy at most one host entry.
    unsigned match[512]{};
    bool used[512]{};
    for(bool exact:{true,false})for(unsigned i=0;i<page.count;++i){
        if(match[i])continue;
        const auto& e=page.rows[i];
        for(unsigned j=0;j<512;++j){
            auto& it=drops[j];
            if(used[j] || !it.object || it.anchor!=e.drop.anchor ||
               (exact && it.serial!=e.drop.serial) ||
               (ld32(it.object+72)==placedTable())!=bool(e.placed))continue;
            Drop here{};
            if(!sample(it,here) || std::memcmp(here.descriptor,e.drop.descriptor,4) ||
               variant(here.descriptor)!=variant(e.drop.descriptor))continue;
            used[j]=true;match[i]=j+1;break;
        }
    }
    for(unsigned j=0;j<512;++j)if(!used[j] && drops[j].object){
        Drop here{};
        if(!sample(drops[j],here))continue; // non-catalogue prop
        if(!retire(drops[j].object))return false;
        ++corrections;
    }
    for(unsigned i=0;i<page.count;++i){
        auto d=page.rows[i].drop;
        Item* slot=nullptr;
        if(match[i])slot=&drops[match[i]-1];
        else{
            // Do not turn a flying drop into a second collectible. Its
            // landing generates a new placed lifetime on the next refresh.
            if(!page.rows[i].placed)continue;
            for(auto& it:drops)if(!it.object){slot=&it;break;}
            if(!slot)return false;
            auto obj=place(d);
            if(!obj)return false;
            *slot={obj,d.serial,d.anchor,0,{}};
            ++corrections;
        }
        if(slot->serial!=d.serial){slot->serial=d.serial;++corrections;}
        // Apply every row, including those beyond the normal 32-row delta.
        if(!decodeItem(d.descriptor))return false;
        updateDrop(slot->object,d);
    }
    worldAuthority::serial=page.last;
    return true;
}
}
