#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <string_view>

namespace ps2::prompts {
// Only local SDL input chooses the active device. Never persist it as the
// controller preference or derive it from synchronized multiplayer pads.
inline std::atomic<bool> keyboard{false};
inline std::atomic<bool> xboxIcons{false};
inline std::atomic<unsigned> labels[10]{};
inline std::atomic<unsigned> revision{1};

// The active device and key bindings can change without a disc font upload.
inline std::uint64_t iconVersion(){
    return keyboard.load() ? (std::uint64_t(revision.load())<<2)|2u : unsigned(xboxIcons.load());
}
inline constexpr int iconSlot(unsigned code){
    return code>=123 && code<=126 ? int(code)-123 :
           code>=131 && code<=136 ? int(code)-127 : -1;
}

inline constexpr bool steamDeckPad(unsigned vendor,unsigned product,std::string_view name){
    return (vendor==0x28de && product==0x1205) || name.find("Steam Deck")!=std::string_view::npos;
}

struct Activity {
    unsigned keys=0, buttons=0;
    int direction[6]{};
    bool sample(unsigned nextKeys,unsigned nextButtons,const int (&axes)[6]){
        bool pad=(nextButtons & ~buttons)!=0;
        for(int i=0;i<6;++i){
            int v=axes[i], old=direction[i];
            if(v>11000 || v<-11000)direction[i]=v>0?1:-1;
            else if(v>-7000 && v<7000)direction[i]=0;
            if(direction[i] && direction[i]!=old)pad=true;
        }
        if(pad)keyboard=false;
        else if(nextKeys & ~keys)keyboard=true;
        keys=nextKeys;buttons=nextButtons;
        return pad;
    }
};

inline constexpr unsigned pack(std::string_view name){
    unsigned label=0;
    for(unsigned i=0;i<3 && i<name.size();++i){
        unsigned char c=name[i];
        if(c>='a' && c<='z')c-='a'-'A';
        label|=unsigned(c)<<(8*i);
    }
    return label?label:'-';
}

// Five rows of three pixels, packed from the top. Keep the legends readable
// even on the 17-texel-wide PAL keycaps.
inline unsigned letter(unsigned char c){
    static constexpr unsigned alphabet[]={
        025755,065656,034443,065556,074647,074644,034553,055755,072227,
        011152,055655,044447,057755,057775,025552,065644,025573,065655,
        034216,072222,055557,055552,055775,055255,055222,071247};
    static constexpr unsigned digits[]={075557,026227,071747,071717,055711,
        074717,074757,071222,075757,075717};
    if(c>='A' && c<='Z')return alphabet[c-'A'];
    if(c>='0' && c<='9')return digits[c-'0'];
    switch(c){
    case '-':return 000700;
    case '+':return 002720;
    case '=':return 007070;
    case '/':return 011244;
    case '\\':return 044211;
    case '[':return 064446;
    case ']':return 031113;
    case ',':return 000024;
    case '.':return 000002;
    case ';':return 002024;
    case '\'':return 022000;
    case '`':return 042000;
    case '*':return 005250;
    default:return 061202;
    }
}

template<class Edit, class Read, class Write>
void render(const Edit* edits,unsigned count,unsigned marker,const unsigned char* colors,
            const unsigned sizes[][2],const unsigned char letters[][120],bool xbox,bool keys,unsigned& last,Read read,Write write){
    const unsigned version=revision.load();
    const auto &m=edits[marker];
    const unsigned sample=read(m.offset);
    const bool ps=sample==m.ps, xb=sample==m.xbox;
    if(!keys && (xbox?xb:ps))return;
    const unsigned bank=4+2*(version%2);
    if(!ps && !xb){
        if(std::find(colors+4,colors+8,sample)==colors+8)return;
        if(keys && last==version && (sample==colors[bank] || sample==colors[bank+1]))return;
    }
    unsigned pixels=0;
    for(unsigned i=0;i<10;++i)pixels+=sizes[i][0]*sizes[i][1];
    // Refuse to patch unrelated textures, including during a partial reload.
    for(unsigned i=0;i<count;++i){
        auto &e=edits[i];
        unsigned value=read(e.offset);
        if(ps || xb || i>=pixels){
            if(value!=(ps?e.ps:e.xbox))return;
        }else if(std::find(colors,colors+8,value)==colors+8)return;
    }
    unsigned i=0;
    if(keys){
        for(unsigned k=0;k<10;++k){
            const unsigned w=sizes[k][0],h=sizes[k][1],label=labels[k].load();
            // Keep a dark inset between the bevel and the legend. PAL
            // glyphs are narrower and taller than the NTSC equivalents.
            const int n=label>65535?3:label>255?2:1;
            const int index=label>='A' && label<='Z'?int(label)-'A':
                            label>='0' && label<='9'?26+int(label)-'0':-1;
            const bool mouse=label==pack("LMB") || label==pack("RMB") || label==pack("MMB");
            const bool shift=label==pack("LSH") || label==pack("RSH");
            const bool symbol=mouse || shift || label==pack("SPC") || label==pack("ENT");
            const int width=symbol?std::min(int(w)-6,12):n==3?11:n==2?9:10;
            const int height=std::min(int(h)-6,(symbol || n==1?12:10)+(h>w+4?2:0));
            const int left=(int(w)-width)/2,top=(int(h)-height)/2;
            for(int y=0;y<int(h);++y)for(int x=0;x<int(w);++x,++i){
                int dx=std::min(x,int(w)-1-x),dy=std::min(y,int(h)-1-y);
                int edge=std::min({dx,dy,dx+dy-3});
                unsigned shade=edge<0?0:edge==0?1:edge==1?(y<2 || x<2?3:2):4;
                if(x>=left && x<left+width && y>=top && y<top+height){
                    const int u=(2*(x-left)+1)*10/(2*width);
                    const int v=(2*(y-top)+1)*12/(2*height);
                    if(mouse){
                        const int side=std::min(u,9-u),end=std::min(v,11-v);
                        const bool rim=side+end>=2 && (side+end==2 || !side || !end);
                        const bool pressed=label==pack("LMB")?u<4:label==pack("RMB")?u>=6:u==4 || u==5;
                        if(rim || v==5 || (side+end>=2 && v<5 && pressed))shade=5;
                    }else if(shift){
                        const int side=std::min(u,9-u);
                        if((v<=5 && side+v>=4) || (side>=3 && v<10))shade=5;
                        if(v==11 && (label==pack("LSH")?u<4:u>=6))shade=3;
                    }else if(label==pack("SPC")){
                        if(v>=4 && v<=8 && (v>=7 || u<2 || u>=8))shade=5;
                    }else if(label==pack("ENT")){
                        if((u>=8 && v>=1 && v<=7) || v==6 || v==7 ||
                           (u<=3 && v>=6-u && v<=7+u))shade=5;
                    }else if(index>=0){
                        shade=letters[index][v*10+u];
                    }else{
                        const int col=(x-left)*(4*n-1)/width,row=(y-top)*5/height;
                        if(col%4<3 && (letter(label>>(8*(col/4))) & (1u<<(14-3*row-col%4))))shade=5;
                    }
                }
                if(i==marker)shade=bank+(shade==5);
                write(edits[i].offset,colors[shade]);
            }
        }
        last=version;
    }
    for(;i<count;++i)write(edits[i].offset,(keys || xbox)?edits[i].xbox:edits[i].ps);
}
} // namespace ps2::prompts
