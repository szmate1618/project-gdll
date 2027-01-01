#pragma once

#include "item_id.hpp"
#include <filesystem>

namespace viewer {
class Item;
class PlayerInventory;
class Weapons;

// One sequence per world, shared by every player, spawn and craft.
// Transfers and restores keep the original ID.
class ItemInstances {
public:
    ItemInstances() = default;
    ItemInstances(const ItemInstances&) = delete;
    ItemInstances& operator=(const ItemInstances&) = delete;
    void resumeWorld(const std::filesystem::path& directory, ItemId saved);
    const std::filesystem::path& craftedDirectory();
    Item create(const Item& definition);
    // Replace a fresh copy of the configured loadout, including every reference
    // to the template keys in storage, shortcuts and weapon state.
    void issueLoadout(PlayerInventory& inventory, Weapons& weapons);
    std::uint64_t lastSerial() const { return lastSerial_; }
    void resumeAfter(std::uint64_t serial);
private:
    std::uint64_t lastSerial_ = 0;
    std::filesystem::path directory_;
};
} // namespace viewer
