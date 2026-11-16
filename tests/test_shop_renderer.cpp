#include "shop_fixture.hpp"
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
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void capture(const std::filesystem::path& prefix,viewer::Model model) {
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model),physics);
    require(doors.count()>0,"Shop capture needs a mapped exterior door");
    viewer::BoxLayer boxes(physics); viewer::GroundItems items(physics);
    viewer::CollisionWorld collision(model,{},&doors);
    collision.setBoxes(&boxes); collision.setItemBoxes(&items.collisionBodies());
    viewer::FloorplanLayer floors(model,doors,collision);
    doors.setAngle(0,1.4f); floors.update({doors.panel(0).center});
    require(floors.residentCount()==1,"Shop capture must stream its production interior");
    const auto& plan=floors.resident().begin()->second;
    require(plan.shop!=viewer::HouseFloorplan::ShopKind::None,"Selected building must fit a small-shop interior");
    viewer::PhysicsScene scene(physics,collision,model.boundsMin,model.boundsMax);
    viewer::InteriorObjects interiors(model,doors,42);
    const auto added=interiors.furnish(floors,collision,scene,boxes,items,0,{doors.panel(0).center});
    require(added>=3 && items.count()==added && boxes.count()==0,"Shop activation must create native furnishings");
    require(interiors.furnish(floors,collision,scene,boxes,items)==0,"Shop rendering must not duplicate its contents");
    for (int frame=0;frame<120;++frame) { items.prepare(scene,&doors); physics->step(1.f/60); }
    for (const auto& door:plan.doors) doors.setAngle(door.id,door.panel.inward ? -1.45f : 1.45f);
    const std::array<viewer::Model,viewer::weaponIds.size()> weapons{};
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(1100,850); renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    renderer.updateDoors(doors); renderer.updateFloorplans(floors); renderer.setGroundItems(items,weapons);
    const auto room=std::find_if(plan.rooms.begin(),plan.rooms.end(),[](const auto& r) {
        return r.purpose==viewer::HouseRoom::Purpose::SalesFloor;
    });
    require(room!=plan.rooms.end(),"Shop preview needs a sales floor");
    glm::vec2 low(std::numeric_limits<float>::max()),high(-low);
    for (const auto p:room->polygon) { low=glm::min(low,p); high=glm::max(high,p); }
    const auto center=(low+high)*.5f;
    viewer::Camera camera; float best=-1;
    for (const float x:{.12f,.88f,.25f,.75f,.5f}) for (const float z:{.12f,.88f,.25f,.75f,.5f}) {
        const auto p=glm::mix(low,high,glm::vec2(x,z));
        const glm::vec3 feet(p.x,plan.roomFloor(*room)+.04f,p.y);
        const float distance=glm::distance(p,center);
        if (distance<=best || !viewer::house_polygon::contains(room->polygon,p) ||
            !collision.contacts(feet,.3f,1.8f,.002f).empty()) continue;
        best=distance; camera.setPosition(feet+glm::vec3(0,1.65f,0));
    }
    require(best>=0,"Shop camera must stand in a clear customer area");
    camera=camera.aimed(glm::vec3(center.x,plan.floorHeight(0)+1.1f,center.y)-camera.position());
    renderer.render(camera);
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-inside.ppm");

    auto visual=model; viewer::appendStaticModel(visual,viewer::Model(plan.structure));
    auto cutaway=interior_preview::floorCutaway(std::move(visual),plan.floorHeight(0));
    viewer::Renderer overview(cutaway,VIEWER_SHADER_DIR);
    overview.resize(1100,850); overview.setHaze(false); overview.setGroundFog(false); overview.setShadows(false);
    auto poses=items.poses();
    poses.erase(std::remove_if(poses.begin(),poses.end(),[&](const auto& pose) {
        return pose.body.center.y<plan.floorHeight(0) || pose.body.center.y>=plan.ceilingHeight(0);
    }),poses.end());
    viewer::GroundItems visible(std::make_shared<viewer::PhysicsWorld>(),true); visible.synchronize(poses);
    overview.setGroundItems(visible,weapons);
    const float span=std::max(plan.maximum.x-plan.minimum.x,plan.maximum.z-plan.minimum.z);
    const auto middle=(plan.minimum+plan.maximum)*.5f;
    const glm::vec3 target(middle.x,plan.floorHeight(0),middle.z);
    camera.setPosition(target+glm::vec3(span*.60f,span*.95f,span*.65f)); camera=camera.aimed(target-camera.position());
    overview.render(camera);
    if (!prefix.empty()) overview.writeScreenshot(prefix.string()+"-floor.ppm");
    viewer::Renderer::checkErrors("small shop production layout, furniture and physics");
    std::cout<<plan.name<<": "<<plan.rooms.size()<<" rooms, "<<plan.doors.size()<<" internal doors, "
             <<items.count()<<" physical shop objects after settling\n";
}
}
int main(int argc,char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3); glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(1100,850,"Shop interior validation",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); int result=0;
    try {
        viewer::initializeOpenGL(); const std::filesystem::path prefix=argc>1 ? argv[1] : "";
        if (!prefix.empty() && !prefix.parent_path().empty()) std::filesystem::create_directories(prefix.parent_path());
        capture(prefix,argc>3 ? interior_preview::buildingModel(argv[2],argv[3]) : shop_fixture::shop());
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; result=1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
