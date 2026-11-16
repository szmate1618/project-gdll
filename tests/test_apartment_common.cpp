#include "apartment_common.hpp"
#include "apartment_fixture.hpp"
#include "collision_world.hpp"
#include "collision_box.hpp"
#include "door_layer.hpp"
#include "house_navigation.hpp"
#include "physics_world.hpp"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
bool detail(const viewer::DrawInstance& draw) { return draw.name.rfind("apartment_common_",0)==0; }
std::size_t boxes(const viewer::Model& model,const char* name) {
    std::size_t count=0;
    for (const auto& draw:model.draws) if (draw.name==name) count+=model.primitives.at(draw.primitive).vertices.size()/24;
    return count;
}
viewer::Model details(const viewer::HouseFloorplan& plan) {
    auto model=plan.structure;
    model.draws.erase(std::remove_if(model.draws.begin(),model.draws.end(),[](const auto& draw) { return !detail(draw); }),model.draws.end());
    return model;
}
glm::vec3 direction(const viewer::HouseStaircase& stair) {
    return glm::normalize(glm::vec3(stair.top.x-stair.bottom.x,0,stair.top.z-stair.bottom.z));
}
void standingTraversal(const viewer::HouseFloorplan& plan,const viewer::Model& model) {
    viewer::CollisionWorld common(model);
    const auto clear=[&](glm::vec3 feet) {
        require(common.contacts(feet+glm::vec3(0,.003f,0),.30f,1.8f,.005f).empty(),
            "Common details must leave standing-player stair and landing routes unobstructed");
    };
    for (const auto& stair:plan.stairs) {
        const auto along=direction(stair);
        clear(stair.bottom-along*.35f); clear(stair.top+along*.35f);
        for (int step=0;step<=24;++step) clear(glm::mix(stair.bottom,stair.top,float(step)/24));
    }
    for (const auto& incoming:plan.stairs) for (const auto& outgoing:plan.stairs) {
        if (std::abs(incoming.top.y-outgoing.bottom.y)>.025f) continue;
        const auto a=incoming.top+direction(incoming)*.35f;
        const auto b=outgoing.bottom-direction(outgoing)*.35f;
        for (int step=0;step<=12;++step) clear(glm::mix(a,b,float(step)/12));
    }
    for (const auto& apartment:plan.apartments) {
        const auto found=std::find_if(plan.doors.begin(),plan.doors.end(),[&](const auto& door) { return door.id==apartment.entryDoor; });
        require(found!=plan.doors.end(),"Each numbered apartment must retain its real entry panel");
        const auto& door=found->panel;
        for (int step=0;step<=12;++step) {
            const auto turn=glm::angleAxis(glm::pi<float>()*float(step)/12,glm::vec3(0,1,0));
            const viewer::CollisionBox swing{door.hinge+turn*(door.center-door.hinge),door.halfExtents,turn*door.rotation};
            require(common.contacts(swing,.002f).empty(),"Fixed numbers and common fixtures must not enter inward apartment-door sweeps");
        }
    }
}
void navigationTraversal(const viewer::HouseNavigationGraph& graph,const viewer::Model& details) {
    viewer::CollisionWorld collision(details);
    for (std::size_t from=0;from<graph.edges().size();++from) for (const auto& edge:graph.edges()[from]) {
        if (edge.to<=from) continue;
        for (std::size_t segment=1;segment<edge.points.size();++segment) {
            const auto a=edge.points[segment-1], b=edge.points[segment];
            const int samples=std::max(1,int(std::ceil(glm::distance(a,b)/.08f)));
            for (int sample=0;sample<=samples;++sample) {
                const auto feet=glm::mix(a,b,float(sample)/samples)+glm::vec3(0,.003f,0);
                if (!collision.contacts(feet,.30f,1.8f,.005f).empty())
                    throw std::runtime_error("Common fixture blocks standing navigation edge "+std::to_string(from)+" -> "+
                        std::to_string(edge.to)+" at "+std::to_string(feet.x)+","+std::to_string(feet.y)+","+std::to_string(feet.z));
            }
        }
    }
}

