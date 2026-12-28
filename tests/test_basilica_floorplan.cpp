#include "authored_floorplan.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "fps_controller.hpp"
#include "house_navigation.hpp"
#include "physics_world.hpp"
#include "prepared_map.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
void check(const std::filesystem::path& path) {
    const std::string name = "building_relation_4124682_0";
    viewer::MapSource source(path);
    auto model = viewer::loadSceneMap(source);
    const auto& prepared = *model.authoredFloorplans.at(name);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    std::vector<std::size_t> panels;
    for (std::size_t i = 0; i < doors.count(); ++i)
        if (model.draws.at(doors.panel(i).draw).name.rfind(name + "_doors", 0) == 0) panels.push_back(i);
    require(panels.size() == 4, "Both street and balcony pairs must be retained");
    viewer::CollisionWorld world(model, {}, &doors);
    viewer::FloorplanLayer layer(model, doors, world);
    for (const auto id : panels) doors.setAngle(id, -1.55f);
    layer.update({doors.panel(panels.front()).center});
    const auto& plan = layer.resident().at(name);
    require(plan.kind == viewer::HouseFloorplan::Kind::AuthoredBuilding && plan.upperFloors.size() == 3,
            "Basilica must stream the authored split levels");
    require(plan.stairs.size() == 8 && plan.rooms.size() > 40, "Missing church or monastery rooms and stairs");
    const auto* graph = layer.navigationGraph(name);
    require(graph != nullptr, "No navigation graph for the basilica");
    const auto point = [&](float x, float y, std::size_t storey) {
        const auto p = prepared.origin + prepared.u * x + prepared.v * y;
        return glm::vec3(p.x, plan.floorHeight(storey), p.y);
    };
    const auto court = point(-12, 52, 2);
    require(!plan.contains({court.x, court.z}), "Preserve the open cloister courtyard");
    const auto centre = point(0, 18, 2), bench = point(2, 18, 2);
    const auto nave = graph->roomAt(centre);
    require(nave && plan.rooms[*nave].label == "Nave" && graph->walkable(*nave, {centre.x, centre.z}) &&
            !graph->walkable(*nave, {bench.x, bench.z}), "Nave navigation must distinguish the central aisle from the pews");
    require(world.lineOfSight(centre + glm::vec3(0, .1f, 0), centre + glm::vec3(0, 5, 0)),
            "Organ loft floor must not extend across the nave");
    require(!world.lineOfSight(bench + glm::vec3(0, .1f, 0), bench + glm::vec3(0, 1, 0)),
            "A pew must also stop physical movement");
    for (const auto id : panels)
        require(graph->reachesAllRooms({id}), "Unreachable room from basilica door " + std::to_string(id));
    for (const auto& stair : plan.stairs) {
        const auto label = plan.rooms.at(stair.room).label;
        for (float t : {.05f, .25f, .5f, .75f, .95f}) {
            const auto p = glm::mix(stair.bottom, stair.top, t);
            const auto ground = world.groundAt(p.x, p.z, p.y - .05f, p.y + .05f);
            require(ground && std::abs(ground->height - p.y) < .02f, "Missing ramp support in " + label);
            require(world.lineOfSight(p + glm::vec3(0, .1f, 0), p + glm::vec3(0, 1.9f, 0)),
                    "Missing head clearance in " + label);
        }
        for (bool ascending : {true, false}) {
            const auto from = ascending ? stair.bottom : stair.top;
            const auto to = ascending ? stair.top : stair.bottom;
            const auto dir = glm::normalize((to-from) * glm::vec3(1, 0, 1));
            viewer::FPSController player;
            player.teleport(from - .55f * dir + glm::vec3(0, .003f, 0));
            viewer::FPSInput walk;
            walk.forward = 1;
            walk.yawDegrees = glm::degrees(std::atan2(dir.z, dir.x));
            for (int i = 0; i < 600 && glm::dot(player.feet()-to, dir) < .45f; ++i)
                player.update(1.f / 60, walk, world);
            require(glm::distance(player.feet(), to + .45f * dir) < .2f,
                    "Player blocked on the stairs in " + label);
        }
    }
}
}
int main(int argc, char** argv) {
    try { check(argc > 1 ? argv[1] : BASILICA_FIXTURE); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
