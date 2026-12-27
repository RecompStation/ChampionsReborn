// Walk the exact in-game WORLD reader and support query in both directions.
#include "champions/heightfield.hpp"
#include <iostream>
#include <string_view>
#include <array>
#include <queue>
#include <set>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

// A straight route between supported endpoints is positive floor evidence.
// A miss can simply mean that the route bends or uses a moving platform.
static bool straight(const champions::HeightField& field,const int* a,const int* b){
    float dx=b[0]-a[0],dy=b[1]-a[1];
    float distance=std::hypot(dx,dy);
    int steps=std::max(1,int(std::ceil(distance)));
    int z=a[2];
    for(int i=0;i<=steps;++i){
        float x=a[0]+dx*i/steps,y=a[1]+dy*i/steps;
        auto h=field.floorAt(x,y,z,12);
        if(!h || std::abs(*h-z)>12)return false;
        z=*h;
        if(distance>0)for(int offset:{-12,12}){
            auto side=field.floorAt(x-dy*offset/distance,y+dx*offset/distance,z,12);
            if(!side || std::abs(*side-z)>12)return false;
        }
    }
    return std::abs(z-b[2])<=12;
}

// Bounded best-first search for a floor witness. Include elevation in
// each key so reaching a bridge does not mark the path below as visited.
using Point=std::array<int,3>;
static int detour(const champions::HeightField& field,Point start,Point goal,int radius=0,Point* endpoint=nullptr){
    auto distance=[&](Point p){
        return std::hypot(double(p[0])-goal[0],double(p[1])-goal[1],double(p[2])-goal[2]);
    };
    auto connected=[&](Point p,Point q){
        return straight(field,p.data(),q.data()) && straight(field,q.data(),p.data());
    };
    using Node=std::pair<double,std::pair<Point,int>>;
    std::priority_queue<Node,std::vector<Node>,std::greater<Node>> open;
    std::set<Point> reached{start};
    open.push({distance(start),{start,0}});
    const int spacing=radius?12:24;
    for(int count=0;!open.empty() && count<(radius?8192:4096);++count){
        auto [p,steps]=open.top().second;
        open.pop();
        if(radius){
            if(steps && std::hypot(p[0]-goal[0],p[1]-goal[1])<=radius &&
               std::abs(p[2]-goal[2])<=48){
                *endpoint=p;
                return steps;
            }
        }else if(distance(p)<=64 && connected(p,goal))return steps+1;
        for(int i=-1;i<=1;++i)for(int j=-1;j<=1;++j){
            if(!i && !j)continue;
            Point q{p[0]+spacing*i,p[1]+spacing*j,p[2]};
            auto h=field.floorAt(q[0],q[1],p[2],12);
            if(!h || std::abs(*h-p[2])>12)continue;
            q[2]=*h;
            if(reached.contains(q) || !connected(p,q))continue;
            reached.insert(q);
            open.push({distance(q),{q,steps+1}});
        }
    }
    return 0;
}

int main(int argc,char** argv){
    const bool returns=argc==2 && std::string_view(argv[1])=="--returns";
    const bool search=argc==2 && std::string_view(argv[1])=="--detours";
    const bool approach=argc==2 && std::string_view(argv[1])=="--approach";
    if(argc!=1 && !returns && !search && !approach)return 6;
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
            if(returns || search || approach){
                Point a,b;
                if(!std::cin.read(reinterpret_cast<char*>(a.data()),12) ||
                   !std::cin.read(reinterpret_cast<char*>(b.data()),12))return 4;
                if(approach){
                    int radius;
                    if(!std::cin.read(reinterpret_cast<char*>(&radius),4) || radius<=0)return 7;
                    Point end{};
                    int steps=detour(field,a,b,radius,&end);
                    std::cout<<steps<<' '<<end[0]<<' '<<end[1]<<' '<<end[2]<<'\n';
                }else if(search)std::cout<<detour(field,a,b)<<' ';
                else std::cout<<(straight(field,a.data(),b.data()) && straight(field,b.data(),a.data())?'1':'0');
                continue;
            }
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
