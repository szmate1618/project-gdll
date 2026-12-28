#pragma once

#include "scene.hpp"

namespace test_replication {
// Playback samples use the open, origin-centered navigation fixture. The
// asset used to load shared resources has a small floor near (120, -75).
inline void usePlaybackFloor(multiplayer::Scene& scene) {
    viewer::Model model;
    viewer::Primitive floor;
    for (const auto p : {glm::vec3(-200,0,-200), {-200,0,200}, {200,0,200}, {200,0,-200}})
        floor.vertices.push_back({p});
    floor.indices = {0,1,2,0,2,3};
    model.primitives.push_back(std::move(floor));
    model.draws.push_back({0,glm::mat4(1),"terrain"});
    auto& collision = *scene.collision;
    collision = viewer::CollisionWorld(model, {}, scene.doors.get());
    collision.encloseMap();
    collision.setVehicles(scene.vehicles.get());
    collision.setBoxes(scene.boxes.get());
    collision.setItemBoxes(&scene.groundItems->collisionBodies());
    collision.setCharacterContacts(scene.zombieCollisions->source());
}
} // namespace test_replication
