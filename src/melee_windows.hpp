#pragma once
#include "melee_sweep.hpp"
#include "vehicle_panels.hpp"
#include <cstdint>
#include <vector>

namespace viewer {
class CollisionWorld;
struct MeleeSwingSample;

// Swords and axes sweep through glass outside the rigid-body solver. Build
// nearby pane triangles once per attack update, then reuse for all substeps.
class MeleeWindows {
public:
    MeleeWindows(const CollisionWorld& world,glm::vec3 eye);
    bool empty() const { return targets_.empty(); }
    void strike(const MeleeSweep& sweep,const MeleeSwingSample& motion,glm::vec3 velocity,
                float mass,double seconds,float limit=1) const;
private:
    struct Target {
        std::uint32_t id;
        std::array<MeleeCollider,2> faces;
        glm::vec3 normal;
        VehiclePart pane=VehiclePart::None;
    };
    const CollisionWorld& world_;
    glm::vec3 eye_;
    std::vector<Target> targets_;
};

// Thrusts and crafted tools stop on world geometry, including the moving
// panel and remaining rails, so replace the original solid wall locally.
std::vector<MeleeCollider> meleeSceneFaces(const CollisionWorld& world,glm::vec3 low,glm::vec3 high);
} // namespace viewer
