#include "ground_items.hpp"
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
}
void GroundItems::refreshAbsorbentShapes(std::size_t index) {
    const auto& item=entries_.at(index).item;
    for (std::size_t part=0;part<bodies_.colliders(index).size();++part) {
        const auto shape=bodies_.colliderShape(index,part);
        auto filter=b3Shape_GetFilter(shape);
        filter.categoryBits&=~absorbentBodyCategory;
        if (absorbent(item,part)) filter.categoryBits|=absorbentBodyCategory;
        b3Shape_SetFilter(shape,filter,true);
    }
}
bool GroundItems::absorbLiquid(const PhysicsProp& prop,b3ShapeId shape,std::string_view liquidId) {
    const auto index=bodies_.indexOf(prop);
    if (!index) return false;
    const auto part=bodies_.colliderIndex(*index,shape);
    auto& item=entries_.at(*index).item;
    if (!part || !absorbent(item,*part)) return false;
    const auto tag="soaked_"+std::string(liquidId);
    try { item=item.withPartTag(*part,tag).withTag(tag); }
    catch (const std::invalid_argument&) { return false; }
    return true;
}
} // namespace viewer
