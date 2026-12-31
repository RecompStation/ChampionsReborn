#pragma once
#include "render.hpp"
#include "animation.hpp"
#include <fstream>
#include <source_location>
#include <string>
#include <stdexcept>
#include <unordered_map>

namespace champions::assets {
using render::Pixel;
using Bytes=std::span<const std::uint8_t>;
inline void require(bool ok,std::source_location loc=std::source_location::current()){
    if(!ok)throw std::runtime_error("Invalid or unsupported asset data at line "+std::to_string(loc.line()));
}
inline Id word(Bytes b,std::size_t i){
    require(i<=b.size() && b.size()-i>=4);
    return Id(b[i])|(Id(b[i+1])<<8)|(Id(b[i+2])<<16)|(Id(b[i+3])<<24);
}
struct Texture {
    Id width{},height{};
    std::vector<Pixel> rgba;
    render::Image image()const{return {width,height,rgba};}

    // In a disc TEX, 32-bit rectangles can contain tiled indexed pixels.
    // Map their words locally. No guest memory or graphics registers required.
    static Id block(Id x,Id y){
        return (x&1)+2*(y&1)+2*(x&2)+4*(y&2)+4*(x&4);
    }
    static Id column(Id x,Id y){
        return (x&1)+2*(x&6)+2*(y&1);
    }
    void load(Bytes b,bool rawAlpha=false){
        Id size=word(b,0);
#if defined(REBORN_ASSET_PREVIEW) || defined(PS2_CHAMPIONS_WINDOW)
        if(size==0x41424752){
            width=word(b,4);height=word(b,8);
            require(width && height && width<=2048 && height<=2048 && b.size()==12+width*height*4);
            rgba.resize(width*height);
            for(unsigned i=0;i<rgba.size();i++)std::copy_n(b.data()+12+i*4,4,rgba[i].begin());
            return;
        }
#endif
        width=size&65535;height=size>>16;
        require(width && height && width<=2048 && height<=2048);
        Id pitch=0,format=0,x0=0,y0=0,w=0,h=0,colors=0;
        std::size_t at=word(b,16);
        std::vector<Pixel> table;
        std::vector<std::uint8_t> tiles;
        rgba.assign(width*height,Pixel{});
        bool filled=false;
        while(at+16<=b.size()){
            Id count=word(b,at)&32767,kind=(word(b,at+4)>>26)&3;
            if(!count)break;
            at+=16;
            require(at+count*16<=b.size());
            if(kind==0){
                require(word(b,at-8)==14);
                for(Id i=0;i<count;i++,at+=16){
                    Id a=word(b,at),d=word(b,at+4);
                    switch(word(b,at+8)){
                    case 80:pitch=(d>>16)&63;format=d>>24;break;
                    case 81:x0=d&2047;y0=(d>>16)&2047;break;
                    case 82:w=a&4095;h=d&4095;break;
                    case 83:require(a==0);break;
                    case 98:break; // GS LABEL synchronization, no image payload
                    default:throw std::runtime_error("Unknown texture transfer");
                    }
                }
                continue;
            }
            require(kind==2 && pitch && w && h && w<=2048 && h<=2048);
            auto src=b.subspan(at,count*16);
            at+=count*16;
            auto pixel=[&](Id i){
                auto p=src.subspan(i*4,4);
                return Pixel{p[0],p[1],p[2],std::uint8_t(rawAlpha?p[3]:std::min(255,p[3]*2))};
            };
            if(!colors && (w==16 && h==16 || w==8 && h==2)){
                colors=w*h;
                require(src.size()>=4*colors);
                for(Id i=0;i<colors;++i){
                    Id j=colors==16?i:((i&~24u)|((i&8)<<1)|((i&16)>>1));
                    table.push_back(pixel(j));
                }
                continue;
            }
            if(!colors){
                require(!format && w==width && h==height && src.size()>=4*w*h);
                for(Id i=0;i<w*h;i++)rgba[i]=pixel(i);
            }else if(format==20){
                require(colors==16 && src.size()*2>=w*h);
                for(Id y=0;y<h && y+y0<height;y++)for(Id x=0;x<w && x+x0<width;x++){
                    Id j=y*w+x;
                    rgba[(y+y0)*width+x+x0]=table[(src[j/2]>>(4*(j%2)))&15];
                }
            }else{
                require(!format && src.size()>=4*w*h);
                if(tiles.empty())tiles.resize(4194304);
                for(Id y=0;y<h;y++)for(Id x=0;x<w;x++){
                    Id u=x+x0,v=y+y0;
                    Id offset=((v/32*pitch+u/64)*8192+block(u/8,v/8)*256+
                               ((v/2)&3)*64+column(u,v)*4);
                    require(offset+4<=tiles.size());
                    std::copy_n(src.data()+4*(y*w+x),4,tiles.data()+offset);
                }
            }
            filled=true;
        }
        require(filled);
        if(tiles.empty())return;
        for(Id y=0;y<height;y++)for(Id x=0;x<width;x++){
            bool four=colors==16;
            Id page=y/(four?128:64)*pitch+x/128;
            Id tile=four?block(y/16,x/32):block(x/16,y/16);
            Id lane=column(x^(((y>>1 ^ y>>2)&1)*4),y);
            Id pos=8192*page+tile*256+((y/4)&3)*64+lane*4;
            require(pos+4<=tiles.size());
            Id index=four?(tiles[pos+((x>>3)&3)]>>(2*(y&2)))&15:
                tiles[pos+((x&8)>>2)+((y&2)>>1)];
            rgba[y*width+x]=table[index];
        }
    }

