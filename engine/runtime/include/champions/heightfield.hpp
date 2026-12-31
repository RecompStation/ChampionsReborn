#pragma once
#include "engine/heightfield.hpp"
#include <bit>
#include <cstring>
#include <span>
#include <unordered_map>

namespace champions {
struct TerrainPrecision {
    // Sampling at patch seams depends on truncating each transform step.
    // Avoid changing the host rounding mode or contracting multiply/add.
    static float convert(double value){
        float f=float(value);
        // For either sign, decreasing the magnitude of a nonzero binary32
        // by one ULP is one integer decrement, including infinity to max.
        // The comparison excludes NaNs and both zeroes.
        return std::abs(f)>std::abs(value)?
            std::bit_cast<float>(std::bit_cast<std::uint32_t>(f)-1u):f;
    }
};

struct HeightField : engine::HeightField<TerrainPrecision> {
    HeightField(){
        samplesPerUnit=.25f;
        maxRadius=160;
    }
    template<class T> static T load(const std::uint8_t* p){
        T value;
        std::memcpy(&value,p,sizeof value);
        return value;
    }
    // WORLD grid offsets point into a separate index block. Height data
    // are shared across rotated and reflected instances.
    bool importWorld(std::span<const std::uint8_t> bytes){
        using Key=std::uint64_t;
        if(bytes.size()<132)return false;
        auto data=bytes.data();
        auto word=[&](unsigned i){return load<unsigned>(data+i);};
        auto signedWord=[&](unsigned i){return load<int>(data+i);};
        auto half=[&](unsigned i){return load<std::int16_t>(data+i);};
        auto fits=[&](unsigned offset,Key size){
            return offset<=bytes.size() && size<=bytes.size()-offset;
        };
        champions::HeightField field;
        field.originX=signedWord(8);field.originY=signedWord(12);
        field.inverseCell=std::bit_cast<float>(0x3bccccccu);
        field.columns=word(16);field.rows=word(20);
        auto grid=word(24),count=word(28),table=word(32),lists=word(120);
        Key cells=Key(field.columns)*field.rows;
        if(field.originX < -65536 || field.originX>65536 || field.originY < -65536 || field.originY>65536)return false;
        if(!cells || cells>65536 || count>65535 || !fits(table,36ull*count) ||
           !fits(grid,4*cells) || lists>=grid)return false;
        std::unordered_map<unsigned,unsigned> sources;
        constexpr float unit=std::bit_cast<float>(0x38000100u);
        for(unsigned i=0;i<count;i++){
            unsigned at=table+i*36,src=word(at+12);
            if(!fits(src,20))return false;
            auto w=word(src+8),h=word(src+12);
            Key n=Key(w)*h;
            if(!n || n>4194304 || !fits(src+20,2*n))return false;
            auto [it,fresh]=sources.emplace(src,unsigned(field.heights.size()));
            if(fresh){
                if(field.heights.size()+n>4194304)return false;
                // WORLD stores signed elevation in the upper twelve bits.
                // Decode once per shared grid for both supported discs.
                for(unsigned j=0;j<n;j++)field.heights.push_back(half(src+20+2*j)>>4);
            }
            int z=signedWord(at+28);
            if(z<-1000000 || z>1000000)return false;
            field.patches.push_back({half(at),half(at+2),half(at+4),half(at+6),
                float(signedWord(at+20)),float(signedWord(at+24)),field.product(half(at+32),unit),field.product(half(at+34),unit),
                z,bool(word(at+16)&1),signedWord(src),signedWord(src+4),w,h,it->second,half(src+16)});
        }
        for(unsigned i=0;i<cells;i++){
            field.starts.push_back(unsigned(field.indices.size()));
            auto off=word(grid+4*i);
            if(off>=grid-lists || off%2)return false;
            for(unsigned at=lists+off;;at+=2){
                if(at+2>grid)return false;
                auto index=load<std::uint16_t>(data+at);
                if(index==65535)break;
                if(index>=count || field.indices.size()>=1048576)return false;
                if(!(word(table+36*index+16)&2))field.indices.push_back(index);
            }
        }
        field.starts.push_back(unsigned(field.indices.size()));
        *this=std::move(field);
        return true;
    }
    // The original support query accepts steps up to twelve world units.
    // Keep gameplay authority with the simulation during comparison.
    std::optional<int> floorAt(float x,float y,float z,float radius)const{
        return support(x,y,truncateFloat(double(z)+12),radius);
    }
};
}
