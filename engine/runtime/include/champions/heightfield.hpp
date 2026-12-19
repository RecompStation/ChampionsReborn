#pragma once
#include "engine/heightfield.hpp"

namespace champions {
struct TerrainPrecision {
    // Sampling at patch seams depends on truncating each transform step.
    // Avoid changing the host rounding mode or contracting multiply/add.
    static float convert(double value){
        float f=float(value);
        return std::abs(f)>std::abs(value)?std::nextafter(f,0.f):f;
    }
};

struct HeightField : engine::HeightField<TerrainPrecision> {
    HeightField(){
        samplesPerUnit=.25f;
        maxRadius=160;
    }
    // The original support query accepts steps up to twelve world units.
    // Keep gameplay authority with the simulation during comparison.
    std::optional<int> floorAt(float x,float y,float z,float radius)const{
        return support(x,y,truncateFloat(double(z)+12),radius);
    }
};
}
