#include "wound_codec.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
constexpr float rotationScale = 1023.f / 1.41421356237f;
}
std::uint32_t packWoundRotation(glm::quat rotation) {
    if (!(std::abs(glm::length(rotation)-1.f) < .001f))
        throw std::runtime_error("Invalid wound content rotation");
    // Smallest three. The omitted component is positive and has the largest
    // magnitude, so the others each fit in [-1/sqrt(2), 1/sqrt(2)].
    int largest=0;
    for (int i=1; i<4; ++i)
        if (std::abs(rotation[i])>std::abs(rotation[largest])) largest=i;
    if (rotation[largest]<0) rotation=-rotation;
    std::uint32_t packed=largest;
    for (int i=0; i<4; ++i) if (i!=largest) {
        const auto value=std::lround(rotation[i]*rotationScale+511.5f);
        packed=(packed<<10) | std::uint32_t(std::clamp(value,0L,1023L));
    }
    return packed;
}
glm::quat unpackWoundRotation(std::uint32_t packed) {
    const int largest=packed>>30;
    glm::quat rotation(0,0,0,0);
    for (int i=3; i>=0; --i) if (i!=largest) {
        rotation[i]=(float(packed&1023)-511.5f)/rotationScale;
        packed>>=10;
    }
    const float squared=1-glm::dot(rotation,rotation);
    if (squared<.24f) throw std::runtime_error("Invalid packed wound content rotation");
    rotation[largest]=std::sqrt(squared);
    return rotation;
}

bool needsFullRopePoints(const viewer::ZombieContentPose& pose) {
    // A 45 cm rope normally fits. A large external impulse may stretch the
    // solver's anchors beyond the signed ten-bit millimetre range for a tick.
    for (std::size_t i=1; i<pose.points.size(); ++i) {
        const auto mm=glm::round((pose.points[i]-pose.points[0])*1000.f);
        if (!glm::all(glm::greaterThanEqual(mm,glm::vec3(-512))) ||
            !glm::all(glm::lessThanEqual(mm,glm::vec3(511)))) return true;
    }
    return false;
}
std::uint32_t packRopeOffset(glm::vec3 offset) {
    std::uint32_t packed=0;
    for (int i=0; i<3; ++i)
        packed|=std::uint32_t(std::lround(offset[i]*1000.f)+512)<<(10*i);
    return packed;
}
glm::vec3 unpackRopeOffset(std::uint32_t packed) {
    if (packed>>30) throw std::runtime_error("Invalid packed rope offset");
    glm::vec3 offset;
    for (int i=0; i<3; ++i)
        offset[i]=(int((packed>>(10*i))&1023)-512)*.001f;
    return offset;
}
} // namespace multiplayer
