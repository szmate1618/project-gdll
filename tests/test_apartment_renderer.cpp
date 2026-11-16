#include "apartment_fixture.hpp"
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
#include <map>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
// Preserve the published building's geometry and metadata, without uploading
// the rest of the town for a focused interior capture.
viewer::Model buildingModel(const std::filesystem::path& path, const std::string& name) {
    auto town = viewer::loadModel(path);
    viewer::Model result;
    result.materials = std::move(town.materials); result.images = std::move(town.images);
    result.textures = std::move(town.textures); result.buildingUses = std::move(town.buildingUses);
    std::map<std::size_t, std::size_t> primitives;
    for (auto draw : town.draws) {
        if (draw.name.rfind(name + "_", 0) != 0) continue;
        auto found = primitives.find(draw.primitive);
        if (found == primitives.end()) {
            const auto index = result.primitives.size();
            result.primitives.push_back(std::move(town.primitives.at(draw.primitive)));
            found = primitives.emplace(draw.primitive, index).first;
        }
        draw.primitive = found->second; result.draws.push_back(std::move(draw));
    }
    require(!result.draws.empty(), "Publication capture needs an existing building identity");
    interior_fixture::bounds(result); return result;
}
std::vector<viewer::Vertex> clip(std::vector<viewer::Vertex> polygon, float height, bool above) {
    std::vector<viewer::Vertex> result;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const auto& a = polygon[i]; const auto& b = polygon[(i+1)%polygon.size()];
        const bool insideA = above ? a.position.y >= height : a.position.y <= height;
        const bool insideB = above ? b.position.y >= height : b.position.y <= height;
        if (insideA) result.push_back(a);
        if (insideA != insideB) {
            const float t = (height-a.position.y)/(b.position.y-a.position.y);
            auto p = a; p.position = glm::mix(a.position,b.position,t);
            p.normal = glm::normalize(glm::mix(a.normal,b.normal,t));
            p.color = glm::mix(a.color,b.color,t); p.uv = glm::mix(a.uv,b.uv,t);
            result.push_back(p);
        }
    }
    return result;
}
viewer::Model floorCutaway(viewer::Model model, float floor) {
    auto draws = std::move(model.draws); auto primitives = std::move(model.primitives);
    for (const auto& draw : draws) {
        if (draw.detailDistance > 0 && !draw.lowDetail) continue;
        const auto& mesh = primitives.at(draw.primitive);
        const auto basis = glm::mat3(draw.transform);
        const auto normalTransform = glm::transpose(glm::inverse(basis));
        const bool reflected = glm::determinant(basis) < 0;
        viewer::Primitive clipped; clipped.material = mesh.material;
        for (std::size_t i = 0; i+2 < mesh.indices.size(); i += 3) {
            std::vector<viewer::Vertex> triangle;
            for (int j = 0; j < 3; ++j) {
                auto vertex = mesh.vertices.at(mesh.indices[i+(reflected && j ? 3-j : j)]);
                vertex.position = glm::vec3(draw.transform*glm::vec4(vertex.position,1));
                vertex.normal = glm::normalize(normalTransform*vertex.normal);
                triangle.push_back(vertex);
            }
            const auto face = clip(clip(std::move(triangle),floor-.025f,true),floor+1.35f,false);
            for (std::size_t j = 1; j+1 < face.size(); ++j) {
                const auto start = static_cast<std::uint32_t>(clipped.vertices.size());
                clipped.vertices.insert(clipped.vertices.end(),{face[0],face[j],face[j+1]});
                clipped.indices.insert(clipped.indices.end(),{start,start+1,start+2});
            }
        }
        if (clipped.indices.empty()) continue;
        model.draws.push_back({model.primitives.size(),glm::mat4(1),draw.name});
        model.primitives.push_back(std::move(clipped));
    }
    interior_fixture::bounds(model); return model;
}
void capture(const std::filesystem::path& prefix, viewer::Model model) {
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
    viewer::InteriorObjects interiors(model,doors,67);
    const std::size_t level = 1;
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
    const auto& last = *std::find_if(plan.apartments.rbegin(),plan.apartments.rend(),[&](const auto& unit) { return unit.storey == level; });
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
        capture(prefix,argc > 3 ? buildingModel(argv[2],argv[3]) : apartment_fixture::block());
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
