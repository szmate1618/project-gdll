#include "floorplan_layer.hpp"
#include "collision_world.hpp"
#include "window_layer.hpp"
#include "door_layer.hpp"
#include "model_merge.hpp"
#include "house_layout.hpp"
#include "house_polygon.hpp"
#include "prefab_floorplan.hpp"
#include "building_footprints.hpp"
#include "house_navigation.hpp"
#include "authored_floorplan.hpp"
#include "basic_floorplan.hpp"
#include "small_building_floorplan.hpp"
#include "low_rise_floorplan.hpp"
#include "complex_floorplan.hpp"
#include "building_use.hpp"
#include "utility_floorplan.hpp"
#include "shop_floorplan.hpp"
#include "industrial_floorplan.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <limits>

namespace viewer {
namespace {
constexpr float cellSize = 32;
std::string key(const std::string& name, const std::string& suffix) {
    if (name.rfind("building_", 0) != 0 || name.size() <= suffix.size() ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) return {};
    return name.substr(0, name.size() - suffix.size());
}
int cell(float p) { return static_cast<int>(std::floor(p / cellSize)); }
bool finite(glm::vec3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && glm::all(glm::lessThan(glm::abs(p), glm::vec3(1e8f))); }
} // namespace
struct FloorplanLayer::Impl {
    const Model* source;
    DoorLayer* doors;
    CollisionWorld* collision;
    const WindowLayer* windows;
    std::vector<DoorPanel> entrances;
    struct Entrance {
        glm::vec3 center;
        std::string building;
        std::optional<std::size_t> door; // Crawl gaps are always open.
    };
    std::map<std::string, HouseSource> sources;
    std::map<std::string, PrefabBlock> blocks; // Shell metadata only; no generated rooms/meshes.
    std::map<std::string, LowRiseBuilding> lowRise;
    std::map<std::string, BuildingSections> complex;
    std::map<std::pair<int, int>, std::vector<Entrance>> cells;
    std::set<std::string> rejected;
    std::map<std::string, HouseFloorplan> resident;
    std::set<std::string> pinned;
    std::unique_ptr<BuildingFootprints> footprints;
    std::map<std::string, HouseNavigationGraph> graphs;
    std::vector<std::string> unindexedPlans;
    std::uint64_t graphGeneration = 0;
    Model renderModel;
    std::vector<StairFlight> stairs;
    std::map<std::size_t, std::size_t> doorDraws;
    std::set<std::string> rendered;
    std::uint64_t revision = 1;

