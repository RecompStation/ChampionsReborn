// Process-local preview. Read one length-prefixed CAR1 scene, then respond
// to camera changes with BGRA pixels. No game files or frames are written.
#define REBORN_ASSET_PREVIEW
#include "champions/assets.hpp"
#include <cstdint>
#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <sstream>

int main() {
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    try {
        std::uint32_t size{};
        if (!std::cin.read(reinterpret_cast<char*>(&size),4) || !size || size > (32u<<20)) return 2;
        std::string bytes(size, '\0');
        if (!std::cin.read(bytes.data(),size)) return 2;
        std::istringstream input(std::move(bytes));
        champions::assets::Asset asset;
        asset.load(input);
        champions::render::Target target(640,640);
        auto resting=asset.bounds;
        float camera[3];
        while (std::cin.read(reinterpret_cast<char*>(camera), sizeof(camera))) {
            if(camera[2]<0 && asset.rig.frames){
                float frame=std::fmod(-camera[2]-1.f,float(asset.rig.frames)+8.f);
                asset.sample(std::min(frame,float(asset.rig.frames-1)));
                asset.bounds=resting;
                camera[2]=.84f;
            }
            asset.draw(target,asset.view(camera[0],camera[1],camera[2]));
            for(auto& pixel : target.pixels) std::swap(pixel[0],pixel[2]);
            if (!std::cout.write(reinterpret_cast<const char*>(target.pixels.data()),
                                 target.pixels.size()*4).flush()) return 1;
        }
    } catch (const std::exception& ex) {
        std::cerr << ex.what();
        return 1;
    }
}
