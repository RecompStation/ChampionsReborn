#pragma once
#include "assets.hpp"
#include <algorithm>
#include <filesystem>
#include <future>
#include <unordered_map>
#include <cstring>
#include <bit>

// All on-disk fields use fixed-width little-endian values. Payloads are
// independently bounded and checked before publishing any runtime data.
namespace champions::content {
using Key=std::uint64_t;
using Bytes=std::vector<std::uint8_t>;
static_assert(std::endian::native==std::endian::little && sizeof(unsigned)==4);
constexpr Key texture=1ull<<56, terrain=2ull<<56, model=3ull<<56, motion=4ull<<56,
              materials=5ull<<56,parts=6ull<<56;
struct Record {Key key,offset;unsigned size,check;};
static_assert(sizeof(Record)==24);
inline unsigned check(const void* data,std::size_t n){
    unsigned value=2166136261u;
    auto p=static_cast<const unsigned char*>(data);
    while(n--)value=(value^*p++)*16777619u;
    return value;
}
struct Blob {
    Bytes bytes;
    std::size_t cursor{};
    template<class T> void put(const T& value){
        static_assert(std::is_trivially_copyable_v<T>);
        auto p=reinterpret_cast<const unsigned char*>(&value);
        bytes.insert(bytes.end(),p,p+sizeof(T));
    }
    template<class T> bool get(T& out){
        static_assert(std::is_trivially_copyable_v<T>);
        if(bytes.size()-cursor<sizeof(T))return false;
        std::memcpy(&out,bytes.data()+cursor,sizeof(T));cursor+=sizeof(T);
        return true;
    }
    bool done()const{return cursor==bytes.size();}
    void image(const assets::Texture& t){
        put(t.width);put(t.height);
        std::unordered_map<unsigned,unsigned> indices;
        std::vector<unsigned> palette;
        Bytes ids;ids.reserve(t.rgba.size());
        for(auto p:t.rgba){
            auto c=std::bit_cast<unsigned>(p);
            auto [it,fresh]=indices.try_emplace(c,unsigned(palette.size()));
            if(fresh)palette.push_back(c);
            if(palette.size()>256){
                put(0u);
                auto start=reinterpret_cast<const unsigned char*>(t.rgba.data());
                bytes.insert(bytes.end(),start,start+t.rgba.size()*4);
                return;
            }
            ids.push_back(std::uint8_t(it->second));
        }
        put(unsigned(palette.size()));
        for(auto c:palette)put(c);
        bytes.insert(bytes.end(),ids.begin(),ids.end());
    }
    bool decode(assets::Texture& target,unsigned w,unsigned h){
        unsigned x,y,n;
        if(!get(x)||!get(y)||!get(n)||x!=w||y!=h||!w||!h||w>2048||h>2048||n>256)return false;
        if(bytes.size()!=12+4*n+w*h*(n?1:4))return false;
        assets::Texture t;
        t.width=x;t.height=y;t.rgba.resize(w*h);
        if(!n)std::memcpy(t.rgba.data(),bytes.data()+12,w*h*4);
        else{
            render::Pixel colors[256];
            std::memcpy(colors,bytes.data()+12,n*4);
            auto src=bytes.data()+12+n*4;
            for(auto& pixel:t.rgba){
                unsigned i=*src++;
                if(i>=n)return false;
                pixel=colors[i];
            }
        }
        target=std::move(t);return true;
    }
};
// Relocated clips can differ in their runtime masks and pointers.
// Compare every input consumed by Rig::load before using cached curves.
struct Clip {
    using Span=std::span<const std::uint8_t>;
    Span bind,tree,bits;
    unsigned frames{},start{};
    Key key{};
    bool identify(Span data,unsigned base){
        if(data.size()<20)return false;
        unsigned h[5];std::memcpy(h,data.data(),20);
        unsigned n=h[0],b=h[3]-base,t=h[4]-base;
        frames=h[1];start=h[2]-base;
        if(!n || n>64 || !frames || frames>65535 || start+2ull>data.size() ||
           start%2 || b+8ull*n>start || t+Key(n)>start)return false;
        bind=data.subspan(b,8*n);tree=data.subspan(t,n);bits=data.subspan(start);
        // Every joint has two width fields and at least seven value bits.
        // Hash only bytes guaranteed to belong to this clip after relocation.
        unsigned prefix=2*((15*n+8+15)/16);
        if(bits.size()<prefix)return false;
        key=motion|(Key(check(bind.data(),bind.size())&0xffffff)<<32)|
            (check(bits.data(),prefix)^frames^check(tree.data(),n));
        return true;
    }
    Key variant(unsigned index)const{
        return motion|((key+Key(index)*0x9e3779b97f4a7c15ull)&((1ull<<56)-1));
    }
    void store(Blob& blob,const animation::Rig& rig)const{
        auto size=rig.encodedBytes-start;
        blob.put(frames);blob.put(size);blob.put(unsigned(tree.size()));blob.put(unsigned(rig.keys.size()));
        for(auto s:{bind,tree,bits.first(size)})blob.bytes.insert(blob.bytes.end(),s.begin(),s.end());
        for(auto& j:rig.bones){
            blob.put(j.parent);blob.put(j.inverseBind);
            blob.put(j.translation.value);blob.put(j.rotation.value);
        }
        for(auto& k:rig.keys){
            blob.put(k.frame);blob.put(k.joint);blob.put(unsigned(k.translation));blob.put(k.velocity);
        }
    }
    bool restore(Blob& blob,animation::Rig& rig)const{
        unsigned count,size,n,length;
        if(!blob.get(length)||length!=frames||!blob.get(size)||!size||size>bits.size()||
           !blob.get(n)||n!=tree.size()||!blob.get(count)||count>1048576||
           blob.bytes.size()!=16ull+size+57ull*n+28ull*count)return false;
        for(auto s:{bind,tree,bits.first(size)}){
            if(std::memcmp(blob.bytes.data()+blob.cursor,s.data(),s.size()))return false;
            blob.cursor+=s.size();
        }
        animation::Rig out;out.frames=frames;out.encodedBytes=start+size;
        out.bones.resize(n);out.keys.resize(count);
        for(unsigned i=0;i<n;++i){
            auto& j=out.bones[i];
            if(!blob.get(j.parent)||(j.parent!=none && j.parent>=i)||!blob.get(j.inverseBind)||
               !blob.get(j.translation.value)||!blob.get(j.rotation.value))return false;
        }
        unsigned frame=0;
        for(auto& k:out.keys){
            unsigned translation;
            if(!blob.get(k.frame)||k.frame<frame||k.frame>=frames||!blob.get(k.joint)||k.joint>=n||
               !blob.get(translation)||translation>1||!blob.get(k.velocity))return false;
            k.translation=translation!=0;frame=k.frame;
        }
        if(!blob.done())return false;
        rig=std::move(out);return true;
    }
};
struct Library {
    std::ifstream input;
    // The pack index never changes after open. Keep the validated rows
    // contiguous instead of allocating a hash node for every record.
    std::vector<Record> entries;
    const Record* find(Key key)const{
        auto it=std::lower_bound(entries.begin(),entries.end(),key,
            [](const Record& r,Key k){return r.key<k;});
        return it!=entries.end() && it->key==key?&*it:nullptr;
    }
    unsigned hits{},misses{};
    std::filesystem::path overrides,source;
    // The worker owns a separate file handle and copied record descriptors.
    // No outstanding request can see mutable simulation or graphics state.
    using Batch=std::unordered_map<Key,Blob>;
    std::future<Batch> pending;
    Batch ready;
    void prefetch(Key start,unsigned count){
        if(pending.valid() || entries.empty() || count<8)return;
        std::vector<Record> records;
        unsigned bytes=0;
        for(unsigned i=0;i<count && i<256;++i){
            auto record=find(start+i);
            if(!record)continue;
            if((bytes+=record->size)>(8u<<20))break;
            records.push_back(*record);
        }
        if(records.size()<8)return;
        try{
            pending=std::async(std::launch::async,[path=source,list=std::move(records)]()mutable{
                Batch result;
                std::ifstream stream(path,std::ios::binary);
                std::sort(list.begin(),list.end(),[](auto& a,auto& b){return a.offset<b.offset;});
                for(auto& r:list){
                    Blob b;b.bytes.resize(r.size);
                    if(!stream.seekg(r.offset)||!stream.read(reinterpret_cast<char*>(b.bytes.data()),r.size))break;
                    if(check(b.bytes.data(),r.size)==r.check)result.emplace(r.key,std::move(b));
                }
                return result;
            });
        }catch(const std::system_error&){/* Synchronous reads remain available. */}
    }
    void collect(){
        ready.clear();
        if(pending.valid())ready=pending.get();
    }
    bool open(const std::filesystem::path& path,const char* digest,bool clipsOnly=false){
        collect();ready.clear();source=path;overrides.clear();
        entries.clear();input.close();input.clear();input.open(path,std::ios::binary|std::ios::ate);
        if(!input || input.tellg()<std::streamoff(56))return false;
        auto length=Key(input.tellg());
        char head[56];
        if(!input.seekg(0)||!input.read(head,56)||std::memcmp(head,"CRPACK02",8)||std::memcmp(head+8,digest,32))return false;
        Key at;unsigned count,hash;
        std::memcpy(&at,head+40,8);std::memcpy(&count,head+48,4);std::memcpy(&hash,head+52,4);
        if(!count||count>1500000||at<56||at>length||length-at!=sizeof(Record)*count)return false;
        std::vector<Record> rows(count);
        if(!input.seekg(at)||!input.read(reinterpret_cast<char*>(rows.data()),length-at)||check(rows.data(),length-at)!=hash)return false;
        for(auto& r:rows)if(r.offset<56||r.offset>at||!r.size||r.size>32u<<20||r.size>at-r.offset)return false;
        if(!clipsOnly){
            std::error_code ec;
            auto folder=path.parent_path()/"overrides";
            if(std::filesystem::is_directory(folder,ec))overrides=folder;
            entries=std::move(rows);
        }else{
            for(auto& r:rows)if(r.key>>56==motion>>56)entries.push_back(r);
        }
        // Packs can contain unordered runs of keys. Match the old emplace
        // behaviour for duplicate keys by retaining the first row on disk.
        std::stable_sort(entries.begin(),entries.end(),[](auto& a,auto& b){return a.key<b.key;});
        entries.erase(std::unique(entries.begin(),entries.end(),
            [](auto& a,auto& b){return a.key==b.key;}),entries.end());
        return true;
    }
    bool read(Key key,Blob& blob){
        if(!ready.empty()){
            auto it=ready.find(key);
            if(it!=ready.end()){
                blob=std::move(it->second);ready.erase(it);++hits;return true;
            }
        }
        auto record=find(key);
        if(!record){++misses;return false;}
        auto& r=*record;
        blob.cursor=0;blob.bytes.resize(r.size);
        input.clear();
        if(!input.seekg(r.offset)||!input.read(reinterpret_cast<char*>(blob.bytes.data()),r.size)||
            check(blob.bytes.data(),r.size)!=r.check){++misses;return false;}
        ++hits;return true;
    }
    bool image(Key key,assets::Texture& t,unsigned w,unsigned h){
        if(!overrides.empty() && w && h && w<=2048 && h<=2048){
            std::ifstream in(overrides/(std::to_string(key)+".rgba"),std::ios::binary|std::ios::ate);
            if(in && in.tellg()==std::streamoff(4*w*h)){
                assets::Texture replacement;replacement.width=w;replacement.height=h;
                replacement.rgba.resize(w*h);
                if(in.seekg(0) && in.read(reinterpret_cast<char*>(replacement.rgba.data()),4*w*h)){
                    t=std::move(replacement);return true;
                }
            }
        }
        Blob b;return read(texture|key,b)&&b.decode(t,w,h);
    }
};
struct Writer {
    std::fstream out;
    std::unordered_map<Key,Record> unique;
    Bytes comparison;
    std::vector<Record> rows;
    std::unordered_map<Key,unsigned> seen;
    Writer(const std::filesystem::path& name,const char* digest){
        out.exceptions(std::ios::failbit|std::ios::badbit);
        out.open(name,std::ios::binary|std::ios::in|std::ios::out|std::ios::trunc);
        out.write("CRPACK02",8).write(digest,32).write("0000000000000000",16);
    }
    bool matches(Key key,const Blob& b){
        auto& row=rows[seen.at(key)];
        if(row.size!=b.bytes.size() || row.check!=check(b.bytes.data(),b.bytes.size()))return false;
        auto end=out.tellp();
        comparison.resize(row.size);
        out.seekg(row.offset);out.read(reinterpret_cast<char*>(comparison.data()),row.size);
        out.seekp(end);
        return comparison==b.bytes;
    }
    void add(Key key,const Blob& b){
        if(b.bytes.empty()||b.bytes.size()>(32u<<20)||!seen.emplace(key,unsigned(rows.size())).second)return;
        auto fingerprint=check(b.bytes.data(),b.bytes.size());
        Key id=Key(fingerprint)<<32|b.bytes.size();
        auto end=out.tellp();
        if(auto it=unique.find(id);it!=unique.end()){
            comparison.resize(b.bytes.size());
            out.seekg(it->second.offset);out.read(reinterpret_cast<char*>(comparison.data()),comparison.size());
            out.seekp(end);
            if(comparison==b.bytes){
                auto r=it->second;r.key=key;rows.push_back(r);return;
            }
        }
        rows.push_back({key,Key(end),unsigned(b.bytes.size()),fingerprint});
        unique[id]=rows.back();
        out.write(reinterpret_cast<const char*>(b.bytes.data()),b.bytes.size());
    }
    void finish(){
        Key offset=Key(out.tellp());
        auto bytes=rows.size()*sizeof(Record);
        unsigned n=unsigned(rows.size()),hash=check(rows.data(),bytes);
        out.write(reinterpret_cast<const char*>(rows.data()),bytes);
        out.seekp(40);out.write(reinterpret_cast<const char*>(&offset),8);
        out.write(reinterpret_cast<const char*>(&n),4).write(reinterpret_cast<const char*>(&hash),4);
        out.close();
    }
};
}
