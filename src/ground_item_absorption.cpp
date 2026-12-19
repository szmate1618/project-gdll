#include "ground_items.hpp"
#include "inventory/item_mass.hpp"
#include "water_interaction.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <stdexcept>

namespace viewer {
namespace {
bool absorbent(const Item& item,std::size_t part) {
    const auto& parts=item.inventory().model.parts;
    if (part>=parts.size()) return false;
    const auto& tags=parts[part].tags;
    const auto has=[&](std::string_view tag) { return std::find(tags.begin(),tags.end(),tag)!=tags.end(); };
    return has("absorbent") || has("rag") || has("bandage") ||
        (parts.size()==1 && (item.hasTag("absorbent") || item.hasTag("rag") || item.hasTag("bandage")));
}
bool soak(Item& item, std::size_t part, const std::string& tag) {
    try { item=item.withPartTag(part,tag).withTag(tag); }
    catch (const std::invalid_argument&) { return false; }
    return true;
}
}
bool soakCarriedCloth(PlayerInventory& inventory) {
    bool changed = false;
    for (const auto& [id, item] : inventory.items()) {
        if (item.inventory().stackable && !inventory.quantity(id)) continue;
        const auto& parts = item.inventory().model.parts;
        std::optional<Item> wet;
        for (std::size_t part=0; part<parts.size(); ++part) {
            const auto& tags = parts[part].tags;
            if (!absorbent(item,part) || std::find(tags.begin(),tags.end(),"soaked_water") != tags.end()) continue;
            if (!wet) wet = item;
            soak(*wet,part,"soaked_water");
        }
        if (wet && wet->hasTag("soaked_water")) changed |= inventory.setItemTags(*wet);
    }
    return changed;
}

void GroundItems::refreshAbsorbentShapes(std::size_t index) {
    const auto& item=entries_.at(index).item;
    bool cloth = false;
    for (std::size_t part=0;part<bodies_.colliders(index).size();++part) {
        const auto shape=bodies_.colliderShape(index,part);
        auto filter=b3Shape_GetFilter(shape);
        filter.categoryBits&=~absorbentBodyCategory;
        if (absorbent(item,part)) {
            filter.categoryBits |= absorbentBodyCategory;
            cloth = true;
        }
        b3Shape_SetFilter(shape,filter,true);
    }
    if (cloth) absorbentItems_.insert(index);
    else absorbentItems_.erase(index);
}
bool GroundItems::absorbLiquid(const PhysicsProp& prop,b3ShapeId shape,std::string_view liquidId) {
    const auto index=bodies_.indexOf(prop);
    if (!index) return false;
    const auto part=bodies_.colliderIndex(*index,shape);
    auto& item=entries_.at(*index).item;
    if (!part || !absorbent(item,*part)) return false;
    return soak(item,*part,"soaked_"+std::string(liquidId));
}

void GroundItems::wetCloth(const WaterWorld& water) {
    for (const auto i : absorbentItems_) {
        auto& item = entries_[i].item;
        const auto& parts = bodies_.colliders(i);
        if (!water.empty()) {
            for (std::size_t j=0; j<parts.size(); ++j) {
                if (!absorbent(item,j)) continue;
                const auto& tags = item.inventory().model.parts[j].tags;
                if (std::find(tags.begin(),tags.end(),"soaked_water")!=tags.end()) continue;
                const auto pose = bodies_.pose(i);
                const auto& part = parts[j];
                const auto center = pose.center + pose.rotation*part.center;
                const auto axes = glm::mat3_cast(pose.rotation*part.rotation);
                // Test individual cloth corners, even on a larger crafted prop.
                for (int k=0; k<8; ++k) {
                    const auto sign = glm::vec3(k&1 ? 1 : -1,k&2 ? 1 : -1,k&4 ? 1 : -1);
                    if (water.immersion(center + axes*(part.halfExtents*sign)) > 0) {
                        soak(item,j,"soaked_water");
                        break;
                    }
                }
            }
        }
        // Also pick up parcel absorption recorded in the previous solve. Only
        // change live colliders outside Box3D's contact event processing.
        if (item.inventory().stackable && item.hasTag("soaked_water") && item.hasTag("absorbent")) {
            const float mass = itemMassKg(item,entries_[i].quantity);
            if (mass != bodies_.mass(i)) {
                bodies_.replaceColliders(i,parts,mass);
                refreshAbsorbentShapes(i);
            }
        }
    }
}
} // namespace viewer
