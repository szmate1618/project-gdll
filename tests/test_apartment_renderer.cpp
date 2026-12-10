#include "apartment_fixture.hpp"
#include "interior_preview.hpp"
#include "floorplan_layer.hpp"
#include "interior_objects.hpp"
#include "ground_items.hpp"
#include "house_polygon.hpp"
#include "physics_scene.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "model_merge.hpp"
#include "renderer.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
using interior_preview::buildingModel;
using interior_preview::floorCutaway;
void capture(const std::filesystem::path& prefix, viewer::Model model, const std::string& flat) {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model),physics);
    viewer::BoxLayer boxes(physics); viewer::GroundItems items(physics);
    viewer::CollisionWorld collision(model,{},&doors);
    collision.setBoxes(&boxes); collision.setItemBoxes(&items.collisionBodies());
    viewer::FloorplanLayer floors(model,doors,collision);
    doors.setAngle(0,.7f); floors.update({doors.panel(0).center});
    require(floors.residentCount() == 1, "Apartment capture must generate its production floorplan");
    const auto& plan = floors.resident().begin()->second;
    require(!plan.apartments.empty(), "Apartment capture needs subdivided flats");
    viewer::PhysicsScene scene(physics,collision,model.boundsMin,model.boundsMax);
    const auto selected = std::find_if(plan.apartments.rbegin(),plan.apartments.rend(),[&](const auto& unit) {
        return flat.empty() ? unit.storey == 1 : unit.id == flat;
    });
    require(selected != plan.apartments.rend(), "Requested apartment does not exist in this building");
    viewer::InteriorObjects interiors(model,doors,flat.empty() ? 67 : 1);
    const std::size_t level = selected->storey;
    glm::vec3 observer{};
    std::size_t units = 0;
    for (const auto& unit : plan.apartments) if (unit.storey == level) {
        observer = doors.panel(unit.entryDoor).center - doors.panel(unit.entryDoor).outward*.65f;
        observer.y = plan.floorHeight(level)+1.65f;
        interiors.furnish(floors,collision,scene,boxes,items,0,{observer}); ++units;
    }
    require(units > 1 && items.count() > units*3, "Each activated flat needs its own physical furniture");
    for (const auto& unit : plan.apartments) if (unit.storey == level) {
        std::size_t contents = 0;
        for (const auto& pose : items.poses())
            contents += pose.body.center.y >= plan.floorHeight(level) && pose.body.center.y < plan.ceilingHeight(level) &&
                viewer::house_polygon::contains(unit.polygon,{pose.body.center.x,pose.body.center.z});
        require(contents >= 4, "Every requested flat must have physical contents in its own boundary");
    }
    for (int frame = 0; frame < 90; ++frame) { items.prepare(scene,&doors); physics->step(1.f/60); }
    for (const auto& door : plan.doors) doors.setAngle(door.id,door.panel.inward ? -1.45f : 1.45f);
    const std::array<viewer::Model,viewer::weaponIds.size()> weapons{};
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(1100,850); renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    renderer.updateDoors(doors); renderer.updateFloorplans(floors); renderer.setGroundItems(items,weapons);
    viewer::Camera camera; camera.setPosition(observer);
    const auto& last = *selected;
    glm::vec2 center(0); for (const auto p : last.polygon) center += p/float(last.polygon.size());
    const auto living = std::find_if(last.rooms.begin(),last.rooms.end(),[&](const auto index) {
        return plan.rooms[index].purpose == viewer::HouseRoom::Purpose::Living;
    });
    require(living != last.rooms.end(),"Interior capture needs the flat's living room");
    const auto& room=plan.rooms[*living];
    glm::vec2 low(std::numeric_limits<float>::max()),high(-low);
    for (const auto p : room.polygon) { low=glm::min(low,p); high=glm::max(high,p); }
    center=(low+high)*.5f;
    const glm::vec3 look(center.x,plan.roomFloor(room)+1.1f,center.y);
    float best=-1;
    for (const float x : {.12f,.88f,.25f,.75f,.5f}) for (const float z : {.12f,.88f,.25f,.75f,.5f}) {
        const auto p=glm::mix(low,high,glm::vec2(x,z));
        const glm::vec3 feet(p.x,plan.roomFloor(room)+.04f,p.y),eye=feet+glm::vec3(0,1.65f,0);
        const float distance=glm::distance(p,center);
        if (distance<=best || !viewer::house_polygon::contains(room.polygon,p) ||
            !collision.contacts(feet,.3f,1.8f,.002f).empty() || !collision.lineOfSight(eye,look)) continue;
        best=distance; camera.setPosition(eye);
    }
    require(best>=0,"Interior camera must stand in a clear living-room position");
    camera = camera.aimed(look-camera.position());
    renderer.render(camera);
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-inside.ppm");
    const auto& entry = doors.panel(last.entryDoor);
    auto eye = entry.center+entry.outward*1.5f; eye.y = observer.y;
    camera.setPosition(eye); camera=camera.aimed(entry.center+glm::vec3(0,.45f,0)-eye);
    renderer.render(camera);
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-landing.ppm");
    const auto mailboxes=std::find_if(plan.structure.draws.begin(),plan.structure.draws.end(),[](const auto& draw) {
        return draw.name == "apartment_common_mailboxes";
    });
    if (mailboxes!=plan.structure.draws.end()) {
        const auto& mesh=plan.structure.primitives.at(mailboxes->primitive);
        require(mesh.vertices.size()>=24,"Mailbox capture needs a complete box");
        glm::vec3 target(0);
        for (std::size_t i=0;i<24;++i) target+=mesh.vertices[i].position/24.f;
        auto lobbyEye=target+mesh.vertices[16].normal*1.35f; lobbyEye.y=plan.floorHeight(0)+1.65f;
        camera.setPosition(lobbyEye); camera=camera.aimed(target-camera.position());
        renderer.render(camera);
        if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-lobby.ppm");
    }

    auto visual = model; viewer::appendStaticModel(visual,viewer::Model(plan.structure));
    auto cutaway = floorCutaway(std::move(visual),plan.floorHeight(level));
    viewer::Renderer overview(cutaway,VIEWER_SHADER_DIR);
    overview.resize(1100,850); overview.setHaze(false); overview.setGroundFog(false); overview.setShadows(false);
    auto poses = items.poses();
    poses.erase(std::remove_if(poses.begin(),poses.end(),[&](const auto& pose) {
        return pose.body.center.y < plan.floorHeight(level) || pose.body.center.y >= plan.ceilingHeight(level);
    }),poses.end());
    viewer::GroundItems visible(std::make_shared<viewer::PhysicsWorld>(),true); visible.synchronize(poses);
    overview.setGroundItems(visible,weapons);
    const auto focus = (plan.minimum+plan.maximum)*.5f;
    const float span = std::max(plan.maximum.x-plan.minimum.x,plan.maximum.z-plan.minimum.z);
    const glm::vec3 target(focus.x,plan.floorHeight(level),focus.z);
    camera.setPosition(target+glm::vec3(span*.60f,span*.95f,span*.65f)); camera=camera.aimed(target-camera.position());
    overview.render(camera);
    if (!prefix.empty()) overview.writeScreenshot(prefix.string()+"-floor.ppm");
    viewer::Renderer::checkErrors("apartment production furnishing and floor cutaway");
    std::cout << plan.name << ": " << plan.apartments.size() << " flats; activated " << units
              << " on floor " << level << ", " << items.count() << " physical furniture objects\n";
}
}
int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3); glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(1100,850,"Apartment interior validation",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); int result = 0;
    try {
        viewer::initializeOpenGL();
        const std::filesystem::path prefix = argc > 1 ? argv[1] : "";
        if (!prefix.empty() && !prefix.parent_path().empty()) std::filesystem::create_directories(prefix.parent_path());
        capture(prefix,argc > 3 ? buildingModel(argv[2],argv[3]) : apartment_fixture::block(),argc > 4 ? argv[4] : "");
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
