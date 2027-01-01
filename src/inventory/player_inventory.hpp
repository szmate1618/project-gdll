#pragma once

#include "item.hpp"
#include "inventory_placement.hpp"
#include <array>
#include <optional>
#include <memory>

namespace viewer {
struct ItemPlacement {
    std::string storage; // Equipped compartment reference.
    int x = 0, y = 0; // Cells from top left.
    int rotation = 0; // Clockwise degrees: 0, 90, 180 or 270.
};
// An occupied footprint already identifies its supply. Only a position left
// vacant by use (e.g. a thrown stone) needs separate, invisible state.
struct ReadyAccessSlot {
    ItemPlacement placement;
    int width = 0, height = 0; // Occupied cells after rotation.
    std::string affinity;
    InventoryItemRectangle rectangle() const { return {0, placement.x, placement.y, width, height}; }
};
bool readyAccessStorage(std::string_view storage);
std::string readyAccessAffinity(const Item& item);
struct InventoryContents {
    std::map<ItemId, Item> owned;
    std::map<ItemId, ItemPlacement> placements;
    std::array<Shortcut, 10> hotbar{};
    std::map<std::string, std::string> skills; // Registered action labels; no storage or combat state.
    std::map<ItemId, int> quantities; // Stack ID -> item quanta (counts or millimetres); empty stacks remain placed.
    std::shared_ptr<const std::map<std::string, Item>> definitions{}; // Read-only native world-item prototypes.
    std::map<ItemId, Item> shortcutItems; // Ground or hand-only items. Metadata only, never carried ownership.
    std::map<ItemId, std::uint64_t> shortcutGround; // Body for this drop, independent of the item ID.
    std::vector<ReadyAccessSlot> vacantSlots{};
};
struct HeldInventoryItem {
    ItemId item = 0;
    int rotation = 0;
};
enum class InventoryLocationKind { Storage, Hand };
struct InventoryLocation {
    InventoryLocationKind kind;
    std::optional<ItemPlacement> placement; // Present only for Storage.
};
struct InventoryMatch {
    const Item* item; // Borrowed; valid while this player inventory lives.
    InventoryLocation location;
};

// Owns the player's storage and item locations independently of the GUI.
// Quantity changes are bounded by stack definitions. InventoryDrag owns local
// placement transactions; complete authoritative layouts synchronize when idle.
class PlayerInventory {
public:
    PlayerInventory(StorageLoadout storage, InventoryContents contents);
    bool owns(ItemId id) const;
    const Item* find(ItemId id) const;
    const Item* definition(const std::string& prototype) const;
    const auto& definitions() const { return contents_.definitions; }
    int quantity(ItemId id) const; // Raw item quanta; use formatItemQuantity for display.
    bool setQuantity(ItemId id, int amount);
    bool setLiquidFill(ItemId id, float litres);
    bool setItemTags(const Item& source); // Instance tags only; valid while held as well as stored.
    bool consume(ItemId id, int amount);
    bool consumeGrenade(ItemId id, ItemId replacement = {});
    int ammoCount(std::string_view ammoType) const;
    // All owned equippable items, including a dragged item, stack quantities and liquids.
    float carriedMassKg() const;
    // Apply a complete authoritative layout between local drag transactions.
    // Invalid snapshots leave both placement and quantity state untouched.
    bool synchronizePlacements(const std::map<ItemId, ItemPlacement>& placements);
    bool synchronizeContents(InventoryContents contents);
    bool insert(const Item& item, int quantity, const ItemPlacement& placement);
    const auto& vacantSlots() const { return contents_.vacantSlots; }
    bool allowsPickup(const std::string& storage, const InventoryItemRectangle& rect, const Item& item) const;
    void replenishReadyAccess();
    bool hasTag(std::string_view tag) const;
    bool hasType(std::string_view type) const;
    std::optional<InventoryLocation> locationOf(ItemId id) const;
    std::vector<InventoryMatch> findByTag(std::string_view tag) const;
    std::vector<InventoryMatch> findByType(std::string_view type) const;
    std::vector<InventoryMatch> itemsIn(const std::string& storage) const;
    const auto& items() const { return contents_.owned; }
    // During a move, placements and the cursor can also refer to consumed
    // items. Their definitions are for footprint and storage rules only.
    const auto& placeholders() const { return placeholders_; }
    const Item& layoutItem(ItemId id) const;
    const auto& placements() const { return contents_.placements; }
    const auto& hotbar() const { return contents_.hotbar; }
    const auto& shortcutItems() const { return contents_.shortcutItems; }
    std::uint64_t shortcutGround(ItemId id) const;
    void rememberGroundShortcut(ItemId id, std::uint64_t ground);
    const Item* shortcutItem(ItemId id) const;
    // Called after acquisition. A gripped item can be held by Weapons alone
    // when it doesn't fit storage. Its shortcut must still identify that copy.
    void assignPickupShortcut(const Item& item);
    bool assignShortcut(int slot, const Shortcut& reference); // Empty clears; instant, idle inventory only.
    bool swapShortcuts(int source, int destination);
    const auto& skills() const { return contents_.skills; }
    const StorageLoadout& storage() const { return storage_; }
    const InventoryLayout& layout() const { return layout_; }
    const auto& held() const { return held_; }
private:
    void removeConsumedItem(ItemId id, ItemId replacement = {});
    friend class InventoryDrag;
    bool validShortcut(const Shortcut& reference) const;
    void rebuild();
    void rememberUse(const Item& item, const ItemPlacement& placement);
    void validateVacancies() const;
    void forgetOccupiedSlots();
    StorageLoadout storage_;
    InventoryContents contents_;
    InventoryLayout layout_;
    std::optional<HeldInventoryItem> held_;
    std::map<ItemId, Item> placeholders_;
};
} // namespace viewer
