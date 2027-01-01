#include "interior_objects.hpp"
#include "canopy.hpp"
#include "floorplan_layer.hpp"
#include "ground_items.hpp"
#include "nail_placement.hpp"

#include <box3d/box3d.h>
#include <algorithm>
#include <stdexcept>

namespace viewer {
namespace {
// Ground IDs increase at creation. Rebuild contacts in that order even if
// dense removal shuffled the slots or several rooms return together.
using GroundRecords = std::vector<const GroundItemState*>;
void creationOrder(GroundRecords& records) {
    std::sort(records.begin(),records.end(),[](auto* a,auto* b){ return a->id<b->id; });
}
}

void GroundItems::clear() {
    dormant_.clear();
    while (!entries_.empty()) remove(entries_.size()-1);
}

std::size_t GroundItems::totalCount() const {
    auto count = entries_.size();
    for (const auto& building : dormant_) count += building.second.size();
    return count;
}

void GroundItems::appendDormant(std::vector<GroundItemState>& saved) const {
    saved.reserve(saved.size()+totalCount()-count());
    for (const auto& [name, records] : dormant_)
        saved.insert(saved.end(),records.begin(),records.end());
}

void GroundItems::restore(const PlayerInventory& catalog, const FloorplanLayer& floors,
                          const std::vector<GroundItemState>& saved) {
    if (replica_ || totalCount()) throw std::logic_error("Expected an empty authoritative ground layer");
    GroundRecords records;
    records.reserve(saved.size());
    for (const auto& record : saved) records.push_back(&record);
    creationOrder(records);
    std::uint64_t previous=0;
    for (const auto* savedItem : records) {
        const auto& record=*savedItem;
        if (record.id<=previous || record.id >= (std::uint64_t(1)<<63))
            throw std::runtime_error("Invalid campaign ground item ID");
        previous=record.id;
        // Validate even distant records now, before accepting a restored field.
        const auto pose = restoreGroundItem(catalog,record);
        nextId_ = std::max(nextId_,record.id+1);
        if (const auto building = floors.unloadedInterior(record.center))
            dormant_[*building].push_back(record);
        else spawnSaved(pose);
    }
}

bool GroundItems::canUnload(std::size_t index) const {
    const auto id = entries_[index].id;
    if (reserved_.count(id) || grabbed(index)) return false;
    const auto opening = liquidOpenings_.find(id);
    if (opening!=liquidOpenings_.end() && opening->second.wet && entries_[index].item.liquidFillLitres()>0)
        return false;
    // The wall mount and canopy hinges are recreated from the record. Any
    // extra joint (a nail, binding, carried prop, etc.) needs the original body.
    const auto settled = [&](const PhysicsProp& prop) {
        return !prop.awake() && !bodies_.physicsWorld()->isCraftingHeld(prop.body());
    };
    if (const auto it=canopies_.find(id); it!=canopies_.end()) {
        std::size_t joints = 0;
        for (int p=0; p<Canopy::panelCount; ++p) {
            const auto part = it->second->prop(p);
            if (!settled(part)) return false;
            joints += b3Body_GetJointCount(part.body());
        }
        return joints == 2*it->second->hingeCount();
    }
    const auto prop=bodies_.prop(index);
    return !bodies_.physicsWorld()->isCraftingHeld(prop.body()) && !(nails_ && nails_->pinned(prop)) &&
           b3Body_GetJointCount(prop.body()) == (mounts_.count(id) ? 1 : 0) && bodies_.settledForUnload(index);
}

void InteriorObjects::activate(const FloorplanLayer& floors, GroundItems& items, BoxLayer& boxes,
                               const PlayerInventory& catalog) {
    GroundRecords records;
    for (const auto& [name,building] : items.dormant_) {
        if (floors.unloaded(name)) continue;
        for (const auto& record : building) records.push_back(&record);
    }
    if (!records.empty()) {
        creationOrder(records);
        const auto first=items.count();
        for (const auto* record : records) items.spawnSaved(restoreGroundItem(catalog,*record));
        items.bodies_.markInitialSettling(first);
        for (auto it=items.dormant_.begin(); it!=items.dormant_.end();) {
            if (floors.unloaded(it->first)) ++it;
            else it=items.dormant_.erase(it);
        }
    }
    for (std::size_t i=0; i<boxes.count(); ++i) {
        const auto& building=boxes.dormantBuilding(i);
        if (!building.empty() && !floors.unloaded(building)) boxes.reactivate(i);
    }
}

void InteriorObjects::stream(FloorplanLayer& floors, GroundItems& items, BoxLayer& boxes,
                             const PlayerInventory& catalog, const std::vector<glm::vec3>& observers,
                             const std::vector<glm::vec3>& support,
                             const std::function<bool(const HouseFloorplan&)>& releaseOthers) {
    const auto revision=floors.revision();
    floors.update(observers,support,[&](const HouseFloorplan& plan) {
        // Use the physical positions at eviction, not the house of origin.
        // Query the two broadphases only when the last observer has left.
        std::vector<std::size_t> ground, crates;
        // Observe every candidate in the same time window, even while one is moving.
        bool ready=true;
        for (const auto& pose : items.bodies_.query(plan.minimum,plan.maximum)) {
            if (!plan.containsInterior(pose.center)) continue;
            const auto& item=items.entries_[pose.index].item;
            if (!items.canUnload(pose.index) || (!item.custom() && !catalog.definition(item.prototype())))
                ready=false;
            ground.push_back(pose.index);
        }
        for (const auto& pose : boxes.query(plan.minimum,plan.maximum)) {
            if (!plan.containsInterior(pose.center)) continue;
            if (!boxes.canUnload(pose.index)) ready=false;
            crates.push_back(pose.index);
        }
        if (!ready || (releaseOthers && !releaseOthers(plan))) return false;
        if (!ground.empty()) {
            // Dense removal swaps in the last entry. Capture the entire stack
            // before removing anything, then erase from highest index down.
            std::sort(ground.begin(),ground.end(),std::greater<>());
            auto& records=items.dormant_[plan.name];
            records.reserve(records.size()+ground.size());
            for (const auto index : ground) records.push_back(captureGroundItem(items.pose(index)));
            for (const auto index : ground) items.remove(index);
        }
        for (const auto index : crates) boxes.unload(index,plan.name);
        return true;
    });
    if (revision!=floors.revision()) activate(floors,items,boxes,catalog);
}
} // namespace viewer
