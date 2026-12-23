#pragma once

#include "zombie_contents.hpp"

namespace multiplayer {
// The key includes the owner and persistent piece number. The first point or
// rigid centre stays in float world coordinates, even far from the map origin.
std::uint32_t packWoundRotation(glm::quat rotation);
glm::quat unpackWoundRotation(std::uint32_t packed);
bool needsFullRopePoints(const viewer::ZombieContentPose& pose);
std::uint32_t packRopeOffset(glm::vec3 offset);
glm::vec3 unpackRopeOffset(std::uint32_t packed);
inline std::size_t woundPoseBytes(const viewer::ZombieContentPose& pose) {
    return pose.rope() ? 16 + pose.segments*(needsFullRopePoints(pose) ? 12 : 4) : 20;
}
} // namespace multiplayer
