#pragma once

#include <cstdint>
#include <string>

namespace viewer {
class Item;
class PlayerInventory;
class Weapons;

// One issuer per authoritative world. The serial orders creation across players
// and ground spawns. A fresh namespace also separates servers and saved crafts
// made after the last checkpoint. Copies, transfers and restores never issue IDs.
class ItemInstances {
public:
    ItemInstances();
    ItemInstances(const ItemInstances&) = delete;
    ItemInstances& operator=(const ItemInstances&) = delete;
    Item create(const Item& definition);
    // Replace a fresh copy of the configured loadout, including every reference
    // to the template keys in storage, shortcuts and weapon state.
    void issueLoadout(PlayerInventory& inventory, Weapons& weapons);
    std::uint64_t lastSerial() const { return lastSerial_; }
    void resumeAfter(std::uint64_t serial);
private:
    std::uint64_t lastSerial_ = 0;
    std::string world_;
};
} // namespace viewer
