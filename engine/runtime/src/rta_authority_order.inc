#pragma once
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