void generated(float width,float depth,int levels,const glm::mat4& transform=glm::mat4(1)) {
    auto model=apartment_fixture::block(width,depth,levels,transform);
    const auto doors=viewer::prepareDoorPanels(model);
    const auto source=apartment_fixture::source(model,doors);
    const auto block=viewer::classifyPrefabBlock(model,source);
    require(bool(block),"Common-area fixture must classify as a prefab block");
    auto plan=viewer::generatePrefabFloorplan(model,source,doors,*block);
    require(plan && !plan->apartments.empty(),"Prefab generation must publish numbered apartment metadata");
    // Isolate this constructor even when the complete prefab loader already
    // appends its shared-space details as part of normal generation.
    plan->structure.draws.erase(std::remove_if(plan->structure.draws.begin(),plan->structure.draws.end(),detail),plan->structure.draws.end());
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer entryPanels(doors,physics);
    viewer::CollisionWorld originalSupport(plan->structure);
    const viewer::HouseNavigationGraph originalNavigation(*plan,entryPanels,originalSupport,0);
    viewer::appendApartmentCommonGeometry(*plan,doors);
    const auto common=details(*plan);
    require(common.draws.size()<=5 && boxes(common,"apartment_common_stair_rails")>=plan->stairs.size()*6,
        "All storeys need actual stair rails batched into a few shared meshes");
    require(boxes(common,"apartment_common_landing_rails")>0 && boxes(common,"apartment_common_numbers")>=plan->apartments.size(),
        "Landings need guards and apartment entrances need fixed number plates");
    for (const auto& draw:common.draws) {
        const auto& mesh=common.primitives.at(draw.primitive);
        require(mesh.vertices.size()%24==0 && mesh.indices.size()==mesh.vertices.size()/24*36,
            "Common details must be complete physical boxes");
        require(common.materials.at(mesh.material).baseColorTexture<0,"Shared fixtures must not require textures");
        for (const auto& vertex:mesh.vertices) {
            require(glm::all(glm::greaterThanEqual(vertex.position,plan->minimum-glm::vec3(.05f))) &&
                    glm::all(glm::lessThanEqual(vertex.position,plan->maximum+glm::vec3(.05f))),
                "Rotated shared details must remain within their building and storey bounds");
            require(glm::all(glm::greaterThanEqual(vertex.color,glm::vec4(0))) &&
                    glm::all(glm::lessThanEqual(vertex.color,glm::vec4(1))) && std::abs(glm::length(vertex.normal)-1)<1e-4f,
                "Shared primitive surfaces need finite flat normals and vertex colors");
        }
    }
    standingTraversal(*plan,common);
    navigationTraversal(originalNavigation,common);
    std::cout << "Common block " << width << 'x' << depth << " floors=" << levels
        << " rail boxes=" << boxes(common,"apartment_common_stair_rails")
        << " mailbox boxes=" << boxes(common,"apartment_common_mailboxes") << '\n';
}

