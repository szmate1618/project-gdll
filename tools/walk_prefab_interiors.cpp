// Optional full-map walkthrough. Use real server commands and physical movement
// after placing the two players on opposite sides of the selected entrance.
#include "server/world.hpp"
#include "house_navigation.hpp"
#include "doorway_guidance.hpp"
#include "house_polygon.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace multiplayer;
glm::vec2 xz(glm::vec3 p) { return {p.x,p.z}; }
std::ostream& operator<<(std::ostream& out, glm::vec3 p) { return out << p.x << ',' << p.y << ',' << p.z; }
Command walk(glm::vec3 from, glm::vec3 to) {
    Command c;
    const auto delta=xz(to-from);
    c.movement.yawDegrees=glm::degrees(std::atan2(delta.y,delta.x));
    c.movement.forward=std::min(1.f,glm::length(delta)*3.f);
    return c;
}
constexpr std::size_t groupSize=3;

void exercise(Scene& scene, const std::string& building, std::size_t level, bool pursuit) {
    auto& doors=*scene.doors;
    auto& floors=*scene.floorplans;
    floors.pinBuildings({building});
    floors.update({});
    const auto& plan=floors.resident().at(building);
    const auto* graph=floors.navigationGraph(building);
    if (!graph || plan.apartments.empty() || plan.stairs.empty())
        throw std::runtime_error("No apartment layout with stairs for "+building);
    const auto stair=plan.stairs.front().bottom;
    std::vector<std::size_t> entries;
    for (const auto& room:plan.rooms) if (room.storey==0)
        entries.insert(entries.end(),room.entrances.begin(),room.entrances.end());
    if (entries.empty()) throw std::runtime_error("No ground entrance");
    for (auto id:entries) {
        const auto& d=doors.panel(id);
        const auto p=d.center+d.outward*2.f;
        const auto g=scene.collision->walkingGroundAt(p.x,p.z,plan.floor-6,plan.floor+.3f);
        std::cout << "Exterior " << building << " id=" << id << " rise=" << (g ? plan.floor-g->height : -1) << " distance=" << glm::distance(d.center,stair) << '\n';
    }
    entries.erase(std::remove_if(entries.begin(),entries.end(),[&](auto id) {
        const auto& d=doors.panel(id);
        const auto access=viewer::streetDoorwayApproach(*scene.collision,d.center,d.outward,d.center.y-d.halfExtents.y);
        if (access!=viewer::DoorwayApproach::blocked) return false;
        std::cout << "  excluded street entrance=" << id << '\n';
        return true;
    }),entries.end());
    if (entries.empty()) throw std::runtime_error("No supported street entrance for "+building);
    const auto entrance=*std::min_element(entries.begin(),entries.end(),[&](auto a,auto b) {
        return glm::distance(doors.panel(a).center,stair)<glm::distance(doors.panel(b).center,stair);
    });
    const auto panel=doors.panel(entrance);
    auto sill=panel.center; sill.y=plan.floorHeight(0)+.004f;
    const auto inside=sill-panel.outward*.45f;
    viewer::HouseNavigationPath path;
    std::size_t destination=0;
    float best=1e9f;
    for (const auto& node:graph->nodes()) {
        if (node.storey!=level || node.kind!=viewer::HouseNavigationGraph::Kind::RoomCenter) continue;
        const auto room=graph->roomAt(node.point);
        if (!room || plan.rooms[*room].purpose!=viewer::HouseRoom::Purpose::Living || !plan.rooms[*room].apartment) continue;
        const auto candidate=graph->route(inside,node.point);
        if (candidate.points.empty()) continue;
        float length=0;
        for (std::size_t i=1;i<candidate.points.size();++i)
            length+=glm::distance(candidate.points[i-1].point,candidate.points[i].point);
        if (length>=best) continue;
        best=length; path=candidate;
        destination=*room;
    }
    if (path.points.empty()) throw std::runtime_error("No supported entry to an upper living room");
    const auto goal=path.points.back().point;
    const auto& unit=plan.apartments.at(plan.rooms.at(destination).apartment.value());
    std::cout << "Walk " << unit.id << " entrance=" << entrance << " sill=" << sill << " stair=" << stair
              << " goal=" << goal << " route=" << best << " m\n";
    for (const auto& p:path.points) if (p.door) doors.setAngle(*p.door,doors.panel(*p.door).inward?-1.57f:1.57f);
    World world(scene);
    const auto lead=world.join(), other=world.join();
    const auto player=[&](auto id)->const auto& {return world.players().at(id).controller;};
    const auto place=[&](auto id,glm::vec3 feet) {
        const_cast<viewer::FPSController&>(player(id)).teleport(feet+glm::vec3(0,.035f,0));
    };
    const auto outside=[&](float distance) {
        auto p=sill+panel.outward*distance;
        const auto support=scene.collision->walkingGroundAt(p.x,p.z,sill.y-3,sill.y+.5f);
        if (!support) throw std::runtime_error("No street support");
        p.y=support->height; return p;
    };
    place(lead,outside(3.f));
    place(other,sill-panel.outward*.95f);
    std::uint64_t sequence=0;
    const auto step=[&](Command a={},Command b={}) {
        a.sequence=b.sequence=++sequence;
        world.submit(lead,Commands{{a}});
        if (world.players().count(other)) world.submit(other,Commands{{b}});
        world.step();
    };
    for (int i=0;i<15;++i) step();
    std::cout << "  street=" << player(lead).feet() << '\n';
    const auto approach=[&](glm::vec3 goal) {
        for (int tick=0;tick<150 && glm::distance(xz(player(lead).feet()),xz(goal))>.09f;++tick)
            step(walk(player(lead).feet(),goal));
    };
    approach(outside(1.15f));
    for (int i=0;i<20;++i) step();
    if (glm::distance(player(lead).feet(),outside(1.15f))>.3f) {
        std::cout << "  front blocked=" << player(lead).feet() << '\n';
        const glm::vec3 along(-panel.outward.z,0,panel.outward.x);
        approach(outside(2.f));
        approach(outside(2.f)+along*3.f);
        approach(outside(.65f)+along*3.f);
        approach(outside(.65f));
        approach(outside(1.15f));
        for (int i=0;i<20;++i) step();
        std::cout << "  side approach=" << player(lead).feet() << '\n';
        if (glm::distance(player(lead).feet(),outside(1.15f))>.3f)
            throw std::runtime_error("Street approach blocked at "+building);
    }
    for (const auto id:{lead,other}) {
        Command c=walk(player(id).feet(),sill);
        c.movement.forward=0; c.objectHandling=true; c.left=true;
        c.slot=world.players().at(id).weapons.slot();
        bool grabbed=false;
        for (int tick=0;tick<27;++tick) {
            c.drag.y=tick<5 ? (id==lead?-30.f:30.f) : 0;
            if (id==lead) step(c,{}); else step({},c);
            grabbed|=world.players().at(id).interaction.grabbedDoor()==entrance;
        }
        step(); step(); step();
        std::cout << "  player=" << id << " start=" << player(id).feet() << " grip=" << grabbed
                  << " angle=" << doors.angle(entrance) << '\n';
        if (!grabbed || std::abs(doors.angle(entrance))<.1f) throw std::runtime_error("Door grip failed");
        doors.setAngle(entrance,0);
    }
    doors.setAngle(entrance,1.57f);
    for (int i=0;i<100;++i) {
        auto a=walk(player(lead).feet(),inside),b=walk(player(other).feet(),outside(1.8f));
        if (glm::distance(xz(player(lead).feet()),xz(inside))<.1f) a={};
        if (glm::distance(xz(player(other).feet()),xz(outside(1.8f)))<.1f) b={};
        step(a,b);
    }
    std::cout << "  crossing=" << player(lead).feet() << " opposite=" << player(other).feet()
              << " angle=" << doors.angle(entrance) << '\n';
    if (glm::dot(player(lead).feet()-sill,panel.outward)>-.3f || glm::dot(player(other).feet()-sill,panel.outward)<.3f) {
        // Head-on traffic can fill the entire aperture. Back the arriving
        // player out to make room for the departing player before continuing.
        for (int i=0;i<100;++i)
            step(walk(player(lead).feet(),outside(2.6f)),walk(player(other).feet(),outside(1.3f)));
        std::cout << "  head-on blocked, after yielding=" << player(lead).feet()
                  << " opposite=" << player(other).feet() << '\n';
        if (glm::dot(player(other).feet()-sill,panel.outward)<.3f) {
            for (const auto& c:scene.collision->contacts(player(other).feet(),.3f,1.8f,.06f))
                if (c.normal.y<.7f) std::cout << "  contact=" << c.point << " normal=" << c.normal << " door=" << c.door << '\n';
            throw std::runtime_error("Exit blocked after yielding");
        }
    }
    world.leave(other);
    approach(inside);
    std::cout << "  entry=" << player(lead).feet() << '\n';
    if (glm::dot(player(lead).feet()-sill,panel.outward)>-.3f)
        throw std::runtime_error("Could not enter after opposing traffic");
    const std::size_t count=pursuit ? groupSize : 0;
    for (std::size_t id=0;id<count;++id) {
        const auto p=outside(3.f+float(id));
        const auto pose=glm::rotate(glm::translate(glm::mat4(1),p),std::atan2(-panel.outward.x,-panel.outward.z),{0,1,0});
        scene.zombies.activateInteriorZombie(id,pose);
    }
    std::size_t next=0;
    int waiting=0;
    std::array<bool,groupSize> entered{},upstairs{};
    const auto observe=[&] {
        for (std::size_t id=0;id<count;++id) {
            const auto feet=glm::vec3(scene.zombies.instances[id].restRoot[3]);
            entered[id]|=plan.contains(xz(feet));
            upstairs[id]|=entered[id] && feet.y>=plan.floorHeight(level)-.08f;
        }
    };
    for (int i=0;i<5400 && next<path.points.size();++i) {
        const auto p=player(lead).feet(),target=path.points[next].point;
        if (glm::length(xz(target-p))<.22f && std::abs(target.y-p.y)<.28f) {
            ++next; waiting=0; continue;
        }
        if (++waiting>240+glm::distance(target,path.points[next?next-1:0].point)*60) {
            std::cout << "  blocked waypoint=" << next << " feet=" << p << " target=" << target << '\n';
            break;
        }
        step(walk(p,target),{}); observe();
    }
    for (int i=0;i<120;++i) { step(); observe(); }
    std::size_t contents=0;
    for (const auto& pose:scene.groundItems->poses()) {
        const auto center=pose.body.center;
        if (center.y>=plan.floorHeight(unit.storey) && center.y<plan.ceilingHeight(unit.storey) &&
            viewer::house_polygon::contains(unit.polygon,xz(center))) ++contents;
    }
    std::cout << "  player-end=" << player(lead).feet() << " points=" << next << '/' << path.points.size()
              << " flat-items=" << contents << '\n';
    bool chased=false;
    for (std::size_t id=0;id<count;++id) {
        const auto& actor=scene.zombies.instances[id];
        chased|=actor.chaseRevision!=0;
        std::cout << "  zombie=" << id << " feet=" << glm::vec3(actor.restRoot[3]) << " entered=" << entered[id] << " reached-level=" << upstairs[id] << " chases=" << actor.chaseRevision << '\n';
        scene.zombies.setInteriorSleeping(id,true);
    }
    if (pursuit && !chased) throw std::runtime_error("No pursuer acquired the player");
    // Independently exercise a remembered upper-room target without giving
    // the naturally pursuing group knowledge of an unseen player's position.
    if (next!=path.points.size()) place(lead,goal);
    scene.zombies.activateInteriorZombie(0,glm::translate(glm::mat4(1),inside));
    auto* actor=scene.zombies.behaviors.find(0);
    actor->state=viewer::ZombieState::investigating;
    actor->target=goal;
    const auto arrived=[&](glm::vec3 p) {
        return glm::distance(p,goal)<1.6f && viewer::house_polygon::contains(plan.rooms.at(destination).polygon,xz(p));
    };
    for (int i=0;i<60*(best/1.2f+8);++i) {
        step();
        if (arrived(glm::vec3(scene.zombies.instances[0].restRoot[3]))) break;
    }
    const auto probe=glm::vec3(scene.zombies.instances[0].restRoot[3]);
    std::cout << "  investigation=" << probe << " distance=" << glm::distance(probe,goal) << std::endl;
    scene.zombies.setInteriorSleeping(0,true);
    world.leave(lead);
    if (!contents || next!=path.points.size() || !arrived(probe))
        throw std::runtime_error("Incomplete walk or room investigation in "+building);
}
}
int main(int argc,char** argv) {
    try {
        constexpr auto usage="Usage: walk_prefab_interiors MAP.glb BUILDING [--floor N] [--no-pursuit]";
        if (argc<3) throw std::runtime_error(usage);
        std::size_t level=2;
        bool pursuit=true;
        for (int i=3;i<argc;++i) {
            const std::string arg=argv[i];
            if (arg=="--no-pursuit") pursuit=false;
            else if (arg=="--floor" && i+1<argc) {
                const std::string value=argv[++i];
                if (value.empty() || value.find_first_not_of("0123456789")!=std::string::npos)
                    throw std::runtime_error(usage);
                level=std::stoul(value);
            } else throw std::runtime_error(usage);
        }
        Options options; options.map=argv[1]; options.zombieCount=groupSize; options.cars=false;
        Scene scene(options);
        scene.interiorZombies.reset();
        for (std::size_t id=0;id<groupSize;++id) scene.zombies.setInteriorSleeping(id,true);
        std::cout << std::unitbuf << std::fixed << std::setprecision(3);
        exercise(scene,argv[2],level,pursuit);
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
