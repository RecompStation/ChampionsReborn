#pragma once
// A skipped cinematic can drain many AI frames inside one scheduler step.
// Keep the relay's replay budget and the normal wire format. Only oversized
// sections use a step-local dictionary keyed by actor. A token carries a
// 10-bit slot and a mask of changed words, including on hash collisions.
namespace decisionBurst {
constexpr unsigned packed=0x80000000u;
template<unsigned Words>
unsigned encode(const void* source,unsigned bytes,unsigned char* out,unsigned capacity){
    static_assert(Words>=2 && Words<=6);
    unsigned rows[1024][Words]{},written=0;
    auto p=static_cast<const unsigned char*>(source);
    while(bytes){
        unsigned row[Words]{};
        unsigned n=std::min(bytes,unsigned(sizeof row));
        std::memcpy(row,p,n);
        unsigned slot=(row[1]*2654435761u ^ row[0]*2246822519u)>>22;
        unsigned short token=slot;
        if(capacity-written<2)return 0;
        auto start=written;written+=2;
        for(unsigned i=0;i<Words;++i)if(rows[slot][i]!=row[i]){
            if(capacity-written<4)return 0;
            token|=1u<<(10+i);
            rows[slot][i]=row[i];
            std::memcpy(out+written,row+i,4);written+=4;
        }
        std::memcpy(out+start,&token,2);
        bytes-=n;p+=n;
    }
    return written;
}
template<unsigned Words>
bool decode(const unsigned char* src,unsigned length,void* dest,unsigned bytes){
    unsigned rows[1024][Words]{};
    auto out=static_cast<unsigned char*>(dest);
    while(bytes){
        if(length<2)return false;
        unsigned short token;
        std::memcpy(&token,src,2);src+=2;length-=2;
        if(unsigned(token)>>(10+Words))return false;
        auto& row=rows[token&1023];
        for(unsigned i=0;i<Words;++i)if(token&(1u<<(10+i))){
            if(length<4)return false;
            std::memcpy(row+i,src,4);src+=4;length-=4;
        }
        unsigned n=std::min(bytes,unsigned(sizeof row));
        std::memcpy(out,row,n);out+=n;bytes-=n;
    }
    return !length;
}
}
// A guest normally reads the transcript in order. Build a secondary
// index only on drift. For repeated calls with the same identity always
// consume the earliest remaining event for that identity. No untrusted
// pointer, allocation or unbounded search is needed on the recovery path.
template<unsigned Capacity> struct DecisionOrder {
    struct Row {unsigned kind,key,offset;};
    Row rows[Capacity];
    unsigned sorted[Capacity],next[Capacity];
    bool taken[Capacity];
    unsigned size,first,base;
    bool indexed;
    void reset(){
        size=first=0;
        indexed=false;
    }
    void add(unsigned kind,unsigned key,unsigned offset){
        taken[size]=false;
        rows[size++]={kind,key,offset};
    }
    static bool less(const Row& a,const Row& b){
        return a.kind!=b.kind?a.kind<b.kind:a.key<b.key;
    }
    unsigned claim(unsigned kind,unsigned key){
        if(first==size)return ~0u;
        unsigned at=first;
        if(!indexed && (rows[first].kind!=kind || rows[first].key!=key)){
            indexed=true;
            base=first;
            for(unsigned i=first;i<size;++i)next[i]=sorted[i]=i;
            std::sort(sorted+first,sorted+size,[&](unsigned a,unsigned b){
                return less(rows[a],rows[b]) || (!less(rows[b],rows[a]) && a<b);
            });
        }
        if(indexed){
            auto pos=std::lower_bound(sorted+base,sorted+size,Row{kind,key,0},
                [&](unsigned i,const Row& r){return less(rows[i],r);});
            if(pos==sorted+size)return ~0u;
            auto& cursor=next[pos-sorted];
            if(cursor==size)return ~0u;
            at=sorted[cursor];
            if(rows[at].kind!=kind || rows[at].key!=key)return ~0u;
            ++cursor;
        }
        taken[at]=true;
        while(first<size && taken[first])++first;
        return rows[at].offset;
    }
};
