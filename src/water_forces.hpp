#pragma once

#include "prop_collider.hpp"
#include <box3d/id.h>
#include <unordered_map>
#include <vector>

namespace viewer {
class WaterWorld;

// Registered shapes are local to the body. untrackBodyMotion retires them.
class WaterForces {
public:
    void prop(b3BodyId body, const std::vector<PropCollider>& parts, float displacement);
    void limb(b3BodyId body, float radius, float halfLength, float density);
    void enable(b3BodyId body, bool enabled);
    void remove(b3BodyId body);
    void apply(const WaterWorld& water, float dt) const;
private:
    struct Probe {
        glm::vec3 center, half;
        glm::quat rotation;
        float volume;
    };
    struct Body {
        b3BodyId id;
        std::vector<Probe> probes;
        float volume = 0;
        bool enabled = true;
    };
    std::unordered_map<std::uint64_t,Body> bodies_;
};
}
