#include "inventory_drag.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
InventoryDrag::InventoryDrag(PlayerInventory& inventory) : inventory_(inventory) {}
InventoryDrag::~InventoryDrag() { cancel(); }
bool InventoryDrag::pickUp(ItemId item) {
    if (inventory_.held_) return false;
    const auto found = inventory_.contents_.placements.find(item);
    if (found == inventory_.contents_.placements.end()) return false;
    originalPlacements_ = inventory_.contents_.placements;
    sourcePlacement_ = found->second;
    sourceAccess_ = inventoryAccess(inventory_.layout_.at(found->second.storage),
        inventoryRectangle(inventory_.contents_.owned.at(item), found->second));
    inventory_.held_ = HeldInventoryItem{item, found->second.rotation};
    inventory_.contents_.placements.erase(found);
    inventory_.rebuild();
    return true;
}
void InventoryDrag::rotate(int quarterTurns) {
    if (originalPlacements_ && inventory_.held_ && !pending_)
        inventory_.held_->rotation = ((inventory_.held_->rotation / 90 + quarterTurns % 4 + 4) % 4) * 90;
}
InventoryDropCheck InventoryDrag::preview(const std::string& storage, int x, int y) const {
    if (!originalPlacements_ || !inventory_.held_ || pending_) return {};
    const auto found = inventory_.layout_.find(storage);
    if (found == inventory_.layout_.end()) return {};
    const auto& source = inventory_.layoutItem(inventory_.held_->item);
    if (!inventoryItemAllowed(found->second.grid, source)) return {};
    const auto rectangle = inventoryRectangle(source, {storage, x, y, inventory_.held_->rotation});
    if (!inventoryRectangleFits(found->second.grid, rectangle)) return {};
    InventoryDropCheck check{InventoryDrop::Free, {}};
    for (const auto& other : found->second.items) {
        if (!inventoryRectanglesOverlap(rectangle, other)) continue;
        if (check.displaced) return {}; // More than one occupied item.
        check = {InventoryDrop::Swap, other.item};
    }
    if (check.result == InventoryDrop::Swap) {
        const auto& target = inventory_.layoutItem(check.displaced);
        if (itemStacksCompatible(source, target)) {
            // A merge returns the source stack to its pickup footprint. In a
            // swap chain that footprint may already hold the preceding item.
            // Quantities can change during reloads, so they must not decide
            // whether the operation moves stack footprints or merges quantities.
            const auto sourceRectangle = inventoryRectangle(source, sourcePlacement_);
            const auto& sourceContainer = inventory_.layout_.at(sourcePlacement_.storage);
            const bool sourceFree = std::none_of(sourceContainer.items.begin(), sourceContainer.items.end(), [&](const auto& other) {
                return inventoryRectanglesOverlap(sourceRectangle, other);
            });
            if (sourceFree) check.result = InventoryDrop::Merge;
        }
    }
    return check;
}
InventoryDropCheck InventoryDrag::drop(const std::string& storage, int x, int y) {
    const auto check = preview(storage, x, y);
    if (check.result == InventoryDrop::Rejected) return check;
    const ItemPlacement destination{storage, x, y, inventory_.held_->rotation};
    const auto& container = inventory_.layout_.at(storage);
    const auto rectangle = inventoryRectangle(inventory_.layoutItem(inventory_.held_->item), destination);
    const auto access = inventoryAccess(container, rectangle, check.displaced);
    const bool unchanged = check.result == InventoryDrop::Free && storage == sourcePlacement_.storage &&
        x == sourcePlacement_.x && y == sourcePlacement_.y && destination.rotation == sourcePlacement_.rotation;
    const double duration = unchanged ? 0 : inventoryTransferSeconds(&inventory_.layout_.at(sourcePlacement_.storage).grid,
        sourceAccess_.scores, &container.grid, access.scores);
    pending_ = PendingInventoryPlacement{inventory_.held_->item, destination, check,
        duration, 0, sourceAccess_, access};
    if (pending_->durationSeconds == 0) completePlacement();
    return check;
}
bool InventoryDrag::advance(double seconds) {
    if (!pending_ || !std::isfinite(seconds) || seconds < 0) return false;
    if (seconds < pending_->durationSeconds - pending_->elapsedSeconds) {
        pending_->elapsedSeconds += seconds;
        return false;
    }
    completePlacement();
    return true;
}
void InventoryDrag::completePlacement() {
    const auto placement = *pending_;
    pending_.reset();
    const auto& check = placement.result;
    const auto placed = *inventory_.held_;
    if (check.result == InventoryDrop::Merge) {
        const auto& target = inventory_.contents_.owned.at(check.displaced);
        const int transfer = std::min(inventory_.quantity(placed.item),
            target.inventory().maxStack - inventory_.quantity(check.displaced));
        inventory_.consume(placed.item, transfer);
        inventory_.setQuantity(check.displaced, inventory_.quantity(check.displaced) + transfer);
        inventory_.contents_.placements[placed.item] = sourcePlacement_;
        finish(false);
        return;
    }
    if (check.result == InventoryDrop::Swap) {
        const auto displaced = inventory_.contents_.placements.at(check.displaced);
        const auto rotation = displaced.rotation;
        sourcePlacement_ = displaced;
        // Snapshot the outgoing footprint before publishing the incoming item.
        // Automatic pickup is free now; its source access is paid on the next drop.
        sourceAccess_ = inventoryAccess(inventory_.layout_.at(sourcePlacement_.storage),
            inventoryRectangle(inventory_.layoutItem(check.displaced), displaced), placed.item);
        inventory_.contents_.placements.erase(check.displaced);
        inventory_.held_ = HeldInventoryItem{check.displaced, rotation};
    }
    inventory_.contents_.placements[placed.item] = placement.destination;
    if (check.result == InventoryDrop::Swap) inventory_.rebuild();
    else finish(false);
}
void InventoryDrag::finish(bool restoreOriginal) {
    // A consumed supply can leave a ready-access vacancy where it actually
    // started. Moving the empty frame cannot create a new supply slot.
    for (const auto& [id, item] : inventory_.placeholders_) {
        inventory_.rememberUse(item, originalPlacements_->at(id));
        originalPlacements_->erase(id);
        inventory_.contents_.placements.erase(id);
    }
    inventory_.placeholders_.clear();
    if (restoreOriginal) inventory_.contents_.placements = std::move(*originalPlacements_);
    pending_.reset();
    sourceAccess_ = {};
    sourcePlacement_ = {};
    originalPlacements_.reset();
    inventory_.held_.reset();
    inventory_.rebuild();
}
void InventoryDrag::cancel() {
    if (originalPlacements_) finish(true);
}
bool InventoryDrag::canRelease() const {
    // HandInventory also tests a release on a copy of the held inventory.
    // Only the original drag can resolve a chain containing placeholders.
    return held() && !pending_ && inventory_.owns(held()->item) &&
        (originalPlacements_ || inventory_.placeholders_.empty());
}
bool InventoryDrag::release(bool thrown) {
    if (!canRelease()) return false;
    const auto id = inventory_.held_->item;
    if (thrown) inventory_.rememberUse(inventory_.contents_.owned.at(id), sourcePlacement_);
    if (std::find(inventory_.hotbar().begin(), inventory_.hotbar().end(), id) != inventory_.hotbar().end())
        inventory_.contents_.shortcutItems.insert_or_assign(id, inventory_.contents_.owned.at(id));
    inventory_.contents_.owned.erase(id);
    inventory_.contents_.quantities.erase(id);
    finish(false);
    return true;
}
bool InventoryDrag::canAssignShortcut() const {
    if (!originalPlacements_ || !canRelease() || inventory_.placements().size() + 1 != originalPlacements_->size()) return false;
    for (const auto& [id, placement] : inventory_.placements()) {
        const auto found = originalPlacements_->find(id);
        if (found == originalPlacements_->end()) return false;
        const auto& original = found->second;
        if (placement.storage != original.storage || placement.x != original.x || placement.y != original.y || placement.rotation != original.rotation) return false;
    }
    return originalPlacements_->count(held()->item) != 0;
}
} // namespace viewer