viewer::HouseFloorplan lobby(float width) {
    viewer::HouseFloorplan plan;
    plan.kind=viewer::HouseFloorplan::Kind::PrefabApartmentBlock;
    plan.name="building_common_lobby"; plan.floor=0; plan.ceiling=3;
    plan.minimum={-5,0,-4}; plan.maximum={5,3,4};
    plan.footprint={{-5,-4},{-5,4},{5,4},{5,-4}};
    viewer::HouseRoom common;
    common.kind=viewer::HouseRoom::Kind::Lobby;
    common.polygon={{-3,-3},{-3,3},{-3+width,3},{-3+width,-3}};
    viewer::HouseRoom flat;
    flat.kind=viewer::HouseRoom::Kind::Apartment;
    flat.polygon={{-5,-3},{-5,3},{-3,3},{-3,-3}};
    plan.rooms={common,flat};
    viewer::HouseApartment apartment;
    apartment.id="building_common_lobby/floor-0/flat-0"; apartment.rooms={1};
    apartment.entryDoor=42; apartment.polygon=flat.polygon;
    plan.apartments.push_back(apartment);
    viewer::DoorPanel door;
    door.center={-3,1.065f,0}; door.halfExtents={.45f,1.035f,.02f};
    door.outward={1,0,0}; door.inward=true;
    const auto right=glm::cross(glm::vec3(0,1,0),door.outward);
    door.hinge=door.center-right*door.halfExtents.x;
    door.rotation=glm::quat_cast(glm::mat3(right,glm::vec3(0,1,0),door.outward));
    plan.doors.push_back({42,{},door,{},0});
    return plan;
}
void lobbyClearance() {
    auto wide=lobby(6);
    viewer::appendApartmentCommonGeometry(wide,{});
    const auto geometry=details(wide);
    require(boxes(geometry,"apartment_common_mailboxes")>0 && boxes(geometry,"apartment_common_utility_cupboards")>0,
        "A generous lobby should receive mailboxes and a cautious wall-side utility cupboard");
    viewer::CollisionWorld collision(geometry);
    require(collision.contacts({0,.02f,0},.30f,1.8f,.005f).empty(),"Lobby fixtures must leave the central walking route clear");
    auto narrow=lobby(1.4f);
    viewer::appendApartmentCommonGeometry(narrow,{});
    require(boxes(details(narrow),"apartment_common_utility_cupboards")==0,
        "A narrow lobby must not be obstructed by a utility cupboard");
}
void overlappingBasementLandings() {
    viewer::HouseFloorplan plan;
    plan.kind=viewer::HouseFloorplan::Kind::PrefabApartmentBlock;
    plan.floor=0; plan.ceiling=6; plan.upperFloors={3}; plan.basementFloor=-3;
    plan.footprint={{-3,-4},{-3,4},{3,4},{3,-4}};
    for (const auto storey:{std::size_t(0),std::size_t(1),viewer::HouseFloorplan::basementStorey}) {
        viewer::HouseRoom core; core.kind=viewer::HouseRoom::Kind::StairArea;
        core.storey=storey; core.polygon=plan.footprint; plan.rooms.push_back(std::move(core));
    }
    viewer::HouseStaircase first;
    first.room=0; first.ramp={{-.55f,-2.5f},{-.55f,2.5f},{.55f,2.5f},{.55f,-2.5f}};
    first.opening={{-.59f,-.9f},{-.59f,2.5f},{.59f,2.5f},{.59f,-.9f}};
    first.bottom={0,.01f,-2.5f}; first.top={0,3,2.5f};
    auto basement=first; basement.room=2; basement.bottom.y=-3; basement.top.y=.01f;
    plan.stairs={first,basement};
    viewer::appendApartmentCommonGeometry(plan,{});
    require(boxes(plan.structure,"apartment_common_landing_rails")>0,
        "Safe landing guards must remain even when another landing crosses a flight");
    standingTraversal(plan,details(plan));
    viewer::CollisionWorld guards(details(plan));
    for (const float sign:{-1.f,1.f})
        require(guards.contacts({sign*(.59f+.3499f),3.003f,.8f},.30f,1.8f,.005f).empty(),
            "Landing guards need a real tolerance inside the nominal navigation opening margin");
}
void shallowBasementApproaches() {
    viewer::HouseFloorplan plan;
    plan.kind=viewer::HouseFloorplan::Kind::PrefabApartmentBlock;
    plan.floor=0; plan.ceiling=3; plan.basementFloor=-1.4856f;
    plan.footprint={{-6,-40},{-6,4},{6,4},{6,-40}};
    viewer::HouseRoom ground; ground.kind=viewer::HouseRoom::Kind::StairArea; ground.polygon=plan.footprint;
    auto basement=ground;
    // The shared basement remains one unowned Living room in real blocks.
    basement.kind=viewer::HouseRoom::Kind::Living; basement.storey=viewer::HouseFloorplan::basementStorey;
    plan.rooms={ground,basement};
    plan.structure.materials.emplace_back();
    interior_fixture::quad(plan.structure,{-6,*plan.basementFloor,-40},{-6,*plan.basementFloor,4},
        {6,*plan.basementFloor,4},{6,*plan.basementFloor,-40},"basement_floor");
    viewer::HouseStaircase stair;
    stair.room=1; stair.bottom={0,*plan.basementFloor,2.5f}; stair.top={0,0,-2.73f};
    stair.ramp={{-.55f,2.5f},{.55f,2.5f},{.55f,-2.73f},{-.55f,-2.73f}};
    stair.opening={{-.59f,2.54f},{.59f,2.54f},{.59f,-2.73f},{-.59f,-2.73f}};
    plan.stairs={stair};
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors({},physics);
    viewer::CollisionWorld support(plan.structure);
    viewer::HouseNavigationGraph graph(plan,doors,support,0);
    require(graph.edges()[0].size()>1,"Basement regression needs a supported floor approach beyond the ramp");
    viewer::appendApartmentCommonGeometry(plan,{});
    navigationTraversal(graph,details(plan));
}
}

int main() {
    try {
        generated(20,24,5); generated(16,60,8);
        const auto node=glm::translate(glm::mat4(1),{35,5,-27})*
            glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),{-1,1,1});
        generated(20,24,5,node); lobbyClearance(); overlappingBasementLandings(); shallowBasementApproaches();
        std::cout << "Apartment shared-space geometry checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
