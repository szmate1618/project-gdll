#include "renderer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "interior_fixture.hpp"
#include "interior_furniture.hpp"
#include "item_model_geometry.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "house_floorplan.hpp"
#include "physics_scene.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width = 1000, height = 760;
constexpr float floorY = 0;
using viewer::FurnitureKind;
constexpr auto kinds = viewer::furnitureKinds;

std::string assetName(FurnitureKind kind) {
    auto name = viewer::furnitureItem(kind).prototype().substr(std::string("furniture_").size());
    std::replace(name.begin(),name.end(),'_','-');
    return name;
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<unsigned char> pixels() {
    std::vector<unsigned char> result(width*height*3);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,result.data());
    return result;
}

std::size_t changedPixels(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < a.size(); i += 3)
        if (std::abs(int(a[i])-int(b[i])) + std::abs(int(a[i+1])-int(b[i+1])) +
            std::abs(int(a[i+2])-int(b[i+2])) > 24) ++count;
    return count;
}

// GroundItems centers the collider frame on the authored bounds. Restore the
// asset's floor origin here so previews show the same geometry as placement.
void add(viewer::GroundItems& ground, FurnitureKind kind, glm::vec3 floor,
         glm::quat rotation = {1,0,0,0}) {
    const auto& item = viewer::furnitureItem(kind);
    const auto bounds = viewer::itemModelBounds(item.inventory().model);
    ground.add(item,0,{},floor + rotation*((bounds.minimum+bounds.maximum)*.5f),{},rotation);
}

void addPillow(viewer::GroundItems& ground, glm::vec3 bedFloor) {
    const auto& parts = viewer::furnitureItem(FurnitureKind::Bed).inventory().model.parts;
    const auto mattress = std::find_if(parts.begin(),parts.end(),[](const auto& part) { return part.name == "mattress"; });
    require(mattress != parts.end(),"Bed preview needs the actual mattress support");
    const auto bounds = viewer::itemModelBounds(viewer::furnitureItem(FurnitureKind::Pillow).inventory().model);
    const glm::vec3 floor(mattress->center.x,
        mattress->center.y + mattress->size.y*.5f - bounds.minimum.y + .002f,
        mattress->center.z - mattress->size.z*.5f + .36f);
    add(ground,FurnitureKind::Pillow,bedFloor+floor);
}

void addOnPart(viewer::GroundItems& ground, FurnitureKind parent, glm::vec3 parentFloor,
               const char* partName, FurnitureKind child, glm::vec2 offset = {}) {
    const auto& parts = viewer::furnitureItem(parent).inventory().model.parts;
    const auto part = std::find_if(parts.begin(),parts.end(),[&](const auto& value) { return value.name == partName; });
    require(part != parts.end(),"Household preview needs a real support surface");
    add(ground,child,parentFloor+part->center+glm::vec3(offset.x,part->size.y*.5f+.002f,offset.y));
}

viewer::Camera closeCamera(FurnitureKind kind) {
    const auto bounds = viewer::itemModelBounds(viewer::furnitureItem(kind).inventory().model);
    const auto center = (bounds.minimum+bounds.maximum)*.5f;
    const float radius = glm::length(bounds.maximum-bounds.minimum)*.5f;
    viewer::Camera camera;
    camera.setPosition(center + glm::normalize(glm::vec3(1.2f,.85f,1.5f))*(radius*2.55f));
    return camera.aimed(center-camera.position());
}

