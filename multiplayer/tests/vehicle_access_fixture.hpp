#pragma once
#include "server/world.hpp"
#include <algorithm>
#include <cmath>

namespace multiplayer::vehicle_fixture {
// Aim an ordinary on-foot command through the selected opening. Join applies
// a one-metre X offset per player, so compensate when positioning the fixture.
inline Command approach(Scene& scene, std::size_t seat, int offset = 0) {
    auto& cars = *scene.vehicles;
    const auto& layout = cars.panelLayout(0);
    const auto part = viewer::vehicleOpening(layout,seat);
    const auto& h = layout.hinges.at(viewer::partIndex(part));
    const auto& leaf = *std::find_if(layout.areas.begin(),layout.areas.end(),[&](const auto& a){return a.part==part;});
    const bool trunk = seat == viewer::vehicleTrunk;
    const auto outward = trunk ? glm::vec3(0,0,-h.axis.x) : glm::vec3(h.axis.y,0,0);
    const auto box = cars.pose(0).chassis;
    const auto direction = box.rotation * -outward;
    scene.spawnEye = box.center + box.rotation * (leaf.point(trunk?.5f:.68f,1)+outward*.78f);
    scene.spawnEye.y = 1.7f;
    scene.spawnEye.x -= offset;
    cars.movePanel(0,part,255);
    Command command;
    command.movement.yawDegrees = glm::degrees(std::atan2(direction.z,direction.x));
    command.movement.forward = 1;
    command.movement.crouch = !trunk && viewer::partIndex(part)!=seat;
    return command;
}
inline std::uint64_t walk(World& world, std::uint32_t id, Command command, std::uint32_t competitor=0) {
    const auto attempt=world.snapshot(id).missionAttempt;
    command.sequence = world.players().at(id).resolved;
    for (int i=0;i<24;++i) {
        ++command.sequence;
        if (i==23) command.movement = {};
        world.submit(id,Commands{{command},0,{},attempt});
        if (competitor) world.submit(competitor,Commands{{command},0,{},attempt});
        world.step();
    }
    for (int i=0;i<50;++i) world.step();
    return command.sequence;
}
inline std::uint64_t drive(World& world, std::uint32_t id) {
    Command command;
    command.sequence = world.players().at(id).resolved+1;
    const auto attempt=world.snapshot(id).missionAttempt;
    command.contextAction = true;
    world.submit(id,Commands{{command},0,{},attempt});
    world.submit(id,Commands{{command},0,{},attempt});
    world.step();
    return command.sequence;
}
inline std::uint64_t leave(World& world, std::uint32_t id, Command approach) {
    approach.movement.crouch = false;
    approach.movement.yawDegrees = std::remainder(approach.movement.yawDegrees+180,360.f);
    return walk(world,id,approach);
}
}
