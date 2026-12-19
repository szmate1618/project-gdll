#include "water_forces.hpp"
#include "water_world.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr float density = 1000.f;
b3Vec3 vector(glm::vec3 v) { return {v.x,v.y,v.z}; }
glm::vec3 point(b3Vec3 p) { return {float(p.x),float(p.y),float(p.z)}; }
}

void WaterForces::prop(b3BodyId id, const std::vector<PropCollider>& parts, float displacement) {
    Body body{id,{}};
    body.probes.reserve(parts.size());
    for (const auto& part : parts) {
        const auto volume = float(colliderVolume(part));
        body.volume += volume;
        body.probes.push_back({part.center,part.halfExtents,part.rotation,volume});
    }
    if (displacement > 0) {
        for (auto& probe : body.probes) probe.volume *= displacement / body.volume;
        body.volume = displacement;
    }
    bodies_.insert_or_assign(b3StoreBodyId(id), std::move(body));
}

void WaterForces::limb(b3BodyId id, float radius, float halfLength, float tissueDensity) {
    // Anatomical collision capsules deliberately leave gaps around joints.
    // Infer displaced volume from segment mass instead of those narrow proxies.
    const float volume = b3Body_GetMass(id)/tissueDensity;
    const Probe probe{{0,0,0},{radius,radius+halfLength,radius},{1,0,0,0},volume};
    bodies_.insert_or_assign(b3StoreBodyId(id), Body{id,{probe},volume});
}

void WaterForces::enable(b3BodyId body, bool enabled) {
    const auto it = bodies_.find(b3StoreBodyId(body));
    if (it != bodies_.end()) it->second.enabled = enabled;
}
void WaterForces::remove(b3BodyId body) { bodies_.erase(b3StoreBodyId(body)); }

void WaterForces::apply(const WaterWorld& water, float dt) const {
    for (const auto& entry : bodies_) {
        const auto& body = entry.second;
        const auto id = body.id;
        if (!body.enabled || !b3Body_IsAwake(id) || b3Body_GetType(id) != b3_dynamicBody) continue;
        const auto bounds = b3Body_ComputeAABB(id);
        if (!water.overlaps(point(bounds.lowerBound),point(bounds.upperBound))) continue;
        const float mass = b3Body_GetMass(id);
        const auto transform = b3Body_GetTransform(id);
        const auto q = transform.q;
        const glm::quat rotation(q.s,q.v.x,q.v.y,q.v.z);
        for (const auto& probe : body.probes) {
            // Eight sub-volumes follow the part's local axes. Project each
            // one's vertical span to get continuous displacement as it rolls.
            const auto axes = glm::mat3_cast(rotation * probe.rotation);
            const auto h = probe.half * .5f;
            const float rise = glm::dot(h,glm::abs(glm::vec3(axes[0].y,axes[1].y,axes[2].y)));
            const float share = mass * (probe.volume / body.volume) / 8;
            const glm::vec3 center = rotation * probe.center;
            for (int i = 0; i < 8; ++i) {
                const auto offset = center + axes * (h * glm::vec3(i&1 ? 1 : -1,i&2 ? 1 : -1,i&4 ? 1 : -1));
                const auto p = b3OffsetPos(transform.p, vector(offset));
                const auto surface = water.surface(float(p.x),float(p.z));
                if (!surface) continue;
                const float wet = std::clamp(.5f + (surface->height-float(p.y))/(2*rise),0.f,1.f);
                if (wet <= 0) continue;
                const auto v = b3Body_GetWorldPointVelocity(id,p);
                const glm::vec3 relative(v.x-surface->current.x,v.y,v.z-surface->current.y);
                // Split each projected face across both layers. Limit the
                // per-step momentum change for hollow props and tiny items.
                const auto local = glm::transpose(axes)*relative;
                const float areaSpeed = 2*glm::dot(glm::abs(local),glm::vec3(h.y*h.z,h.x*h.z,h.x*h.y));
                const float drag = std::min(wet*(.5f*density*areaSpeed + 2*share),.28f*share/dt);
                const float lift = 9.8f * std::min(wet*density*probe.volume/8,4*share);
                const auto force = glm::vec3(0,lift,0) - drag*relative;
                b3Body_ApplyForce(id,vector(force),p,false);
            }
        }
    }
}
}
