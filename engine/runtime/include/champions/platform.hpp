#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>

namespace champions::platform {
// Fractional ticks are carried between deadlines. Catch-up is bounded
// so loading and suspend/resume cannot trigger a burst of game updates.
struct TickRate {
    unsigned numerator,denominator;
    static constexpr TickRate video(bool pal){
        return pal?TickRate{50,1}:TickRate{60000,1001};
    }
    // Derive the fractional phase from the saved tick number. Restoring
    // a checkpoint therefore needs no extra clock state.
    constexpr std::uint64_t duration(std::uint64_t tick,std::uint64_t frequency)const{
        auto scaled=frequency*denominator;
        auto fraction=scaled%numerator;
        auto phase=((tick%numerator)*fraction)%numerator;
        return scaled/numerator+(phase+fraction>=numerator);
    }
};
struct SimulationClock {
    std::uint64_t deadline{};
    double remainder{};
    std::uint64_t next(std::uint64_t now,std::uint64_t frequency,bool pal,double correction=0){
        auto rate=TickRate::video(pal);
        const double period=frequency*(double(rate.denominator)/rate.numerator)*(1+std::clamp(correction,-.01,.01));
        if(!deadline || now>deadline+2*period || now+period<deadline){
            deadline=now;remainder=0;
        }else{
            remainder+=period;
            auto whole=std::uint64_t(remainder);
            deadline+=whole;
            remainder-=whole;
        }
        return deadline;
    }
};
struct PadSample {
    std::uint16_t buttons = 0;
    std::uint8_t axes[4] = {0x80, 0x80, 0x80, 0x80};  // right x, right y, left x, left y (as set_pad_axis numbers them)
    std::uint8_t l2 = 0xFF, r2 = 0xFF;                // pressure of L2 and R2
    bool connected = false;
    void encode(unsigned char (&out)[8])const{
        out[0]=buttons&255;out[1]=buttons>>8;
        std::memcpy(out+2,axes,4);
        out[6]=l2;out[7]=r2;
    }
    static PadSample decode(const unsigned char (&in)[8]){
        PadSample pad;
        pad.buttons=in[0]|(in[1]<<8);
        std::memcpy(pad.axes,in+2,4);
        pad.l2=in[6];pad.r2=in[7];pad.connected=true;
        return pad;
    }
    bool operator==(const PadSample &o) const {
        return buttons == o.buttons && std::memcmp(axes, o.axes, 4) == 0 && l2 == o.l2 && r2 == o.r2 && connected == o.connected;
    }
};


// Decode one 16-byte VAG frame. Predictor history belongs to the stream,
// independent of the voice allocator, loop markers or storage backend.
inline void decodeVag(std::uint16_t header,const std::uint16_t* data,std::int16_t* out,
                      std::int32_t& s1,std::int32_t& s2){
    constexpr int filter[][2]={{0,0},{60,0},{115,-52},{98,-55},{122,-60}};
    const auto& f=filter[std::min(4,(header>>4)&15)];
    int shift=header&15;
    auto a=s1,b=s2;
    for(int j=0;j<7;j++){
        unsigned word=data[j];
        for(int k=0;k<4;k++,word>>=4){
            int code=int(word&15);
            int x=((code>=8?code-16:code)*4096)>>shift;
            x+=(a*f[0]+b*f[1]+32)>>6;
            b=a;a=std::clamp(x,-32768,32767);
            *out++=static_cast<std::int16_t>(a);
        }
    }
    s1=a;s2=b;
}
// Headerless stereo VAG. Validate the paired end markers before starting
// playback. The audio callback holds only one decoded pair of blocks.
class StereoStream {
    std::span<const std::uint8_t> source;
    std::size_t stride{},cursor{};
    std::int32_t recent[2]{},prior[2]{};
    std::int16_t pcm[2][28]{};
public:
    std::size_t frames{};
    bool open(std::span<const std::uint8_t> data,std::size_t interleave){
        *this={};
        if(!interleave || interleave%16 || interleave>data.size()/2 ||
           data.size()%(2*interleave) || data.size()>SIZE_MAX/2)return false;
        std::size_t count=0;
        for(std::size_t i=0;i<data.size();i+=2*interleave){
            for(std::size_t j=i;j<i+interleave;j+=16){
                if(data[j+1]!=data[j+interleave+1])return false;
                if(data[j+1]==7){
                    source=data;stride=interleave;frames=count;
                    return frames!=0;
                }
                count+=28;
            }
        }
        return false;
    }
    std::size_t read(std::span<std::int16_t> dst){
        auto n=std::min(dst.size()/2,frames-cursor);
        for(std::size_t i=0;i<n;++i,++cursor){
            auto k=cursor%28;
            if(!k){
                auto block=(cursor/28)*16;
                auto offset=block+block/stride*stride;
                for(unsigned c=0;c<2;++c){
                    auto p=source.data()+offset+c*stride;
                    std::uint16_t words[7];
                    for(int j=0;j<7;j++)words[j]=p[2+j*2]|(p[3+j*2]<<8);
                    decodeVag(p[0],words,pcm[c],recent[c],prior[c]);
                }
            }
            dst[2*i]=pcm[0][k];dst[2*i+1]=pcm[1][k];
        }
        return n;
    }
};
// Stereo route in signed Q15. The adapter supplies source samples,
// gains and channel masks. Mixing needs no register or voice state.
struct StereoRoute {
    bool directLeft,directRight,sendLeft,sendRight;
    using Pair=std::int32_t[2];
    void sample(Pair& direct,Pair& send,int l,int r)const{
        if(directLeft)direct[0]+=l;
        if(directRight)direct[1]+=r;
        if(sendLeft)send[0]+=l;
        if(sendRight)send[1]+=r;
    }
    void block(Pair* direct,Pair* send,std::span<const std::int32_t> mono,int left,int right)const{
        for(unsigned ch=0;ch<2;ch++){
            bool dry=ch?directRight:directLeft;
            bool wet=ch?sendRight:sendLeft;
            if(!dry && !wet)continue;
            auto gain=ch?right:left;
            for(std::size_t i=0;i<mono.size();i++){
                auto value=mono[i]*gain>>15;
                if(dry)direct[i][ch]+=value;
                if(wet)send[i][ch]+=value;
            }
        }
    }
};
struct StereoMix {
    std::int64_t left{},right{};
    void add(int l,int r){left+=l;right+=r;}
    void store(std::int16_t* out)const{
        out[0]=std::int16_t(std::clamp<std::int64_t>(left,-32768,32767));
        out[1]=std::int16_t(std::clamp<std::int64_t>(right,-32768,32767));
    }
};
}
