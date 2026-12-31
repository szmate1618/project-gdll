#pragma once
#include "melee_sweep.hpp"
#include "zombie_hit.hpp"
#include "zombie_skeleton.hpp"

namespace viewer {
struct ZombieLayer;
struct ZombieMeleeContact {
    std::size_t id;
    MeleeSweepHit hit;
    std::optional<ZombieHitClaim> body;
    int joint = -1;
    std::optional<RagdollPart> corpsePart{};
};
// Borrows one authoritative population state. Refresh an actor immediately
// after a sever changes its living/physical pose; never retain across updates.
class ZombieMeleeQuery {
public:
    // Melee weapons can strike the same spot again even after opening a wound.
    ZombieMeleeQuery(ZombieLayer* layer, const std::vector<std::size_t>& ids, double seconds,
                     ZombieBodySurface surface = ZombieBodySurface::Intact);
    void refresh(std::size_t id);
    // For blunt downward strikes, include current loose bodies as impulse-only targets.
    void includeCorpses(glm::vec3 center, float radius);
    bool empty() const { return targets_.empty(); }
    std::vector<ZombieMeleeContact> cast(const MeleeSweep& sweep, bool jointsOnly) const;
private:
    struct Part {
        MeleeCollider collider;
        std::optional<ZombieHitClaim> body;
        glm::dmat4 claimInverse{1};
        int joint = -1;
        std::optional<RagdollPart> corpsePart{};
    };
    struct Target { std::size_t id; std::vector<Part> parts; };
    ZombieLayer* layer_;
    double seconds_;
    ZombieBodySurface surface_;
    std::vector<Target> targets_;
};
} // namespace viewer
