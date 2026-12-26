// Walk the exact in-game WORLD reader and support query in both directions.
#include "champions/heightfield.hpp"
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(){
#ifdef _WIN32
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    unsigned size;
    while(std::cin.read(reinterpret_cast<char*>(&size),4)){
        if(size>64*1024*1024)return 1;
        std::vector<std::uint8_t> bytes(size);
        champions::HeightField field;
        if(!std::cin.read(reinterpret_cast<char*>(bytes.data()),size) || !field.importWorld(bytes))return 2;
        unsigned count;
        if(!std::cin.read(reinterpret_cast<char*>(&count),4))return 3;
        for(unsigned index=0;index<count;++index){
            int path[10][3];
            if(!std::cin.read(reinterpret_cast<char*>(path),sizeof path))return 4;
            bool pass=true;
            for(int direction:{1,-1}){
                int first=direction==1?0:9;
                int z=path[first][2];
                for(int j=0;j<=72;++j){
                    auto a=path[first+direction*(j/8)];
                    float x=a[0]+(j%8)*(path[1][0]-path[0][0])*direction/8.f;
                    float y=a[1]+(j%8)*(path[1][1]-path[0][1])*direction/8.f;
                    auto h=field.floorAt(x,y,z,12);
                    if(!h || std::abs(*h-z)>12 || std::abs(*h-a[2])>16){
                        pass=false;
                        break;
                    }
                    z=*h;
                }
            }
            std::cout<<(pass?'1':'0');
        }
        std::cout<<std::endl;
    }
    return std::cin.eof()?0:5;
}