void verifyAndCapture(const std::filesystem::path& prefix) {
    auto floor = viewer::BoxLayer::unitCube();
    floor.materials[0].baseColor = {.47f,.45f,.40f,1};
    floor.draws.push_back({0,glm::translate(glm::mat4(1),glm::vec3(0,-.05f,0))*
        glm::scale(glm::mat4(1),glm::vec3(24,.1f,24)),"floor"});
    floor.boundsMin = {-12,-.1f,-12}; floor.boundsMax = {12,0,12};
    const std::array<viewer::Model,viewer::weaponIds.size()> weaponModels{};
    viewer::Renderer renderer(floor,std::filesystem::path(VIEWER_ITEM_ROOT)/"shaders");
    renderer.resize(width,height);
    renderer.setShadows(false); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setFlashlight(false);
    viewer::SunLighting lighting;
    lighting.direction = glm::normalize(glm::vec3(-.5f,.85f,.7f));
    renderer.setLighting(lighting);
    viewer::GroundItems absent(std::make_shared<viewer::PhysicsWorld>());

    for (std::size_t i = 0; i < kinds.size(); ++i) {
        viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
        const auto camera = closeCamera(kinds[i]);
        renderer.setGroundItems(absent,weaponModels); renderer.render(camera);
        const auto before = pixels();
        add(ground,kinds[i],{0,floorY,0});
        renderer.setGroundItems(ground,weaponModels); renderer.render(camera);
        const auto visible = changedPixels(before,pixels());
        std::cout << assetName(kinds[i]) << ": " << visible << " furniture pixels\n";
        require(visible > 1500,"Furniture was not visible in its close preview");
        require(glGetError() == GL_NO_ERROR,"Furniture rendering produced an OpenGL error");
        if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-"+assetName(kinds[i])+".ppm");
    }

    viewer::GroundItems gallery(std::make_shared<viewer::PhysicsWorld>());
    add(gallery,FurnitureKind::Sofa,{-2.1f,floorY,-1.7f});
    add(gallery,FurnitureKind::DiningTable,{-1.6f,floorY,1.5f});
    add(gallery,FurnitureKind::Chair,{1.0f,floorY,1.55f},glm::angleAxis(glm::radians(-18.f),glm::vec3(0,1,0)));
    const glm::vec3 bedFloor(2.0f,floorY,-1.6f);
    add(gallery,FurnitureKind::Bed,bedFloor);
    addPillow(gallery,bedFloor);
    add(gallery,FurnitureKind::KitchenCupboard,{0,floorY,-3.4f});
    viewer::Camera camera;
    camera.setPosition({3.8f,3.2f,4.3f});
    camera = camera.aimed(glm::vec3(0,.45f,-.5f)-camera.position());
    renderer.setGroundItems(gallery,weaponModels); renderer.setShadows(true); renderer.render(camera);
    require(glGetError() == GL_NO_ERROR,"Furniture gallery produced an OpenGL error");
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-gallery.ppm");

    viewer::GroundItems household(std::make_shared<viewer::PhysicsWorld>());
    add(household,FurnitureKind::Wardrobe,{-3.8f,0,-1.8f});
    add(household,FurnitureKind::Refrigerator,{-2,0,-1.8f});
    const glm::vec3 shelfFloor(2,0,-1.8f);
    add(household,FurnitureKind::ShelvingUnit,shelfFloor);
    addOnPart(household,FurnitureKind::ShelvingUnit,shelfFloor,"shelf_middle",FurnitureKind::PottedPlant,{-.2f,0});
    addOnPart(household,FurnitureKind::ShelvingUnit,shelfFloor,"shelf_upper",FurnitureKind::FamilyPhotograph,{.15f,0});
    add(household,FurnitureKind::Cooker,{-2.8f,0,.3f});
    add(household,FurnitureKind::WashingMachine,{-.8f,0,.3f});
    add(household,FurnitureKind::Toilet,{.8f,0,.3f});
    const glm::vec3 tableFloor(-.8f,0,2.4f);
    add(household,FurnitureKind::DiningTable,tableFloor);
    addOnPart(household,FurnitureKind::DiningTable,tableFloor,"tabletop",FurnitureKind::PottedPlant,{-.5f,-.05f});
    addOnPart(household,FurnitureKind::DiningTable,tableFloor,"tabletop",FurnitureKind::FamilyPhotograph,{.46f,-.08f});
    addOnPart(household,FurnitureKind::DiningTable,tableFloor,"tabletop",FurnitureKind::Mug,{-.12f,.14f});
    addOnPart(household,FurnitureKind::DiningTable,tableFloor,"tabletop",FurnitureKind::Plate,{.18f,.16f});
    add(household,FurnitureKind::Slipper,{1.8f,0,2.6f});
    add(household,FurnitureKind::Slipper,{2.04f,0,2.6f});
    camera.setPosition({5.1f,4.3f,6.8f});
    camera = camera.aimed(glm::vec3(-.6f,.7f,.2f)-camera.position());
    renderer.setGroundItems(household,weaponModels); renderer.render(camera);
    require(glGetError() == GL_NO_ERROR,"Household additions produced an OpenGL error");
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-household-gallery.ppm");
}

