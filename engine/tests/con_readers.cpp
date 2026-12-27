// Batch exercise the same readers used by the in-game campaign.
// Each record is bounded independently so one unsupported asset does not
// suppress the remaining coverage results.
#include "champions/assets.hpp"
#include <iostream>
#include <sstream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(){
#ifdef _WIN32
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    std::ios::sync_with_stdio(false);
    using namespace champions::assets;
    while(std::cin.peek()!=EOF){
        Reader input{std::cin};
        auto kind=input.number();
        auto bytes=input.blob();
        try{
            if(kind==1){
                champions::animation::Rig rig;
                require(rig.load(bytes));
                std::cout<<rig.frames;
            }else if(kind==2 || kind==5){
                std::istringstream stream(std::string(bytes.begin(),bytes.end()));
                Asset asset;
                asset.load(stream);
                if(kind==5){
                    asset.sample(0);
                    if(asset.rig.frames>1){
                        asset.sample((asset.rig.frames-1)*0.5f);
                        asset.sample(float(asset.rig.frames-1));
                    }
                }
                std::cout<<asset.scene.indices.size()/3;
            }else if(kind==3){
                Texture t;
                t.load(bytes);
                std::cout<<t.width*t.height;
            }else if(kind==4){
                auto count=word(bytes,0);
                require(count && count<=4096 && 64*(count+1)<=bytes.size());
                for(unsigned i=1;i<=count;++i){
                    Texture t;
                    t.vqTerrain(bytes,i*64);
                }
                std::cout<<count;
            }else return 2;
        }catch(const std::runtime_error& e){
            std::cout<<"error "<<e.what();
        }
        std::cout<<std::endl;
    }
}