    // CON terrain uses two canonical codes. The first expands the shared
    // dictionary of 2x2 texels. The second selects vectors in sparse tiles.
    void vqTerrain(Bytes bank,Id entry){vqTerrain(bank,entry,nullptr);}
private:
    friend struct Asset;
    struct VqCache {
        std::unordered_map<Id,std::vector<Pixel>> tables;
        std::size_t pixels=0;
    };
    void vqTerrain(Bytes bank,Id entry,VqCache* cache){
        struct Stream {
            Bytes data;
            std::size_t bit;
            Id take(int n){
                require(n>0 && n<=24 && bit+n<=data.size()*8);
                Id value=0;
                while(n--){
                    value=(value<<1)|((data[bit/8]>>(7-bit%8))&1);
                    ++bit;
                }
                return value;
            }
        };
        struct Code {
            Id first{},last{};
            std::array<Id,33> start{},symbol{};
            std::array<std::uint8_t,256> lengths;
            void load(Bytes data,std::size_t& at){
                first=word(data,at);at+=4;
                require(first<=32);
                for(Id n=first;;n++){
                    Id prefix=word(data,at),index=word(data,at+4);at+=8;
                    if(index==0xffffffff)break;
                    // A one-colour palette has a zero-bit code and no payload.
                    require(n<=32 && (n==first?(!prefix&&!index):first && prefix>=start[n-1]));
                    start[n]=prefix;symbol[n]=index;last=n;
                }
                require(first?last>=first:!last);
                // The first byte determines short codes exactly. For
                // longer codes store the earliest possible length.
                if(last && last<=25){
                    Id n=first;
                    for(Id i=0;i<256;++i){
                        while(n<last && ((i<<24)>>(32-n))>=(start[n+1]>>(32-n)))++n;
                        lengths[i]=std::uint8_t(n);
                    }
                }
            }
            Id next(Stream& stream)const{
                // Compare the canonical prefixes directly when a full
                // four-byte window is available. An unaligned window has
                // at least 25 usable bits. Keep exact bit reads for tails
                // and unusual long codes, including truncated input.
                if(!last)return 0;
                auto at=stream.bit/8;
                if(last<=25 && at+4<=stream.data.size()){
                    auto p=stream.data.data()+at;
                    Id bits=(Id(p[0])<<24 | Id(p[1])<<16 | Id(p[2])<<8 | Id(p[3]))<<(stream.bit%8);
                    Id n=lengths[bits>>24];
                    if(n>8)while(n<last && (bits>>(32-n))>=(start[n+1]>>(32-n)))++n;
                    Id offset=(bits>>(32-n))-(start[n]>>(32-n));
                    require(offset<=65535 && symbol[n]<=65535);
                    stream.bit+=n;
                    return symbol[n]+offset;
                }
                Id code=0;
                for(Id n=1;n<=last;n++){
                    code=code*2+stream.take(1);
                    if(n>=first && (n==last || code<(start[n+1]>>(32-n)))){
                        Id offset=code-(start[n]>>(32-n));
                        require(offset<=65535 && symbol[n]<=65535);
                        return symbol[n]+offset;
                    }
                }
                return 0;
            }
        };
        require(entry>=64 && entry%64==0 && entry/64<=word(bank,0) && entry<=bank.size());
        Id size=word(bank,entry);
        width=size&65535;height=size>>16;
        require(width && height && width<=2048 && height<=2048);
        rgba.assign(width*height,Pixel{});
        std::size_t at=word(bank,entry+16),base=word(bank,at);
        Id header=word(bank,base),colors=header&65535,count=header>>16;
        // Some CON sheets mix VQ banks and the indexed terrain format
        // already handled by Reborn. Confirm the legacy alphabet first.
        // The first palette pixel can also look like valid VQ counts.
        const bool dictionary=colors && colors<=256 && count && count<=40960 &&
            base+8+4*colors<=bank.size() && word(bank,base+4+4*colors)<=32;
        if(!dictionary && base+3076<=bank.size() && word(bank,base+3072)>=256 && word(bank,base+3072)<=270){
            terrain(bank,entry);
            return;
        }
        require(colors && colors<=256 && count && count<=40960);
        std::size_t cursor=base+4+4*colors;
        Code palette,vectors;
        palette.load(bank,cursor);
        vectors.load(bank,cursor);
        Stream dict{bank,cursor*8};
        // Offsets are unique only within this immutable bank. Bound
        // temporary dictionary storage independently of the image list.
        constexpr auto cacheLimit=(2u<<20)/sizeof(Pixel);
        if(cache && cache->pixels+count*4>cacheLimit)*cache={};
        std::vector<Pixel> local;
        auto& table=cache?cache->tables[Id(base)]:local;
        if(table.empty()){
            local.resize(count*4);
            for(auto& pixel:local){
                Id index=palette.next(dict);
                require(index<colors);
                Id p=word(bank,base+4+4*index);
                pixel={std::uint8_t(p),std::uint8_t(p>>8),std::uint8_t(p>>16),
                       std::uint8_t(std::min(255u,(p>>24)*2))};
            }
            if(cache){
                cache->pixels+=local.size();
                table=std::move(local);
            }
        }
        Stream tiles{bank,(at+4)*8};
        const Id cols=(width+15)/16,rows=(height+15)/16;
        auto bits=[](Id n){int k=0;do{++k;}while(n>>=1);return k;};
        int nx=bits(cols),ny=bits(rows);
        Id remaining=cols*rows;
        for(;;){
            Id left=tiles.take(nx),top=tiles.take(ny),right=tiles.take(nx),bottom=tiles.take(ny);
            if(right<left)break;
            require(left<right && top<bottom && right<=cols && bottom<=rows);
            for(Id y=top*16;y<bottom*16;y+=16)for(Id x=left*16;x<right*16;x+=16){
                require(remaining--);
                Stream shared{bank,0};
                bool reuse=tiles.take(1);
                if(reuse){
                    shared.bit=tiles.take(24);
                    require(!shared.take(1));
                }
                auto& src=reuse?shared:tiles;
                for(Id j=y;j<std::min(y+16,height);j+=2)for(Id i=x;i<std::min(x+16,width);i+=2){
                    Id vector=vectors.next(src);
                    require(vector<count);
                    for(Id k=0;k<4;k++){
                        Id u=i+k%2,v=j+k/2;
                        if(u<width && v<height)rgba[v*width+u]=table[4*vector+k];
                    }
                }
            }
        }
    }
public:
    // World texture banks contain sparse rectangles of 16x16 tiles.
    // Each palette has its own Huffman codes and per-index predictors.
    void terrain(Bytes bank,Id entry,bool rawAlpha=false){
        Id size=word(bank,entry);
        width=size&65535;height=size>>16;
        require(width && height && width<=2048 && height<=2048);
        rgba.assign(width*height,Pixel{});
        std::size_t at=word(bank,entry+16),base=word(bank,at);
        at+=4;
        std::size_t symbols=base+3076;
        Id alphabet=word(bank,base+3072);
        require(alphabet>=256 && alphabet<=270);
        std::size_t adjust=symbols+2*alphabet,limit=adjust+72;
        std::array<int,17> ends{},bias{};
        for(Id i=1;i<=16;i++){
            ends[i]=std::int32_t(word(bank,limit+4*i));
            bias[i]=std::int32_t(word(bank,adjust+4*i));
        }
        Id blocks=0;
        for(;;){
            Id box=word(bank,at);
            at+=4;
            Id x0=box&255,y0=box>>8&255,x1=box>>16&255,y1=box>>24;
            if(x0==255)break;
            require(x0<=x1 && y0<=y1 && x1<128 && y1<128);
            for(Id by=y0;by<=y1;by++)for(Id bx=x0;bx<=x1;bx++){
                require(++blocks<=16384);
                std::size_t offset=word(bank,at);
                at+=4;
                std::array<Id,256> tile{};
                Id previous=0;
                animation::Bits bits{bank.subspan(std::min(offset,bank.size()))};
                for(int i=0;i<256;i++){
                    int code=0,n=0;
                    do {
                        require(n<16);
                        code=code*2+int(bits.take(1));
                        ++n;
                    }while(code>ends[n]);
                    Id index=Id(code)+Id(bias[n]);
                    require(bits.valid && index<alphabet);
                    Id value=word(bank,symbols+2*index)&65535;
                    if(value>=261){
                        require(value<269);
                        value=bank[base+1024+8*previous+value-261];
                    }else if(value>=256){
                        constexpr int delta[]={1,16,17,15,2};
                        int src=i-delta[value-256];
                        require(src>=0);
                        value=tile[src];
                    }
                    previous=tile[i]=value;
                    Id x=bx*16+i%16,y=by*16+i/16;
                    if(x<width && y<height){
                        Id j=(value&~24u)|((value&8)<<1)|((value&16)>>1);
                        Id p=word(bank,base+4*j);
                        rgba[y*width+x]={std::uint8_t(p),std::uint8_t(p>>8),std::uint8_t(p>>16),
                                         std::uint8_t(rawAlpha?p>>24:std::min(255u,(p>>24)*2))};
                    }
                }
            }
        }
    }
};

// A portable, bounded input stream. Importers supply indexed bind-space
// meshes, texture payloads and optional clips. No addresses survive import.
struct Reader {
    std::istream& input;
    std::size_t left=512u<<20;
    void read(void* p,std::size_t n){
        require(n<=left);
        if(n)require(bool(input.read(static_cast<char*>(p),n)));
        left-=n;
    }
    Id number(){
        std::uint8_t b[4];read(b,4);return word(b,0);
    }
    static float scalar(Bytes data,Id offset){
        float v=std::bit_cast<float>(word(data,offset));
        require(std::isfinite(v) && std::abs(v)<1.e7f);
        return v;
    }
    static Vec vec(Bytes data,Id offset){
        return {scalar(data,offset),scalar(data,offset+4),scalar(data,offset+8)};
    }
    float scalar(){
        std::uint8_t data[4];read(data,4);return scalar(data,0);
    }
    Vec vec(){return {scalar(),scalar(),scalar()};}
    std::vector<std::uint8_t> blob(){
        Id n=number();require(n<=67108864);
        std::vector<std::uint8_t> out(n);
        read(out.data(),n);
        return out;
    }
};
struct Asset {
    struct Input {Vec position,normal;animation::Skin skin;};
    std::vector<Texture> textures;
    std::vector<Input> vertices;
    animation::Rig rig;
    Scene scene;
    Bounds bounds;
    void load(std::istream& in,bool embedded=false){read(in,embedded,false);}
    // Terrain only needs the initial scene. Omit the second copy of
    // positions, normals and weights on unanimated pages.
    void loadTerrain(std::istream& in){read(in,false,true);}
private:
    static Pixel shadeNormal(Vec normal){
        float light=normal.unit().dot({.36f,-.48f,.8f});
        auto shade=std::uint8_t(std::clamp(99.f+57.f*light,0.f,255.f));
        return {shade,shade,shade,255};
    }
    void updateMeshBounds(){
        for(auto& m:scene.meshes){
            m.bounds=Bounds{};
            for(Id j=m.first;j<m.first+m.count;j++)
                m.bounds.add(scene.vertices[scene.indices[j]].position);
        }
    }
    void read(std::istream& in,bool embedded,bool terrain){
        *this=Asset{};
        Reader r{in};
        Id format=r.number();
        require(format==0x31524143 || format==0x31514143); // CAR1 or CAQ1 (VQ terrain)
        scene.reset(0);
        auto motion=r.blob();
        if(!motion.empty())require(rig.load(motion));
        const bool bake=terrain && motion.empty();
        Id banks=r.number(),pixels=0;
        require(banks<=512);
        scene.materials.push_back({none,1,1,false});
        for(Id i=0;i<banks;i++){
            auto bytes=r.blob();
            Id count=r.number();
            require(count && count<=4096);
            Texture::VqCache cache;
            for(Id k=0;k<count;k++){
                Id offset=r.number();
                Texture image;
                if(format==0x31514143)image.vqTerrain(bytes,offset,&cache);
                else if(offset)image.terrain(bytes,offset);
                else image.load(bytes);
                pixels+=image.width*image.height;
                require(pixels<=100663296);
                scene.materials.push_back({Id(textures.size()),image.width,image.height,false,0,false});
                textures.push_back(std::move(image));
            }
        }
        while(Id n=r.number()){
            Id material=r.number(),faces=r.number();
            require(n<=83 && faces<=81 && material<scene.materials.size() &&
                    scene.vertices.size()+n<=5000000 && scene.meshes.size()<100000);
            Id first=Id(scene.vertices.size());
            auto& mat=scene.materials[material];
            // The strip bounds above cap this read, including embedded
            // assets. Decode little-endian fields without struct casts.
            std::array<std::uint8_t,83*40+81*3> strip;
            r.read(strip.data(),40*n+3*faces);
            for(Id i=0;i<n;i++){
                Id pos=40*i;
                Input a{Reader::vec(strip,pos),Reader::vec(strip,pos+12),{}};
                float u=Reader::scalar(strip,pos+24)/mat.width,v=Reader::scalar(strip,pos+28)/mat.height;
                for(int j=0;j<4;j++){
                    auto pair=strip.data()+pos+32+2*j;
                    if(pair[1])require(a.skin.add(pair[0],pair[1]));
                }
                require(a.skin.total==255);
                if(bake)bounds.add(a.position);
                else vertices.push_back(a);
                scene.vertices.push_back({a.position,u,v,bake?shadeNormal(a.normal):Pixel{}});
            }
            scene.nodes.push_back({Kind::surface,0,Id(scene.meshes.size())});
            scene.meshes.push_back({Id(scene.indices.size()),3*faces,material,{}});
            for(Id i=0;i<3*faces;i++){
                std::uint8_t j=strip[40*n+i];require(j<n);
                scene.indices.push_back(first+j);
            }
        }
        require(!scene.indices.empty() && (embedded || in.peek()==std::char_traits<char>::eof()));
        if(bake)updateMeshBounds();
        else sample(0);
    }
public:
    struct Lighting {
        Vec ambient,key,direction,fill,secondary;
        Pixel shade(Vec normal)const{
            Vec color=ambient+key*std::max(0.f,direction.dot(normal))
                              +fill*std::max(0.f,secondary.dot(normal));
            auto channel=[](float c){return std::uint8_t(std::clamp(c,0.f,255.f));};
            return {channel(color.x),channel(color.y),channel(color.z),255};
        }
    };
    void sample(float frame,const Lighting* lights=nullptr){
        std::array<Transform,64> palette;
        bool animated=!rig.bones.empty();
        if(animated)require(rig.evaluate(frame,palette));
        bounds=Bounds{};
        for(Id i=0;i<vertices.size();++i){
            const auto& src=vertices[i];
            auto& v=scene.vertices[i];
            Vec normal=src.normal;
            if(animated){
                require(src.skin.deform(src.position,std::span(palette).first(rig.bones.size()),v.position));
                normal={};
                for(Id j=0;j<src.skin.count;j++){
                    auto w=src.skin.weights[j];
                    normal=normal+palette[w.bone].rotate(src.normal)*(w.value/255.f);
                }
            }
            v.color=shadeNormal(normal);
            if(lights)v.color=lights->shade(scene.nodes.front().local.rotate(normal.unit()));
            bounds.add(v.position);
        }
        updateMeshBounds();
    }
    void draw(render::Target& target,const Camera& camera,bool overlay=false,Pixel background={})const{
        std::vector<render::Image> maps;
        for(auto& t:textures)maps.push_back(t.image());
        target.draw(scene,camera,maps,overlay,background);
    }
    Camera view(float yaw,float pitch,float zoom=1)const{
        Vec center=(bounds.lo+bounds.hi)*.5f,d=bounds.hi-bounds.lo;
        float radius=std::max(.5f,.5f*std::sqrt(d.dot(d)));
        Vec z{std::sin(yaw)*std::cos(pitch),std::cos(yaw)*std::cos(pitch),-std::sin(pitch)};
        Vec x{std::cos(yaw),-std::sin(yaw),0};
        return {{x,z.cross(x),z,center-z*(radius*2.8f)},2.4f*zoom,2.4f*zoom};
    }
};
}