void captureHomeAdditions(const std::filesystem::path& prefix) {
    auto model = viewer::BoxLayer::unitCube();
    model.materials[0].baseColor = {.54f,.51f,.44f,1};
    model.draws.push_back({0,glm::translate(glm::mat4(1),{0,-.05f,0})*
        glm::scale(glm::mat4(1),{12,.1f,10}),"terrain"});
    model.draws.push_back({0,glm::translate(glm::mat4(1),{0,1.4f,-2.54f})*
        glm::scale(glm::mat4(1),{9,2.8f,.08f}),"preview_wall"});
    model.boundsMin = {-6,-.1f,-5}; model.boundsMax = {6,2.8f,5};
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems items(physics);
    viewer::CollisionWorld collision(model);
    collision.setItemBoxes(&items.collisionBodies());
    viewer::PhysicsScene scene(physics,collision,model.boundsMin,model.boundsMax);
    add(items,FurnitureKind::KitchenSink,{-3.4f,0,-1});
    add(items,FurnitureKind::Washbasin,{-1.8f,0,-1.2f});
    const glm::vec3 bedside(-.3f,0,-.8f), stand(1.2f,0,-1);
    add(items,FurnitureKind::BedsideCabinet,bedside);
    addOnPart(items,FurnitureKind::BedsideCabinet,bedside,"top",FurnitureKind::TableLamp);
    add(items,FurnitureKind::BedsideCabinet,stand);
    addOnPart(items,FurnitureKind::BedsideCabinet,stand,"top",FurnitureKind::Television);
    add(items,FurnitureKind::Rug,{-1.1f,.002f,1.3f});
    add(items,FurnitureKind::LaundryBasket,{.8f,0,1.2f});
    add(items,FurnitureKind::TeddyBear,{1.65f,0,1.5f});
    for (const auto kind : {FurnitureKind::Radiator,FurnitureKind::WallClock}) {
        const auto item = viewer::furnitureItem(kind).withTag("wall_mounted");
        const auto bounds = viewer::itemModelBounds(item.inventory().model);
        const glm::vec3 origin(2.8f,kind == FurnitureKind::Radiator ? .12f : 1.6f,
            -2.5f-bounds.minimum.z+.025f);
        items.add(item,0,{},origin+(bounds.minimum+bounds.maximum)*.5f);
    }
    for (int frame=0;frame<120;++frame) { items.prepare(scene); physics->step(1.f/60); }
    const std::array<viewer::Model,viewer::weaponIds.size()> weaponModels{};
    viewer::Renderer renderer(model,std::filesystem::path(VIEWER_ITEM_ROOT)/"shaders");
    renderer.resize(width,height); renderer.setShadows(true); renderer.setHaze(false);
    renderer.setGroundFog(false); renderer.setFlashlight(false);
    viewer::SunLighting light; light.direction=glm::normalize(glm::vec3(-.5f,.85f,.7f));
    renderer.setLighting(light); renderer.setGroundItems(items,weaponModels);
    viewer::Camera camera; camera.setPosition({5,4.3f,6.9f});
    camera=camera.aimed(glm::vec3(-.4f,.75f,-.1f)-camera.position());
    renderer.render(camera);
    require(glGetError()==GL_NO_ERROR,"Home fixture gallery produced an OpenGL error");
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-home-additions.ppm");
}

