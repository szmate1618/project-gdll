#pragma once

#include "collision_world.hpp"
#include "protocol.hpp"
#include <cmath>

namespace multiplayer {
// The displayed actor claims take precedence on both peers. Preview passes no
// damage tick, so only the accepted server shot can break glass.
template<class Receive>
void tracePelletImpacts(const viewer::CollisionWorld& world,glm::vec3 origin,
                        const std::vector<glm::vec3>& directions,const FirearmShot& shot,
                        std::optional<std::uint32_t> damageTick,Receive receive) {
    std::array<bool,maxFirearmHits> claimed{};
    for (const auto& h:shot.hits) claimed.at(h.pellet)=true;
    for (const auto& h:shot.dogHits) claimed.at(h.pellet)=true;
    const float fov=shot.scope==2 ? 1.f : shot.scope==1 ? 10.f : 60.f;
    const float projectionY=1.f/std::tan(glm::radians(fov*.5f));
    for (std::size_t i=0;i<directions.size();++i) {
        if (claimed.at(i)) continue;
        const auto impact=world.tracePellet(origin,directions[i],projectionY,damageTick);
        if (impact.building) receive(*impact.building);
    }
}
} // namespace multiplayer
