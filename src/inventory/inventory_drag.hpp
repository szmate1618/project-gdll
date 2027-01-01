#pragma once

#include "inventory_placement.hpp"
#include "inventory_access.hpp"
#include "player_inventory.hpp"
#include <optional>

namespace viewer {
enum class InventoryDrop { Rejected, Free, Swap, Merge };
struct InventoryDropCheck {
    InventoryDrop result = InventoryDrop::Rejected;
    ItemId displaced = 0;
};
struct PendingInventoryPlacement {
    ItemId item = 0;
    ItemPlacement destination;
    InventoryDropCheck result;
    double durationSeconds = 0, elapsedSeconds = 0;
    InventoryAccess sourceAccess, destinationAccess;
    double progress() const { return durationSeconds > 0 ? elapsedSeconds / durationSeconds : 1; }
};
// Borrows the player inventory, which must outlive this controller. An unfinished swap chain is a reversible transaction.
class InventoryDrag {
public:
    explicit InventoryDrag(PlayerInventory& inventory);
    ~InventoryDrag();
    InventoryDrag(const InventoryDrag&) = delete;
    InventoryDrag& operator=(const InventoryDrag&) = delete;
    const std::optional<HeldInventoryItem>& held() const { return inventory_.held(); }
    const InventoryLayout& layout() const { return inventory_.layout(); }
    const auto& pending() const { return pending_; }
    bool pickUp(ItemId item);
    void rotate(int quarterTurns);
    InventoryDropCheck preview(const std::string& storage, int x, int y) const;
    InventoryDropCheck drop(const std::string& storage, int x, int y);
    // Advance a pending placement with simulation/session time. Returns true
    // when the placement completes. Pickup and cancellation require no time.
    bool advance(double seconds);
    void cancel();
    // Commit the swap chain and relinquish the held item to the world.
    bool canRelease() const;
    bool release(bool thrown = false);
    // Assignment may restore a simple pickup, never roll back a completed swap.
    bool canAssignShortcut() const;
private:
    void completePlacement();
    void finish(bool restoreOriginal);
    PlayerInventory& inventory_;
    std::optional<std::map<ItemId, ItemPlacement>> originalPlacements_;
    std::optional<PendingInventoryPlacement> pending_;
    InventoryAccess sourceAccess_;
    ItemPlacement sourcePlacement_; // Position and orientation of the current pickup.
};
} // namespace viewer