void captureFurnishedRoom(const std::filesystem::path& prefix) {
    // Placement and physics keep the complete house. Only the capture model
    // removes its roof and the two walls nearest the camera.
    const auto node = glm::scale(glm::mat4(1),glm::vec3(.55f,1,.55f));
    auto model = interior_fixture::town(false,node);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model),physics);
    viewer::GroundItems items(physics);
    viewer::CollisionWorld collision(model,{},&doors);
    collision.setItemBoxes(&items.collisionBodies());
    viewer::PhysicsScene scene(physics,collision,model.boundsMin,model.boundsMax);
    viewer::HouseFloorplan plan;
    plan.name = "building_furniture_cutaway";
    plan.floor = 0; plan.ceiling = 3.5f;
    plan.minimum = {-3.85f,0,-3.3f}; plan.maximum = {3.85f,3.5f,3.3f};
    plan.footprint = {{-3.85f,-3.3f},{3.85f,-3.3f},{3.85f,3.3f},{-3.85f,3.3f}};
    viewer::HouseRoom room;
    room.kind = viewer::HouseRoom::Kind::Living; room.polygon = plan.footprint;
    plan.rooms.push_back(std::move(room));
    const auto count = viewer::populateInteriorFurniture(plan,doors,collision,scene,items,0);
    require(count >= 7,"Furnished-room capture must expose the complete furniture set");
    for (int frame = 0; frame < 120; ++frame) { items.prepare(scene,&doors); physics->step(1.f/60); }

    auto cutaway = model;
    cutaway.materials[0].baseColor = {.70f,.68f,.60f,1};
    cutaway.materials[0].doubleSided = true;
    viewer::Material floorMaterial;
    floorMaterial.baseColor = {.43f,.40f,.34f,1};
    const auto floorIndex = static_cast<int>(cutaway.materials.size());
    cutaway.materials.push_back(floorMaterial);
    cutaway.draws.erase(std::remove_if(cutaway.draws.begin(),cutaway.draws.end(),[&](const auto& draw) {
        if (draw.name == "terrain") return false;
        if (draw.name != "building_test_detailed_walls") return true;
        bool back = true, left = true;
        for (const auto& vertex : cutaway.primitives[draw.primitive].vertices) {
            const auto p = glm::vec3(draw.transform*glm::vec4(vertex.position,1));
            back &= std::abs(p.z+3.3f) < .001f;
            left &= std::abs(p.x+3.85f) < .001f;
        }
        return !back && !left;
    }),cutaway.draws.end());
    for (auto& draw : cutaway.draws) if (draw.name == "terrain") {
        cutaway.primitives[draw.primitive].material = floorIndex;
        // Trim only the visual ground plane to the cutaway footprint.
        draw.transform = node*glm::scale(glm::mat4(1),glm::vec3(7.f/30.f,1,6.f/30.f));
    }
    interior_fixture::bounds(cutaway);
    const std::array<viewer::Model,viewer::weaponIds.size()> weaponModels{};
    viewer::Renderer renderer(cutaway,std::filesystem::path(VIEWER_ITEM_ROOT)/"shaders");
    renderer.resize(width,height); renderer.setShadows(true); renderer.setHaze(false);
    renderer.setGroundFog(false); renderer.setFlashlight(false);
    viewer::SunLighting lighting;
    lighting.direction = glm::normalize(glm::vec3(-.5f,.85f,.7f)); renderer.setLighting(lighting);
    viewer::Camera camera;
    camera.setPosition({6,5.5f,7}); camera = camera.aimed(glm::vec3(0,.8f,0)-camera.position());
    viewer::GroundItems absent(std::make_shared<viewer::PhysicsWorld>());
    // Wall-mounted decor on the two cut-away walls is hidden with its support.
    // The production simulation above still contains every wall and fixture.
    auto visiblePoses = items.poses();
    visiblePoses.erase(std::remove_if(visiblePoses.begin(),visiblePoses.end(),[&](const auto& pose) {
        if (!pose.entry.item.hasTag("wall_mounted")) return false;
        const auto back = pose.body.center+pose.body.rotation*glm::vec3(0,0,-pose.body.halfExtents.z);
        return back.x > plan.maximum.x-.2f || back.z > plan.maximum.z-.2f;
    }),visiblePoses.end());
    viewer::GroundItems visible(std::make_shared<viewer::PhysicsWorld>(),true);
    visible.synchronize(visiblePoses);
    renderer.setGroundItems(absent,weaponModels); renderer.render(camera);
    const auto empty = pixels();
    renderer.setGroundItems(visible,weaponModels); renderer.render(camera);
    require(changedPixels(empty,pixels()) > 3000,"Placed household furniture must remain visible inside the room cutaway");
    require(glGetError() == GL_NO_ERROR,"Furnished room capture produced an OpenGL error");
    if (!prefix.empty()) renderer.writeScreenshot(prefix.string()+"-furnished-room.ppm");
    std::cout << "Furnished room: " << count << " independently physical objects\n";
}
}

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width,height,"Primitive furniture previews",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        const std::filesystem::path prefix = argc > 1 ? argv[1] : "";
        if (!prefix.empty() && !prefix.parent_path().empty()) std::filesystem::create_directories(prefix.parent_path());
        verifyAndCapture(prefix);
        captureHomeAdditions(prefix);
        captureFurnishedRoom(prefix);
        std::cout << "Furniture render checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; result = 1;
    }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
