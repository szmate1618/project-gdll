#include "indoor_portal_builder.hpp"
#include "building_geometry.hpp"
#include "house_floorplan.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool value,const char* why) { if (!value) throw std::runtime_error(why); }

void quad(Primitive& mesh,glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d) {
    const auto first=std::uint32_t(mesh.vertices.size());
    for (auto p:{a,b,c,d}) mesh.vertices.push_back({p});
    for (unsigned i:{0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(first+i);
}
void panel(Primitive& mesh,float z,float left,float right,float floor,float head) {
    quad(mesh,{left,floor,z},{right,floor,z},{right,head,z},{left,head,z});
}
Model makeModel(const std::string& name) {
    Model model;
    model.materials.resize(1);
    model.materials.front().doubleSided=true;
    model.primitives.resize(1);
    model.primitives.front().material=0;
    model.draws.push_back({0,glm::mat4(1),name});
    return model;
}
bool hidden(const std::optional<OcclusionView>& result,glm::vec3 position) {
    const VisibilityBounds bounds{position-glm::vec3(.001f),position+glm::vec3(.001f)};
    return result && (!Frustum(result->query).intersects(bounds.minimum,bounds.maximum) || result->hides(bounds));
}

void convergingPaths() {
    IndoorPortalGrid grid({0,0,0},{1,0,0},{{{-6,0,12},{-5,5},{-12,-3,4}}});
    const auto frontLeft=grid.index({0,0,1}), frontRight=grid.index({1,0,1});
    const auto backLeft=grid.index({0,0,0}), backRight=grid.index({1,0,0});
    for (int x=0; x<2; ++x) for (int z=0; z<2; ++z) {
        const auto cell=grid.index({x,0,z});
        for (int side:{x,2,3,4+z}) grid.setOpenings(cell,side,{});
    }
    const auto atZ=[](float z,float a,float b)->IndoorPortalGrid::Aperture {
        return {{{a,-2,z},{b,-2,z},{b,2,z},{a,2,z}}};
    };
    const auto atX=[](float a,float b)->IndoorPortalGrid::Aperture {
        return {{{0,-2,a},{0,-2,b},{0,2,b},{0,2,a}}};
    };
    // Both sight lines leave through the far room. One crosses x=0 first,
    // the other crosses z=-3 first and reaches that room from a different cell.
    grid.setOpenings(frontLeft,1,{atX(-2.6f,-1.7f)});
    grid.setOpenings(frontRight,4,{atZ(-3,.6f,1.1f)});
    grid.setOpenings(frontLeft,4,{atZ(-3,-1.f,-.6f)});
    grid.setOpenings(backLeft,1,{atX(-5.3f,-4.7f)});
    grid.setOpenings(backRight,4,{atZ(-12,2.6f,3.f),atZ(-12,9.2f,9.6f)});
    const glm::vec3 eye{-2,0,0}, left=eye+glm::vec3(16,0,-40), right=eye+glm::vec3(38,0,-40);
    const auto view=glm::lookAt(eye,eye+glm::vec3(.6f,0,-1),glm::vec3(0,1,0));
    const auto projection=glm::perspective(glm::radians(70.f),1.4f,.1f,500.f);
    const auto proof=grid.evaluate(eye,view,projection,900,640);
    require(proof && !hidden(proof,left) && !hidden(proof,right),"A cell must keep incoming visibility from both parents");
    grid.setOpenings(backRight,4,{});
    const auto closed=grid.evaluate(eye,view,projection,900,640);
    require(hidden(closed,left) && hidden(closed,right),"Closing the final exit must block both routes to the exterior");
}

void run() {
    HouseFloorplan plan;
    plan.name="building_two_rooms";
    plan.footprint={{-4,-8},{4,-8},{4,2},{-4,2}};
    plan.minimum={-4,0,-8}; plan.maximum={4,3,2};
    plan.rooms.resize(2);
    plan.structure=makeModel("partition");
    auto& inside=plan.structure.primitives.front();
    panel(inside,-3,-4,-.6f,0,3);
    panel(inside,-3,.6f,4,0,3);
    panel(inside,-3,-.6f,.6f,2.3f,3);
    quad(inside,{-4,0,-8},{4,0,-8},{4,0,2},{-4,0,2});
    quad(inside,{-4,3,-8},{4,3,-8},{4,3,2},{-4,3,2});
    auto& door=plan.doors.emplace_back();
    door.panel.center={0,1.15f,-3}; door.panel.outward={0,0,1}; door.panel.halfExtents={.6f,1.15f,.02f};
    door.geometry.material=0;
    panel(door.geometry,-3,-.6f,.6f,0,2.3f);
    auto scene=makeModel(plan.name+"_detailed_walls");
    scene.draws[0].detailDistance=12;
    auto& facade=scene.primitives.front();
    // A central window and a second two-centimetre opening through the same facade.
    panel(facade,-8,-4,-.8f,0,3);
    panel(facade,-8,.8f,1.18f,0,3);
    panel(facade,-8,1.20f,4,0,3);
    panel(facade,-8,-.8f,.8f,0,.75f);
    panel(facade,-8,-.8f,.8f,2.45f,3);
    panel(facade,2,-4,4,0,3);
    for (float x:{-4.f,4.f}) quad(facade,{x,0,2},{x,3,2},{x,3,-8},{x,0,-8});
    scene.materials.push_back(scene.materials.front());
    scene.materials.back().alphaMode="BLEND";
    auto& glass=scene.primitives.emplace_back();
    glass.material=1;
    panel(glass,-8,-.8f,.8f,.75f,2.45f);
    scene.draws.push_back({1,glm::mat4(1),scene.draws.front().name});
    const ModelVisibility map(scene);
    compactBuildingGeometry(scene);
    require(bool(scene.primitives.front().buildingGeometry), "Expected compact facade geometry");
    auto building=buildIndoorPortals(plan,scene,map);
    require(bool(building),"A small multi-room building must prepare from its own geometry");
    const auto projection=glm::perspective(glm::radians(70.f),1.4f,.1f,500.f);
    const glm::vec3 eye{0,1.6f,0};
    const auto direction=[](glm::vec3 p,glm::vec3 forward){return glm::lookAt(p,p+forward,{0,1,0});};
    const auto ahead=direction(eye,{0,0,-1});
    require(looksThroughInteriorDoor(plan,eye,ahead),"An interior doorway on the sight line should enable the graph");
    require(!looksThroughInteriorDoor(plan,eye,direction(eye,{1,0,0})) &&
            !looksThroughInteriorDoor(plan,{0,1.6f,-5},ahead),"A single window or a doorway behind the eye must skip traversal");
    door.entrance=0;
    require(!looksThroughInteriorDoor(plan,eye,ahead),"An exterior entry leaf must not trigger the connected-room path");
    require(building->wallsAreLive(scene,map,eye,projection,100) && !building->wallsAreLive(scene,map,eye,projection,15) &&
            !building->wallsAreLive(scene,map,{90,1.6f,0},projection,0),"A cached or replaced facade cannot certify visibility");
    auto proof=building->grid.evaluate(eye,ahead,projection,900,640);
    require(proof && proof->portalVisibility && hidden(proof,{-28,1.6f,-40}),"Successive openings should hide distant scenery beside them");
    require(!hidden(proof,{-2,1.6f,-4}),"Foreground between the camera and exterior wall must survive");

    // Check rays known to traverse real apertures from both rooms, on the
    // partition, and near the wall. The door leaf and glass cannot block them.
    for (float z:{0.f,-2.99f,-3.f,-3.01f,-5.f,-7.95f}) {
        const glm::vec3 origin{0,1.6f,z};
        for (float turn:{-.12f,0.f,.12f}) {
            const auto view=direction(origin,{turn,0,-1});
            proof=building->grid.evaluate(origin,view,projection,900,640);
            for (float x:{-.78f,0.f,.78f,1.19f}) for (float y:{.9f,1.6f,2.35f}) {
                const glm::vec3 target{x,y,-8.f};
                const auto ray=target-origin;
                const auto atDoor=origin+ray*((-3.f-z)/ray.z);
                if (z>-3 && (std::abs(atDoor.x)>=.6f || atDoor.y>=2.3f)) continue;
                const auto distant=origin+ray*(40.f/-ray.z);
                if (Frustum(projection*view).intersects(distant,distant))
                    require(!hidden(proof,distant),"A ray through both openings was lost");
            }
        }
    }
    const glm::vec3 nearWall{0,1.6f,-7.95f};
    proof=building->grid.evaluate(nearWall,direction(nearWall,{0,0,-1}),projection,900,640);
    require(!hidden(proof,nearWall+glm::vec3(18,0,-40)),"A wall clipped by the near plane must leave the view open");
    require(!building->grid.evaluate({0,1.6f,-9},ahead,projection,900,640),"The graph may only prove visibility inside its grid");
    scene.materials.front().doubleSided=false;
    require(!buildIndoorPortals(plan,scene,map),"One-sided or transparent facades cannot close an exterior face");
}
} // namespace
int main() {
    try { run(); convergingPaths(); } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
