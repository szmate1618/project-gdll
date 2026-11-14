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
struct InventoryContents {
    std::map<std::string, Item> owned;
    std::map<std::string, ItemPlacement> placements;
    std::array<std::string, 10> hotbar; // Carried/remembered item IDs or skill:<registered ID>.
    std::map<std::string, std::string> skills; // Registered action labels; no storage or combat state.
    std::map<std::string, int> quantities; // Stack ID -> item quanta (counts or millimetres); empty stacks remain placed.
    std::shared_ptr<const std::map<std::string, Item>> definitions{}; // Read-only native world-item prototypes.
    std::map<std::string, Item> shortcutItems; // Assigned world items; metadata only, never carried ownership.
    std::map<std::string, std::uint64_t> shortcutGround; // Remember the specific world body across native same-ID loadouts.
};
struct HeldInventoryItem {
    std::string item;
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
    bool owns(const std::string& id) const;
    const Item* find(const std::string& id) const;
    const Item* definition(const std::string& prototype) const;
    const auto& definitions() const { return contents_.definitions; }
    int quantity(const std::string& id) const; // Raw item quanta; use formatItemQuantity for display.
    bool setQuantity(const std::string& id, int amount);
    bool setLiquidFill(const std::string& id, float litres);
    bool setItemTags(const Item& source); // Instance tags only; valid while held as well as stored.
    bool consume(const std::string& id, int amount);
    int ammoCount(std::string_view ammoType) const;
    // All owned equippable items, including a dragged item, stack quantities and liquids.
    float carriedMassKg() const;
    // Apply a complete authoritative layout between local drag transactions.
    // Invalid snapshots leave both placement and quantity state untouched.
    bool synchronizePlacements(const std::map<std::string, ItemPlacement>& placements);
    bool synchronizeContents(InventoryContents contents);
    bool insert(const Item& item, int quantity, const ItemPlacement& placement);
    bool hasTag(std::string_view tag) const;
    bool hasType(std::string_view type) const;
    std::optional<InventoryLocation> locationOf(const std::string& id) const;
    std::vector<InventoryMatch> findByTag(std::string_view tag) const;
    std::vector<InventoryMatch> findByType(std::string_view type) const;
    std::vector<InventoryMatch> itemsIn(const std::string& storage) const;
    const auto& items() const { return contents_.owned; }
    const auto& placements() const { return contents_.placements; }
    const auto& hotbar() const { return contents_.hotbar; }
    const auto& shortcutItems() const { return contents_.shortcutItems; }
    std::uint64_t shortcutGround(const std::string& id) const;
    void rememberGroundShortcut(const std::string& id, std::uint64_t ground);
    const Item* shortcutItem(const std::string& id) const;
    bool assignShortcut(int slot, const std::string& reference); // Empty clears; instant, idle inventory only.
    bool swapShortcuts(int source, int destination);
    const auto& skills() const { return contents_.skills; }
    const StorageLoadout& storage() const { return storage_; }
    const InventoryLayout& layout() const { return layout_; }
    const auto& held() const { return held_; }
private:
    friend class InventoryDrag;
    void rebuild();
    StorageLoadout storage_;
    InventoryContents contents_;
    InventoryLayout layout_;
    std::optional<HeldInventoryItem> held_;
};
} // namespace viewer
