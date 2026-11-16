#include "ground_items.hpp"
#include "physics_mount.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <utility>

namespace viewer {
Item GroundItems::withoutWallMount(const Item& item) {
    if (!item.hasTag("wall_mounted")) return item;
    auto tags = item.tagState();
    tags.tags.erase(std::remove(tags.tags.begin(), tags.tags.end(), "wall_mounted"), tags.tags.end());
    return item.withTagState(tags);
}
void GroundItems::refreshMount(std::size_t index) {
    const auto& entry = entries_.at(index);
    mounts_.erase(entry.id);
    // Replicas receive the authoritative pose and never solve local physics.
    if (!replica_ && entry.item.hasTag("wall_mounted"))
        mounts_.emplace(entry.id, std::make_unique<PhysicsMount>(bodies_.physicsWorld(), bodies_.prop(index).body()));
}
void GroundItems::releaseMount(b3BodyId body) {
    for (std::size_t index = 0; index < entries_.size(); ++index) {
        auto& entry = entries_[index];
        if (!mounts_.count(entry.id) || !B3_ID_EQUALS(bodies_.prop(index).body(), body)) continue;
        auto detached = withoutWallMount(entry.item);
        mounts_.erase(entry.id);
        entry.item = std::move(detached);
        return;
    }
}
}
