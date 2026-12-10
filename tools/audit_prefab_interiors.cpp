#include "prefab_floorplan.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "collision_world.hpp"
#include "house_navigation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <array>
#include <map>
#include <set>
#include <stdexcept>

namespace {
std::string building(const std::string& name, const std::string& suffix) {
    if (name.rfind("building_", 0) != 0 || name.size() <= suffix.size() ||
        name.compare(name.size()-suffix.size(), suffix.size(), suffix)) return {};
    return name.substr(0, name.size()-suffix.size());
}
void reportWarnings(const viewer::HouseFloorplan& plan, const viewer::HouseNavigationGraph& graph,
                    const viewer::HouseSource& source, const viewer::DoorLayer& doors) {
    using Kind = viewer::HouseNavigationGraph::Kind;
    std::vector<bool> reached(graph.nodes().size());
    std::vector<std::size_t> pending;
    std::cout << plan.name << " warnings:";
    for (const auto id : source.doors) {
        const auto& panel = doors.panel(id);
        const auto node = std::find_if(graph.nodes().begin(), graph.nodes().end(),
            [id](const auto& n) { return n.door == id; });
        if (node == graph.nodes().end()) {
            const float threshold=panel.center.y-panel.halfExtents.y-.01f;
            std::cout << " missing-door=" << id << " threshold=" << threshold;
            for (const auto& room : plan.rooms)
                if (std::find(room.entrances.begin(),room.entrances.end(),id)!=room.entrances.end())
                    std::cout << " floor=" << plan.roomFloor(room) << " rise=" << threshold-plan.roomFloor(room);
            continue;
        }
        const auto index = std::size_t(node-graph.nodes().begin());
        if (graph.edges()[index].empty()) std::cout << " isolated-door=" << id;
        reached[index] = true;
        pending.push_back(index);
    }
    for (std::size_t i=0; i<pending.size(); ++i)
        for (const auto& edge : graph.edges()[pending[i]]) if (!reached[edge.to]) {
            reached[edge.to] = true;
            pending.push_back(edge.to);
        }
    std::map<std::string,int> missing;
    std::size_t room=0;
    for (std::size_t i=0; i<graph.nodes().size(); ++i) {
        const auto& node=graph.nodes()[i];
        if (node.kind==Kind::RoomCenter) {
            const auto& r=plan.rooms.at(room++);
            if (!reached[i]) ++missing[r.name()];
        } else if (node.kind!=Kind::Door && graph.edges()[i].size()==1)
            std::cout << " isolated-landing=" << node.storey;
    }
    for (const auto& [kind, count] : missing) std::cout << " unreachable-" << kind << '=' << count;
    std::cout << '\n';
}
std::size_t checkCommonPaths(const viewer::HouseFloorplan& plan, const viewer::HouseNavigationGraph& graph) {
    auto details = plan.structure;
    details.draws.erase(std::remove_if(details.draws.begin(),details.draws.end(),[](const auto& draw) {
        return draw.name.rfind("apartment_common_",0) != 0;
    }),details.draws.end());
    viewer::CollisionWorld collision(details);
    std::size_t checked = 0;
    for (std::size_t from=0;from<graph.edges().size();++from) for (const auto& edge : graph.edges()[from]) {
        if (edge.to<=from) continue;
        for (std::size_t i=1;i<edge.points.size();++i) {
            const auto a=edge.points[i-1], b=edge.points[i];
            const int samples=std::max(1,int(std::ceil(glm::distance(a,b)/.08f)));
            for (int sample=0;sample<=samples;++sample) {
                const auto feet=glm::mix(a,b,float(sample)/samples)+glm::vec3(0,.003f,0);
                ++checked;
                if (!collision.contacts(feet,.30f,1.8f,.005f).empty())
                    throw std::runtime_error(plan.name+": common detail blocks edge "+std::to_string(from)+" -> "+
                        std::to_string(edge.to)+" at "+std::to_string(feet.x)+","+std::to_string(feet.y)+","+std::to_string(feet.z));
            }
        }
    }
    return checked;
}
}
// Optional publication audit; never regenerates or changes the supplied map.
int main(int argc, char** argv) {
    try {
        if (argc < 2) throw std::runtime_error("Usage: audit_prefab_interiors MAP.glb [BUILDING] [--check-common]");
        std::string requested;
        bool checkCommon = false;
        for (int i=2;i<argc;++i) {
            const std::string arg=argv[i];
            if (arg=="--check-common") checkCommon=true;
            else if (requested.empty() && arg.rfind("--",0)!=0) requested=arg;
            else throw std::runtime_error("Unknown audit argument: "+arg);
        }
        auto model = viewer::loadModel(argv[1]);
        const auto panels = viewer::prepareDoorPanels(model);
        viewer::DoorLayer doors(panels, std::make_shared<viewer::PhysicsWorld>());
        std::map<std::string, viewer::HouseSource> sources;
        for (std::size_t i = 0; i < model.draws.size(); ++i) {
            const auto& draw = model.draws[i];
            auto key = building(draw.name, "_windows");
            if (!key.empty() && !draw.lowDetail) sources[key].windows.push_back(i);
            if (draw.detailDistance > 0 && !draw.lowDetail) continue;
            key = building(draw.name, "_walls");
            if (!key.empty()) sources[key].walls.push_back(i);
            key = building(draw.name, "_roof");
            if (!key.empty()) sources[key].roofs.push_back(i);
        }
        for (std::size_t id = 0; id < panels.size(); ++id) {
            const auto key = building(model.draws.at(panels[id].draw).name, "_doors");
            const auto found = sources.find(key);
            if (found != sources.end()) found->second.doors.push_back(id);
        }
        std::size_t candidates = 0, generated = 0, accessible = 0, apartments = 0;
        std::array<std::size_t,3> templates{};
        std::size_t commonSamples = 0;
        for (auto& [name, source] : sources) {
            if (!requested.empty() && name != requested) continue;
            source.name = name; source.firstDoor = panels.size();
            const auto block = viewer::classifyPrefabBlock(model, source);
            if (!block) continue;
            ++candidates;
            const auto plan = viewer::generatePrefabFloorplan(model, source, panels, *block);
            if (!plan) { std::cout << name << ",rejected\n"; continue; }
            ++generated; apartments += plan->apartments.size();
            std::set<std::string> ids;
            for (std::size_t i = 0; i < plan->apartments.size(); ++i) {
                const auto& unit = plan->apartments[i];
                if (!ids.insert(unit.id).second || unit.rooms.size() < 2)
                    throw std::runtime_error(name + ": missing unit identity or bathroom subdivision");
                bool bathroom = false, living = false;
                std::size_t bedrooms = 0;
                for (const auto index : unit.rooms) {
                    const auto& room = plan->rooms.at(index);
                    if (room.apartment != i || room.storey != unit.storey)
                        throw std::runtime_error(name + ": inconsistent apartment room ownership");
                    bathroom |= room.purpose == viewer::HouseRoom::Purpose::Bathroom;
                    living |= room.purpose == viewer::HouseRoom::Purpose::Living;
                    bedrooms += room.purpose == viewer::HouseRoom::Purpose::Bedroom;
                }
                if (!bathroom || !living) throw std::runtime_error(name + ": missing essential room roles");
                if (bedrooms > 2) throw std::runtime_error(name + ": oversized flat template");
                ++templates[bedrooms];
            }
            viewer::CollisionWorld support(plan->structure);
            const viewer::HouseNavigationGraph graph(*plan, doors, support, 0);
            const bool connected = graph.reachesAllRooms(source.doors);
            accessible += connected;
            if (!connected) reportWarnings(*plan,graph,source,doors);
            if (checkCommon) commonSamples += checkCommonPaths(*plan,graph);
            std::cout << name << ',' << block->storeys << " floors," << plan->apartments.size()
                      << " flats," << plan->rooms.size() << " rooms," << plan->doors.size()
                      << " doors," << (connected ? "connected" : "navigation warning") << '\n';
        }
        std::cout << "Prefab audit: " << candidates << " candidates, " << generated << " layouts, "
                  << apartments << " flats, " << accessible << " fully connected layouts\n";
        std::cout << "Templates: " << templates[0] << " studios, " << templates[1]
                  << " one-bedroom, " << templates[2] << " two-bedroom\n";
        if (checkCommon) std::cout << "Common fixtures: " << commonSamples << " standing-capsule samples clear\n";
        return generated ? 0 : 1;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
