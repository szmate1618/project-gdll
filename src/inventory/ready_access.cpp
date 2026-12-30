#include "player_inventory.hpp"

#include <algorithm>
#include <stdexcept>

namespace viewer {
namespace {
bool occupied(const InventoryLayout& layout, const ReadyAccessSlot& slot) {
    const auto& items = layout.at(slot.placement.storage).items;
    const auto rect = slot.rectangle();
    return std::any_of(items.begin(), items.end(), [&](const auto& other) {
        return inventoryRectanglesOverlap(rect, other);
    });
}
bool matches(const ReadyAccessSlot& slot, const Item& item, const InventoryItemRectangle& rect) {
    // Two stones may differ in size. Keep the original anchor and never
    // borrow cells from a neighbouring reservation.
    return rect.x == slot.placement.x && rect.y == slot.placement.y &&
        rect.width <= slot.width && rect.height <= slot.height &&
        (!item.inventory().liquidContainer || item.liquidFillLitres() > 0) &&
        readyAccessAffinity(item) == slot.affinity;
}
}

bool readyAccessStorage(std::string_view storage) {
    return storage.substr(0, 5) == "body/";
}

std::string readyAccessAffinity(const Item& item) {
    if (item.inventory().type == "ammo") return "ammo/" + item.inventory().ammoType;
    if (item.gameplay().grenade) return "weapon/" + item.gameplay().ammoType;
    if (!item.hasTag("replenishable")) return {};
    // World stones have individual generated IDs and meshes.
    if (item.hasTag("stone")) return "item/stone";
    return "item/" + item.prototype();
}

void PlayerInventory::rememberUse(const Item& item, const ItemPlacement& placement) {
    if (!readyAccessStorage(placement.storage)) return;
    const auto key = readyAccessAffinity(item);
    if (key.empty()) return;
    const auto rect = inventoryRectangle(item, placement);
    contents_.vacantSlots.push_back({placement, rect.width, rect.height, key});
}

void PlayerInventory::validateVacancies() const {
    const auto& slots = contents_.vacantSlots;
    for (auto it = slots.begin(); it != slots.end(); ++it) {
        const auto& p = it->placement;
        const auto grid = layout_.find(p.storage);
        const auto rect = it->rectangle();
        if (!readyAccessStorage(p.storage) || grid == layout_.end() ||
            p.rotation < 0 || p.rotation > 270 || p.rotation % 90 || it->affinity.empty() ||
            !inventoryRectangleFits(grid->second.grid, rect) || occupied(layout_, *it) ||
            std::any_of(slots.begin(), it, [&](const auto& other) {
                return other.placement.storage == p.storage && inventoryRectanglesOverlap(rect, other.rectangle());
            })) throw std::invalid_argument("Invalid ready-access reservation");
    }
}

void PlayerInventory::forgetOccupiedSlots() {
    auto& slots = contents_.vacantSlots;
    slots.erase(std::remove_if(slots.begin(), slots.end(), [&](const auto& slot) {
        return occupied(layout_, slot);
    }), slots.end());
}

bool PlayerInventory::allowsPickup(const std::string& storage, const InventoryItemRectangle& rect, const Item& item) const {
    for (const auto& slot : vacantSlots()) {
        if (slot.placement.storage == storage && inventoryRectanglesOverlap(rect, slot.rectangle()) &&
            !matches(slot, item, rect)) return false;
    }
    return true;
}

void PlayerInventory::replenishReadyAccess() {
    if (held_ || !storage_.backpack) return;
    // Replace a consumed or thrown instance intact, including liquid fill and custom
    // geometry. Fill small reservations first so a small stone doesn't take
    // the only slot that can hold a larger one.
    auto& slots = contents_.vacantSlots;
    std::stable_sort(slots.begin(), slots.end(), [](const auto& a, const auto& b) {
        return a.width * a.height < b.width * b.height;
    });
    bool moved = false;
    for (const auto& slot : slots) {
        const auto& grid = layout_.at(slot.placement.storage).grid;
        for (auto& [id, from] : contents_.placements) {
            if (readyAccessStorage(from.storage)) continue;
            const auto& item = *find(id);
            if (!inventoryItemAllowed(grid, item) ||
                ((item.inventory().stackable || item.inventory().type == "ammo") && !quantity(id))) continue;
            auto destination = slot.placement;
            if (!matches(slot, item, inventoryRectangle(item, destination))) {
                destination.rotation = (destination.rotation + 90) % 360;
                if (!matches(slot, item, inventoryRectangle(item, destination))) continue;
            }
            from = destination;
            moved = true;
            break;
        }
    }
    if (moved) rebuild();

    // Counted stacks retain their footprint even at zero. Move only the
    // missing units, drawing from as many backpack compartments as needed.
    for (const auto& [id, placement] : placements()) {
        if (!readyAccessStorage(placement.storage)) continue;
        const auto& target = *find(id);
        if (!target.inventory().stackable || readyAccessAffinity(target).empty()) continue;
        for (const auto& [source, from] : placements()) {
            const int missing = target.inventory().maxStack - quantity(id);
            if (!missing) break;
            if (readyAccessStorage(from.storage) || !itemStacksCompatible(*find(source), target)) continue;
            const int units = std::min(missing, quantity(source));
            contents_.quantities.at(source) -= units;
            contents_.quantities.at(id) += units;
        }
    }
}
} // namespace viewer
