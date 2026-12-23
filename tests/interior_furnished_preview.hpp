#pragma once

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

namespace interior_preview {
inline void requireFurnished(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
inline void captureFurnishedInterior(const std::filesystem::path& prefix,viewer::Model model,
    viewer::HouseFloorplan::IndustrialKind expected=viewer::HouseFloorplan::IndustrialKind::None,
    bool checkBeamDepth=false) {
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model),physics);
    requireFurnished(doors.count()>0,"Interior capture needs a mapped exterior door");
    viewer::BoxLayer boxes(physics); viewer::GroundItems items(physics);
    viewer::CollisionWorld collision(model,{},&doors);
    collision.setBoxes(&boxes); collision.setItemBoxes(&items.collisionBodies());
    viewer::FloorplanLayer floors(model,doors,collision);
    doors.setAngle(0,1.4f); floors.update({doors.panel(0).center});
    requireFurnished(floors.residentCount()==1,"Interior capture must stream its production interior");
    const auto& plan=floors.resident().begin()->second;
    requireFurnished(expected==viewer::HouseFloorplan::IndustrialKind::None ?
        plan.shop!=viewer::HouseFloorplan::ShopKind::None : plan.industrial==expected,
        "Selected building must fit the requested furnishing profile");
    viewer::PhysicsScene scene(physics,collision,model.boundsMin,model.boundsMax);
    viewer::InteriorObjects interiors(model,doors,42);
    const auto added=interiors.furnish(floors,collision,scene,boxes,items,0,{doors.panel(0).center});
    requireFurnished(added>=3 && items.count()==added && boxes.count()==0,"Interior activation must create native furnishings");
    requireFurnished(interiors.furnish(floors,collision,scene,boxes,items)==0,"Interior rendering must not duplicate its contents");
    for (int frame=0;frame<120;++frame) { items.prepare(scene,&doors); physics->step(1.f/60); }
    for (const auto& door:plan.doors) doors.setAngle(door.id,door.panel.inward ? -1.45f : 1.45f);
    const std::array<viewer::Model,viewer::weaponIds.size()> weapons{};
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(1100,850); renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    renderer.updateDoors(doors); renderer.updateFloorplans(floors); renderer.setGroundItems(items,weapons);
    const auto purpose=expected==viewer::HouseFloorplan::IndustrialKind::Garage ? viewer::HouseRoom::Purpose::Garage :
        expected==viewer::HouseFloorplan::IndustrialKind::Workshop ? viewer::HouseRoom::Purpose::Workshop :
        expected==viewer::HouseFloorplan::IndustrialKind::Warehouse ? viewer::HouseRoom::Purpose::Warehouse :
        viewer::HouseRoom::Purpose::SalesFloor;
    const auto room=std::find_if(plan.rooms.begin(),plan.rooms.end(),[&](const auto& r) {
        return r.purpose==purpose && r.storey==0;
    });
    requireFurnished(room!=plan.rooms.end(),"Interior preview needs an operational room");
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
    requireFurnished(best>=0,"Interior camera must stand in clear operational space");
    camera=camera.aimed(glm::vec3(center.x,plan.floorHeight(0)+1.1f,center.y)-camera.position());
    renderer.render(camera);
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-inside.ppm");
    if (checkBeamDepth) {
        const auto depth = [&] {
            std::vector<float> pixels(1100*850);
            glReadPixels(0,0,1100,850,GL_DEPTH_COMPONENT,GL_FLOAT,pixels.data());
            return pixels;
        };
        renderer.setDayNightLighting(viewer::dayNightLighting(12));
        renderer.setFlashlight(false);
        renderer.render(camera);
        requireFurnished(!renderer.sceneStats().earlyItemDepth, "Unlit warehouse submitted early item depth");
        const auto reference=depth();
        renderer.setFlashlight(true);
        renderer.render(camera);
        requireFurnished(renderer.sceneStats().earlyItemDepth && depth()==reference,
            "Early furniture depth must preserve the camera's final depth at noon");
        GLboolean mask[4]{};
        glGetBooleanv(GL_COLOR_WRITEMASK,mask);
        requireFurnished(mask[0] && mask[1] && mask[2] && mask[3] && !glIsEnabled(GL_POLYGON_OFFSET_FILL),
            "Early furniture depth leaked draw state");
    }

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
    viewer::Renderer::checkErrors("production interior layout, furniture and physics");
    std::cout<<plan.name<<": "<<plan.rooms.size()<<" rooms, "<<plan.doors.size()<<" internal doors, "
             <<items.count()<<" physical interior objects after settling\n";
}
} // namespace interior_preview
