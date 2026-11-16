#include "prefab_floorplan.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "collision_world.hpp"
#include "house_navigation.hpp"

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
}
// Optional publication audit; never regenerates or changes the supplied map.
int main(int argc, char** argv) {
    try {
        if (argc < 2) throw std::runtime_error("Usage: audit_prefab_interiors MAP.glb [BUILDING]");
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
        for (auto& [name, source] : sources) {
            if (argc > 2 && name != argv[2]) continue;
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
            std::cout << name << ',' << block->storeys << " floors," << plan->apartments.size()
                      << " flats," << plan->rooms.size() << " rooms," << plan->doors.size()
                      << " doors," << (connected ? "connected" : "unreachable rooms") << '\n';
        }
        std::cout << "Prefab audit: " << candidates << " candidates, " << generated << " layouts, "
                  << apartments << " flats, " << accessible << " fully connected layouts\n";
        std::cout << "Templates: " << templates[0] << " studios, " << templates[1]
                  << " one-bedroom, " << templates[2] << " two-bedroom\n";
        return generated ? 0 : 1;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