    void publish(bool collisionChanged) {
        Model collisionModel;
        renderModel = {}; doorDraws.clear(); stairs.clear();
        for (const auto& entry : resident) {
            const auto& plan = entry.second;
            if (collisionChanged) appendStaticModel(collisionModel, Model(plan.structure));
            if (!rendered.count(entry.first)) continue;
            const auto materialOffset = static_cast<int>(renderModel.materials.size());
            // Replace only the render copy. Preserve draw indices, materials
            // and the continuous ramps used by collision and navigation.
            Model visible(plan.structure);
            for (const auto& stair : plan.stairs) {
                auto& mesh = visible.primitives.at(stair.rampPrimitive);
                mesh.vertices.clear();
                mesh.indices.clear();
            }
            for (const auto& stair : plan.stairs) {
                const glm::vec2 centre(stair.bottom.x, stair.bottom.z);
                const glm::vec2 span(stair.top.x - stair.bottom.x, stair.top.z - stair.bottom.z);
                const auto across = glm::normalize(glm::vec2(-span.y, span.x));
                const float width = 2 * std::abs(glm::dot(stair.ramp.front() - centre, across));
                stairs.emplace_back(stair.bottom, stair.top, width);
                stairs.back().appendSteps(visible.primitives.at(stair.rampPrimitive));
            }
            appendStaticModel(renderModel, std::move(visible));
            for (const auto& door : plan.doors) {
                const auto draw = renderModel.draws.size();
                auto mesh = door.geometry; mesh.material += materialOffset;
                renderModel.draws.push_back({renderModel.primitives.size(), glm::mat4(1), "house_interior_door"});
                renderModel.primitives.push_back(std::move(mesh));
                doorDraws.emplace(draw, door.id);
            }
        }
        if (collisionChanged) collision->setRuntimeGeometry(collisionModel);
        ++revision;
    }
};
FloorplanLayer::FloorplanLayer(const Model& model, DoorLayer& doors, CollisionWorld& collision)
    : impl_(std::make_unique<Impl>()) {
    auto& data = *impl_;
    data.source = &model; data.doors = &doors; data.collision = &collision; data.windows = collision.windows();
    data.footprints = std::make_unique<BuildingFootprints>(model);
    const auto exteriorCount = doors.count();
    data.entrances.reserve(exteriorCount);
    for (std::size_t i = 0; i < model.draws.size(); ++i) {
        const auto& draw = model.draws[i];
        auto name = key(draw.name, "_windows");
        if (!name.empty() && !draw.lowDetail) data.sources[name].windows.push_back(i);
        if (draw.detailDistance > 0 && !draw.lowDetail) continue;
        name = key(draw.name, "_walls");
        if (!name.empty()) data.sources[name].walls.push_back(i);
        name = key(draw.name, "_roof");
        if (!name.empty()) data.sources[name].roofs.push_back(i);
    }
    for (std::size_t i = 0; i < exteriorCount; ++i) {
        const auto& panel = doors.panel(i);
        data.entrances.push_back(panel);
        const auto name = key(model.draws.at(panel.draw).name, "_doors");
        const auto found = data.sources.find(name);
        if (found == data.sources.end()) continue;
        found->second.name = name; found->second.doors.push_back(i);
        data.cells[{cell(panel.center.x), cell(panel.center.z)}].push_back({panel.center, name, i});
    }
    for (const auto& gap : collision.crawlOpenings()) {
        const auto name = key(model.draws.at(gap.wallDraw).name, "_walls");
        if (data.sources.count(name))
            data.cells[{cell(gap.center.x), cell(gap.center.z)}].push_back({gap.center, name, std::nullopt});
    }
    // Ground: entry/side doors and at most two living partitions. Upper floors:
    // at most four rooms per side, each adding one connection. The 10 m house
    // height / 2.4 m minimum storey permits at most three upper floors.
    // Reserve by sorted identity and loaded window rows, never activation order.
    for (auto& entry : data.sources) {
        auto& source = entry.second;
        source.name = entry.first;
        if (excludesBuildingInterior(buildingUse(model,source.name)) && !model.authoredFloorplans.count(source.name)) {
            data.rejected.insert(source.name); continue;
        }
        if (source.doors.empty()) continue;
        const auto authored = model.authoredFloorplans.find(source.name);
        if (authored != model.authoredFloorplans.end()) {
            std::size_t count = 0;
            for (const auto& wall : authored->second->layout.partitions) count += wall.openings.size();
            source.firstDoor = doors.reserveRuntimeDoors(count);
            continue;
        }
        const auto& use=buildingUse(model,source.name);
        if (utilityBuilding(use)) {
            if (auto sections=prepareBuildingSections(model,source,*data.footprints,1))
                data.complex.emplace(source.name,std::move(*sections));
            const auto capacity=smallShopUse(use)!=ShopUse::None ? shopDoorCapacity :
                industrialBuildingUse(use)!=IndustrialUse::None ? industrialDoorCapacity : 0;
            source.firstDoor=doors.reserveRuntimeDoors(capacity);
            continue;
        }
        const auto upperStoreys = houseUpperStoreyCount(model, source);
        auto sections=prepareBuildingSections(model,source,*data.footprints);
        if (auto block = classifyPrefabBlock(model, source)) {
            auto capacity=prefabDoorCapacity(*block, source.doors.size());
            if (sections) capacity=std::max(capacity,complexDoorCapacity(*sections,upperStoreys+1,source.doors.size()));
            source.firstDoor = doors.reserveRuntimeDoors(capacity);
            data.blocks.emplace(source.name, std::move(*block));
            if (sections) data.complex.emplace(source.name,std::move(*sections));
            continue;
        }
        auto capacity = source.doors.size() * 3 + 2 + 2 * house_layout::maxUpperRoomsPerSide * std::min<std::size_t>(3, upperStoreys);
        if (auto building = classifyLowRiseBuilding(model, source)) {
            capacity = std::max(capacity, lowRiseDoorCapacity(*building, upperStoreys + 1, source.doors.size()));
            data.lowRise.emplace(source.name, std::move(*building));
        }
        if (sections) {
            capacity=std::max(capacity,complexDoorCapacity(*sections,upperStoreys+1,source.doors.size()));
            data.complex.emplace(source.name,std::move(*sections));
        }
        source.firstDoor = doors.reserveRuntimeDoors(capacity);
    }
}
FloorplanLayer::~FloorplanLayer() {
    for (const auto& entry : impl_->resident) for (const auto& door : entry.second.doors)
        impl_->doors->evictRuntimeDoor(door.id);
    if (!impl_->resident.empty()) impl_->collision->setRuntimeGeometry({});
}
void FloorplanLayer::update(const std::vector<glm::vec3>& observers,
                           const std::vector<glm::vec3>& physicsSupport, const ReleaseContents& release) {
    auto& data = *impl_;
    bool changed = false;
    // Physics support matters only when an interior would otherwise be evicted.
    // Resolve all support points once, on the first such candidate.
    std::optional<std::set<std::string>> supportedBuildings;
    for (auto it = data.resident.begin(); it != data.resident.end();) {
        const auto& plan = it->second;
        const bool keep = std::any_of(observers.begin(), observers.end(), [&](glm::vec3 p) {
            if (!finite(p)) return false;
            return plan.distanceSquared(p) <= 30 * 30 + .001f;
        });
        if (keep || data.pinned.count(it->first)) { ++it; continue; }
        if (!supportedBuildings) {
            supportedBuildings.emplace();
            for (const auto p : physicsSupport) {
                if (!finite(p)) continue;
                // Part centers can sit just outside a supporting slab at a doorway.
                for (const auto& name : data.footprints->near(p, 1.f)) {
                    const auto resident = data.resident.find(name);
                    if (resident != data.resident.end() && resident->second.distanceSquared(p) <= 1.f)
                        supportedBuildings->insert(name);
                }
            }
        }
        if (supportedBuildings->count(it->first) || (release && !release(plan))) { ++it; continue; }
        for (const auto& door : plan.doors) data.doors->evictRuntimeDoor(door.id);
        data.graphs.erase(it->first);
        it = data.resident.erase(it); changed = true;
    }
    std::set<std::string> candidates = data.pinned;
    for (const auto p : observers) {
        if (!finite(p)) continue;
        // A changed window is also an entrance for visibility and debris.
        // Do not generate remote buildings on a shot, including scoped hits.
        if (const auto* windows=data.windows) {
            const glm::vec3 extent(20,1000,20);
            for (auto id:windows->nearby(p-extent,p+extent)) {
                const auto state=windows->state(id);
                const auto d=windows->opening(id).center-p;
                if ((state.broken() || state.angle) && d.x*d.x+d.z*d.z<=20*20)
                    candidates.insert(windows->building(id).name);
            }
        }
        for (const auto& name : data.footprints->near(p, 20)) {
            const auto found = data.sources.find(name);
            if (found != data.sources.end() && (found->second.doors.empty() ||
                data.footprints->containsInterior(name,p))) candidates.insert(name);
        }
        for (int x = cell(p.x - 20); x <= cell(p.x + 20); ++x) for (int z = cell(p.z - 20); z <= cell(p.z + 20); ++z) {
            const auto found = data.cells.find({x, z});
            if (found == data.cells.end()) continue;
            for (const auto& entry : found->second) {
                const auto d = entry.center - p;
                if (glm::dot(d, d) <= 20 * 20 && (!entry.door || std::abs(data.doors->angle(*entry.door)) > .1f))
                    candidates.insert(entry.building);
            }
        }
    }
    // Keep only the accepted layout's immutable walking spaces until publish()
    // installs the floors. Live door anchors and floor support are checked again.
    std::map<std::string, HouseNavigationSpaces> validatedSpaces;
    for (const auto& name : candidates) {
        if (!data.sources.count(name) || data.resident.count(name) || data.rejected.count(name)) continue;
        const auto& source = data.sources.at(name);
        const auto supported = [&](std::optional<HouseFloorplan> candidate) -> std::optional<HouseFloorplan> {
            if (!candidate) return std::nullopt;
            CollisionWorld support(candidate->structure);
            auto spaces = prepareHouseNavigationSpaces(*candidate);
            const HouseNavigationGraph navigation(*candidate, *data.doors, support, 0, spaces);
            if (!navigation.reachesAllRooms(source.doors)) return std::nullopt;
            validatedSpaces.emplace(name, std::move(spaces));
            return candidate;
        };
        const auto block = data.blocks.find(name);
        const auto authored = data.source->authoredFloorplans.find(name);
        const auto& use=buildingUse(*data.source,name);
        const bool heuristic=!utilityBuilding(use) && buildingUsePolicy(use)!=BuildingUsePolicy::OpenShelter;
        std::optional<HouseFloorplan> plan;
        if (authored!=data.source->authoredFloorplans.end())
            plan=generateAuthoredFloorplan(*authored->second,source,data.entrances);
        else if (utilityBuilding(use)) {
            const auto sections=data.complex.find(name);
            const auto* building=sections==data.complex.end() ? nullptr : &sections->second;
            plan=supported(generateShopFloorplan(*data.source,source,data.entrances,building));
            if (!plan) plan=supported(generateIndustrialFloorplan(*data.source,source,data.entrances,building));
            // A service strip may fail whole-building navigation. Retry the
            // original open utility geometry while retaining its operational use.
            if (!plan) plan=supported(generateIndustrialFloorplan(*data.source,source,data.entrances,building,false));
            if (!plan) plan=supported(generateUtilityFloorplan(*data.source,source,data.entrances,building));
        } else if (heuristic) plan=block==data.blocks.end() ?
            generateHouseFloorplan(*data.source,source,data.entrances) :
            generatePrefabFloorplan(*data.source,source,data.entrances,block->second);
        if (!plan && heuristic) plan = generateSmallBuildingFloorplan(*data.source, source, data.entrances);
        if (!plan && heuristic) {
            const auto building = data.lowRise.find(name);
            if (building != data.lowRise.end())
                plan = generateLowRiseFloorplan(*data.source, source, data.entrances, building->second);
        }
        if (!plan && heuristic) {
            const auto building=data.complex.find(name);
            if (building!=data.complex.end()) for (const auto mode:{ComplexLayout::Rooms,ComplexLayout::OpenSections}) {
                plan = supported(generateComplexFloorplan(*data.source, source, data.entrances, building->second, mode));
                if (plan) break;
            }
        }
        if (!plan) plan = generateBasicFloorplan(*data.source, source, data.entrances, *data.footprints);
        if (!plan) {
            // Records for a shell without a usable interior can now wake on terrain.
            data.rejected.insert(name);
            ++data.revision;
            continue;
        }
        applyBuildingUse(*plan,use);
        for (const auto& door : plan->doors) data.doors->installRuntimeDoor(door.id, door.panel);
        data.resident.emplace(name, std::move(*plan)); changed = true;
    }
    std::set<std::string> rendered;
    for (const auto& [name, plan] : data.resident)
        if (std::any_of(observers.begin(), observers.end(), [&](glm::vec3 p) {
                return finite(p) && plan.distanceSquared(p) <= 30 * 30 + .001f;
            })) rendered.insert(name);
    const bool renderChanged = data.rendered != rendered;
    data.rendered = std::move(rendered);
    if (changed || renderChanged) data.publish(changed);
    if (changed) {
        data.unindexedPlans.clear();
        for (const auto& [name, plan] : data.resident) {
            if (!data.footprints->rings(name)) data.unindexedPlans.push_back(name);
            if (data.graphs.count(name)) continue;
            const auto checked = validatedSpaces.find(name);
            auto spaces = checked == validatedSpaces.end() ? prepareHouseNavigationSpaces(plan) : std::move(checked->second);
            data.graphs.try_emplace(name, plan, *data.doors, *data.collision, ++data.graphGeneration, spaces);
        }
    }
}
void FloorplanLayer::pinBuildings(const std::vector<std::string>& buildings) {
    impl_->pinned = {buildings.begin(), buildings.end()};
}
void FloorplanLayer::loadRequired(const std::vector<glm::vec3>& returns) {
    update(returns, {}, [](const HouseFloorplan&) { return false; });
}
bool FloorplanLayer::unloaded(const std::string& building) const {
    return !impl_->resident.count(building) && impl_->sources.count(building) && !impl_->rejected.count(building);
}
std::optional<std::string> FloorplanLayer::unloadedInterior(glm::vec3 center) const {
    const auto name = impl_->footprints->find(center);
    if (name && unloaded(*name) && impl_->footprints->containsInterior(*name,center) &&
        buildingUsePolicy(buildingUse(*impl_->source,*name))!=BuildingUsePolicy::OpenShelter) return name;
    return {};
}
std::uint64_t FloorplanLayer::revision() const { return impl_->revision; }
std::size_t FloorplanLayer::residentCount() const { return impl_->resident.size(); }
const std::map<std::string, HouseFloorplan>& FloorplanLayer::resident() const { return impl_->resident; }
bool FloorplanLayer::isRendered(const std::string& building) const { return impl_->rendered.count(building)!=0; }
const Model& FloorplanLayer::renderModel() const { return impl_->renderModel; }
const std::vector<StairFlight>& FloorplanLayer::stairs() const { return impl_->stairs; }
const std::map<std::size_t, std::size_t>& FloorplanLayer::doorDraws() const { return impl_->doorDraws; }
const DoorLayer& FloorplanLayer::doors() const { return *impl_->doors; }
const BuildingFootprints& FloorplanLayer::footprints() const { return *impl_->footprints; }
std::optional<std::string> FloorplanLayer::navigationHouse(glm::vec3 point) const {
    const auto house = impl_->footprints->find(point);
    if (house && impl_->graphs.count(*house)) return house;
    for (const auto& name : impl_->unindexedPlans) {
        const auto& plan = impl_->resident.at(name);
        if (point.x >= plan.minimum.x && point.x <= plan.maximum.x &&
            point.z >= plan.minimum.z && point.z <= plan.maximum.z && plan.containsInterior(point)) return name;
    }
    return std::nullopt;
}
const HouseNavigationGraph* FloorplanLayer::navigationGraph(const std::string& building) const {
    const auto found = impl_->graphs.find(building);
    return found == impl_->graphs.end() ? nullptr : &found->second;
}
} // namespace viewer
