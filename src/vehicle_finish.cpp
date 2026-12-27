#include "vehicle_finish.hpp"
#include "surface_noise.hpp"
#include "vehicle_rolling_wheels.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
constexpr int width = 512, height = 128;

struct Hub {
    float z, height, radius;
};

// Use the visual hubs. The Ural's rear suspension carries two separate axles.
Hub hub(const VehicleConfig& car, const RollingWheels* wheels, std::size_t i) {
    auto center = car.wheels[i < 4 ? i : 3];
    if (wheels) {
        center += wheels->mounts.at(i).offset;
        if (wheels->rounded) {
            const auto& tire = wheels->rounded->tires.at(i);
            return {tire.center.z, tire.center.y + vehiclePivotHeight, tire.radius};
        }
    }
    return {center.z, center.y + vehiclePivotHeight, car.tireRadius};
}

std::uint8_t channel(float value) {
    return static_cast<std::uint8_t>(std::clamp(value,0.f,1.f)*255.f + .5f);
}
}

VehicleFinishMask bakeVehicleFinish(const VehicleConfig& car, const RollingWheels* wheels) {
    const bool tandem = wheels && wheels->mounts.size() == 6;
    const std::array<Hub,3> hubs{hub(car,wheels,1), hub(car,wheels,3),
                                 hub(car,wheels,tandem ? 5 : 3)};
    const float span = car.dimensions.z + car.bodyWidth.value_or(car.dimensions.x);
    const float roof = car.dimensions.y;
    VehicleFinishMask result;
    result.mapping = {1.f/span, 1.f/roof, .5f, vehiclePivotHeight/roof};
    auto& image = result.image;
    image.width = width;
    image.height = height;
    image.rgba.resize(width*height*4);
    for (int row=0; row<height; ++row) {
        const float h = (row+.5f)*roof/height;
        for (int col=0; col<width; ++col) {
            const float z = ((col+.5f)/width-.5f)*span;
            const float brush = surface::noise(col,row,width,16,128);
            const float flakes = surface::noise(col,row,width,128,128);
            const float grit = surface::randomAt(col,row,width);
            const float mottling = .48f*flakes + .32f*grit + .20f*brush;

            float lip = span;
            for (const auto& wheel : hubs) {
                const float y = h-wheel.height, dz = z-wheel.z;
                lip = std::min(lip, std::sqrt(y*y+dz*dz)-wheel.radius);
            }
            // Mud thrown up from the shoulder of a tire. Break the outer
            // edge into flecks and leave a narrow highlight along the fold.
            const float rim = std::abs(lip-.034f);
            const float spray = 1.f-glm::smoothstep(.025f,.23f,rim+.17f*(.5f-mottling));
            const float sill = 1.f-glm::smoothstep(-.10f,.20f,h-car.tireRadius+.19f*(.5f-brush));
            const float dirt = std::max(spray,sill);
            const float dust = dirt*(.24f+.53f*mottling+.26f*glm::smoothstep(.63f,.78f,mottling));
            const float crevice = std::max(1.f-glm::smoothstep(.04f,.16f,rim),.70f*sill);
            const float rust = crevice*glm::smoothstep(.57f,.73f,.64f*flakes+.36f*mottling);
            // Short scrapes follow the length of the rocker. Sharp chips
            // are concentrated along the exposed lip and edges of rust.
            const float score = surface::noise(col,row,width,32,512);
            const float scratch = glm::smoothstep(.84f,.96f,score)*dirt;
            const float chip = glm::smoothstep(.79f,.95f,grit)*std::max(rust, .4f*crevice);
            const float bevel = 1.f-glm::smoothstep(.0f,.024f,rim);
            const float shade = .47f + .18f*(brush-.5f) + .20f*bevel - .22f*spray
                                + .14f*glm::smoothstep(.32f,.74f,h/roof) - .24f*sill;
            auto* p = &image.rgba[4*(row*width+col)];
            p[0] = channel(dust);
            p[1] = channel(rust);
            p[2] = channel(std::max(scratch,chip));
            p[3] = channel(shade);
        }
    }
    return result;
}
}
