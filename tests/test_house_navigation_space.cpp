#include "house_navigation_space.hpp"
#include "house_navigation_geometry.hpp"
#include "house_floorplan.hpp"
#include "interior_fixture.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "house_navigation.hpp"
#include "physics_world.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void check(const glm::mat4& transform) {
    const auto point=[&](float x,float z) { const auto p=glm::vec3(transform*glm::vec4(x,0,z,1));return glm::vec2(p.x,p.z); };
    const auto rectangle=[&](float x,float z,float xx,float zz) { return std::vector<glm::vec2>{point(x,z),point(x,zz),point(xx,zz),point(xx,z)}; };
    const auto room=[&](const std::vector<glm::vec2>& polygon) { viewer::HouseRoom r;r.kind=viewer::HouseRoom::Kind::OpenRoom;r.polygon=polygon;return r; };
    viewer::HouseFloorplan plan;
    plan.rooms={room(rectangle(0,0,3,6)),room(rectangle(3,0,3.1f,6)),room(rectangle(3.1f,0,6,6))};
    plan.passages={{0,1,point(3,0),point(3,6)},{1,2,point(3.1f,0),point(3.1f,6)}};
    auto spaces=viewer::prepareHouseNavigationSpaces(plan);
    require(spaces[0] && spaces[0]==spaces[1] && spaces[1]==spaces[2],"Open seams must share continuous walking geometry");
    viewer::HouseNavigationRoom navigation;navigation.polygon=plan.rooms[1].polygon;navigation.space=spaces[1];
    require(navigation.walkable(point(3.05f,3)) && navigation.clearSegment(point(1,3),point(5,3)),
        "A thin construction tile must not become an impassable room or wall");
    require(!navigation.walkable(point(.2f,3)) && !navigation.clearSegment(point(1,3),point(-1,3)),
        "Actual exterior walls must retain the full upright body clearance");
    navigation.blocked={rectangle(2.5f,2,3.5f,4)};
    require(!navigation.walkable(point(3,3)) && !navigation.clearSegment(point(1,3),point(5,3)),
        "Shared space must preserve stair/ramp cutout exclusions");
    // Two points inside a cutout can have a clear line between them. The
    // path entry point must validate both before using the internal shortcut.
    require(navigation.path(point(2.94f,3),point(3.06f,3)).empty() &&
            !navigation.clearSegment(point(2.94f,3),point(3.06f,3)),
            "Endpoints inside a stair opening must fail even far from its edges");
    require(!navigation.clearSegment(point(1,1.66f),point(5,1.66f)) &&
            navigation.clearSegment(point(1,1.64f),point(5,1.64f)),
            "The 35 cm clearance must extend past the route's unexpanded bounds");
    // Both corners of the opening are far from this short approach. Only
    // the endpoint test catches a route stopping too close to the edge.
    const auto start = point(3,1), tooClose = point(3,1.66f);
    require(navigation.clearSegment(start,point(3,1.64f)) &&
            !navigation.clearSegment(start,tooClose) && !navigation.clearSegment(tooClose,start) &&
            navigation.path(start,tooClose).empty() && navigation.path(tooClose,start).empty(),
            "A route endpoint must clear the middle of the closing edge in either direction");
    const auto detour = navigation.path(point(1,3),point(5,3));
    require(detour.size() > 2, "Room-local cutouts need a detour through validated corners");
    for (std::size_t i = 1; i < detour.size(); ++i)
        require(navigation.clearSegment({detour[i-1].x,detour[i-1].z},{detour[i].x,detour[i].z}),
                "Each detour segment must respect the local cutout");
    navigation.blocked.clear();
    {
        viewer::Model floor;floor.materials.resize(1);
        interior_fixture::quad(floor,{0,.01f,0},{0,.01f,6},{6,.01f,6},{6,.01f,0},"terrain",transform);
        viewer::CollisionWorld support(floor);
        auto furnished = plan;
        furnished.floor = transform[3].y;
        furnished.rooms[0].fixtures = {rectangle(1.6f,2,2.4f,4)};
        const viewer::HouseNavigationGraph open(furnished, std::vector<viewer::DoorPanel>{}, support);
        const auto feet = [&](float x, float z) { return glm::vec3(transform * glm::vec4(x,.01f,z,1)); };
        const auto across = open.pursuit(feet(1,3), feet(5,3), {});
        require(across.points.size() > 2 && !open.walkable(2,point(2,3)),
                "Pursuit across open seams must see furniture in the starting section");
        require(open.fixtureBlocksApproach(feet(1,1.66f), feet(5,1.66f)) &&
                !open.fixtureBlocksApproach(feet(1,1.64f), feet(5,1.64f)) &&
                open.fixtureBlocksApproach(feet(2,1), feet(2,1.66f)),
                "The direct approach needs body clearance at corners and at the end of the segment");
        const glm::vec3 upstairs(0,3,0);
        require(!open.fixtureBlocksApproach(feet(1,3)+upstairs, feet(5,3)+upstairs),
                "Furniture on another floor must not divert pursuit");
        plan.rooms={room(rectangle(0,0,.2f,6)),room(rectangle(.2f,0,6,6))};
        plan.passages={{0,1,point(.2f,0),point(.2f,6)}};
        spaces=viewer::prepareHouseNavigationSpaces(plan);
        viewer::HouseNavigationRoom fringe;fringe.polygon=plan.rooms[0].polygon;fringe.space=spaces[0];fringe.floor=transform[3].y+.01f;
        const auto center=fringe.center({},support);
        require(center && fringe.walkable({center->x,center->z}),"An unoccupiable construction fringe must share a supported center with its adjoining open space");
        interior_fixture::quad(floor,{0,.01f,2.5f},{0,.01f,3.5f},{0,2.11f,3.5f},{0,2.11f,2.5f},"building_fringe_doors",transform);
        auto physics=std::make_shared<viewer::PhysicsWorld>();
        viewer::DoorLayer doors(viewer::prepareDoorPanels(floor),physics);
        require(doors.count()==1,"Fringe graph fixture must expose its physical exterior doorway");
        plan.floor=transform[3].y;plan.rooms[0].entrances={0};
        viewer::HouseNavigationGraph graph(plan,doors,support,0);
        require(graph.reachesAllRooms({0}),"Logical fringe sections must join their open walking component without fictional section doors");
        const auto entry=doors.panel(0).center-doors.panel(0).outward*.05f;
        const auto goal=glm::vec3(transform*glm::vec4(4,1,3,1));
        require(!graph.route({entry.x,plan.floor+.02f,entry.z},goal).points.empty(),
            "An investigation starting in a fringe doorway must find the shared component's inward door anchor");
        // The door anchor lies just 10 cm from the open edge of this lobby.
        // Treating the edge as a wall would isolate both door and room center.
        auto lobby=plan;
        lobby.kind=viewer::HouseFloorplan::Kind::PrefabApartmentBlock;
        lobby.rooms={room(rectangle(0,0,.55f,6)),room(rectangle(.55f,0,6,6))};
        lobby.rooms[0].kind=viewer::HouseRoom::Kind::Lobby;
        lobby.rooms[0].entrances={0};
        require(viewer::commonRoomPassages(lobby).empty(),"A private room must retain its partition");
        lobby.rooms[1].kind=viewer::HouseRoom::Kind::Corridor;
        lobby.passages=viewer::commonRoomPassages(lobby);
        require(lobby.passages.size()==1,"A lobby must open into its adjacent corridor");
        const viewer::HouseNavigationGraph common(lobby,doors,support,0);
        const viewer::HouseNavigationGraph fixtures(lobby,viewer::prepareDoorPanels(floor),support);
        require(common.reachesAllRooms({0}) && fixtures.reachesAllRooms({0}),
            "Fixtures and live actors must both preserve a shallow lobby entrance");
        require(!common.route({entry.x,lobby.floor+.02f,entry.z},goal).points.empty(),
            "A shallow lobby must admit a supported route through the open seam");
        plan.rooms={room(rectangle(0,0,2,6)),room(rectangle(2,0,6,6))};plan.passages={{0,1,point(2,0),point(2,6)}};
        spaces=viewer::prepareHouseNavigationSpaces(plan);fringe.polygon=plan.rooms[0].polygon;fringe.space=spaces[0];
        viewer::Model missing;missing.materials.resize(1);
        interior_fixture::quad(missing,{2,.01f,0},{2,.01f,6},{6,.01f,6},{6,.01f,0},"terrain",transform);
        viewer::CollisionWorld unsupported(missing);
        require(!fringe.center({},unsupported),"A missing floor in an occupiable region must not be hidden by a representative in another room");
        viewer::HouseNavigationRoom partial;
        partial.polygon=rectangle(0,0,3,6);
        partial.floor=fringe.floor;
        const auto ideal=partial.center({point(2.4f,3)},support);
        require(ideal && glm::distance(glm::vec2(ideal->x,ideal->z),point(1.5f,3))<.001f,
            "The supported ideal center must take precedence over a valid anchor");
        const auto fallback=partial.center({point(2.4f,3)},unsupported);
        require(fallback && unsupported.staticGroundAt(fallback->x,fallback->z,partial.floor-.05f,partial.floor+.05f),
            "A clear ideal point without ground must fall back to another supported point in the room");
        plan.rooms[0].entrances={0};
        const viewer::HouseNavigationGraph validated(plan,doors,support,0,spaces);
        require(validated.reachesAllRooms({0}),"The validation world must support both rooms");
        const viewer::HouseNavigationGraph missingGraph(plan,doors,unsupported,1,spaces);
        require(!missingGraph.reachesAllRooms({0}),"Reusing walking spaces must recheck support in the live world");
        viewer::DoorLayer noDoors({},physics);
        const viewer::HouseNavigationGraph noEntry(plan,noDoors,support,2,spaces);
        require(!noEntry.reachesAllRooms({0}),"Reusing walking spaces must recheck live entrance availability");
    }
    plan.rooms={room(rectangle(0,0,3,6)),room(rectangle(3,0,6,6))};
    plan.passages={{0,1,point(3,4),point(3,6)}};
    spaces=viewer::prepareHouseNavigationSpaces(plan);navigation.polygon=plan.rooms[0].polygon;navigation.space=spaces[0];
    require(!navigation.clearSegment(point(1,2),point(5,2)) && !navigation.walkable(point(3,2)) &&
            navigation.clearSegment(point(2,5),point(4,5)),"Only the explicit open span may remove clearance from a real partition");
    require(!navigation.path(point(1,2),point(5,2)).empty(),"A route must go around the retained partition through its open end");
    plan.passages={{0,1,point(3,2.6f),point(3,3.4f)}};
    spaces=viewer::prepareHouseNavigationSpaces(plan);navigation.space=spaces[0];
    require(!navigation.path(point(1,1),point(5,1)).empty(),"A narrow interior opening needs clearance waypoints at its actual jambs");
    plan.rooms={room(rectangle(0,0,10,3)),room(rectangle(0,7,10,10)),room(rectangle(0,3,3,7)),room(rectangle(7,3,10,7))};
    plan.passages={{0,2,point(0,3),point(3,3)},{0,3,point(7,3),point(10,3)},
        {1,2,point(0,7),point(3,7)},{1,3,point(7,7),point(10,7)}};
    spaces=viewer::prepareHouseNavigationSpaces(plan);navigation.polygon=plan.rooms[2].polygon;navigation.space=spaces[2];
    require(!navigation.walkable(point(5,5)) && !navigation.clearSegment(point(1.5f,5),point(8.5f,5)),
        "A courtyard must remain a void rather than being filled by a union hull");
    const auto path=navigation.path(point(1.5f,5),point(8.5f,5));
    require(!path.empty(),"Connected wings must route around courtyard walls");
    for (std::size_t i=1;i<path.size();++i) require(navigation.clearSegment({path[i-1].x,path[i-1].z},{path[i].x,path[i].z}),
        "Every courtyard route segment must retain real boundary clearance");
    plan.rooms[2].storey=1;
    spaces=viewer::prepareHouseNavigationSpaces(plan);
    require(!spaces[2],"A passage must not connect rooms at different storeys");
    plan.rooms={room(rectangle(0,0,3,6)),room(rectangle(3,0,6,6))};plan.passages={{0,1,point(3,0),point(3,6)}};
    plan.basementFloor=-3;
    for (auto& r:plan.rooms) r.storey=viewer::HouseFloorplan::basementStorey;
    plan.rooms[0].floorElevation=-2;plan.rooms[1].floorElevation=-3;
    spaces=viewer::prepareHouseNavigationSpaces(plan);
    require(!spaces[0] && !spaces[1],"Different basement elevations must not acquire an invented level passage");
    {
        viewer::Model model;model.materials.resize(1);
        interior_fixture::quad(model,{0,.01f,0},{0,.01f,6},{6,.01f,6},{6,.01f,0},"terrain",transform);
        interior_fixture::quad(model,{0,.02f,2.5f},{0,.02f,3.5f},{0,2.12f,3.5f},{0,2.12f,2.5f},"building_lower_doors",transform);
        auto panels=viewer::prepareDoorPanels(model);
        viewer::HouseFloorplan lower;lower.basementFloor=transform[3].y;
        lower.rooms={room(rectangle(0,0,6,6))};lower.rooms[0].storey=viewer::HouseFloorplan::basementStorey;
        lower.rooms[0].entrances={0};
        auto physics=std::make_shared<viewer::PhysicsWorld>();
        viewer::DoorLayer doors(panels,physics);viewer::CollisionWorld support(model);
        viewer::HouseNavigationGraph reachable(lower,doors,support,0);
        require(reachable.reachesAllRooms({0}),"A lower doorway at its actual floor must remain reachable");
        panels.push_back(panels[0]);
        panels[1].center.y+=.333f;
        lower.rooms[0].entrances={0,1};
        viewer::HouseNavigationGraph mixed(lower,panels,support);
        require(mixed.reachesAllRooms({0}) && !mixed.reachesAllRooms({0,1}),
            "A safe lower entrance must stay usable without accepting a second excessive rise");
        lower.rooms[0].entrances={0};
        panels[0].center.y+=.8f;viewer::DoorLayer elevated(panels,physics);
        viewer::HouseNavigationGraph unreachable(lower,elevated,support,0);
        require(!unreachable.reachesAllRooms({0}),"Projecting a lower door onto the floor must not conceal a threshold beyond character step reach");
    }
}
}
int main() {
    try {
        check(glm::mat4(1));
        check(glm::translate(glm::mat4(1),{-1108,5,-250})*glm::rotate(glm::mat4(1),.54f,glm::vec3(0,1,0))*glm::scale(glm::mat4(1),{-1,1,1}));
        std::cout<<"Open section seams preserve walls, body clearance, courtyards, blocked stairs and storey separation\n";return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
}
