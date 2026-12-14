#pragma once

#include "fps_controller.hpp"
#include "model.hpp"
#include "player_rig.hpp"
#include "stair_geometry.hpp"

namespace locomotion {
constexpr float vaultLane = 12.f; // X centre, beyond the flat running lane.
constexpr float climbLane = -12.f;
constexpr glm::vec3 carrySpawn{-25, 1.7f, 3};
struct Parcel {
    glm::vec3 center{};
    glm::quat rotation{1, 0, 0, 0};
    static constexpr glm::vec3 extent{.20f, .14f, .16f};
};
viewer::FPSInput carryReplay(float seconds);
Parcel carryTargets(float seconds, glm::vec3 root, viewer::PlayerUpperBody& body);
constexpr glm::vec3 terrainSpawn{24, 1.7f, 1.5f};
viewer::FPSInput terrainReplay(float seconds);
constexpr glm::vec3 ledgeSpawn{18.f, 1.7f, 3.2f};
viewer::FPSInput ledgeReplay(float seconds);
viewer::FPSInput traversalReplay(float seconds);
viewer::FPSInput directionReplay(float seconds);
constexpr glm::vec3 curveSpawn{0, 1.7f, 20.f};
viewer::FPSInput curveReplay(float seconds);
constexpr glm::vec3 transitionSpawn{0, 1.7f, 23.f};
viewer::FPSInput transitionReplay(float seconds);
constexpr glm::vec3 diagonalSpawn{0, 1.7f, 27.f};
viewer::FPSInput diagonalReplay(float seconds);
constexpr glm::vec3 interruptionSpawn{0, 1.7f, 30.f};
viewer::FPSInput interruptionReplay(float seconds);
viewer::FPSInput turnReplay(float seconds);
constexpr glm::vec3 stairSpawn{-18.f, 1.7f, 1.f};
const std::vector<viewer::StairFlight>& stairs();
viewer::FPSInput stairReplay(float seconds);
// Start in the flat lane leading to the wall.
constexpr glm::vec3 stopSpawn{4, 1.7f, 16.5f};
viewer::FPSInput stopReplay(float seconds);
// The controller uses a ramp beneath the visible staircase.
viewer::Model course(bool drawSteps = false);
}
