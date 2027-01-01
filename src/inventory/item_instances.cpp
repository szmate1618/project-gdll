#include "item_instances.hpp"
#include "player_inventory.hpp"
#include "weapons.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <random>
#include <stdexcept>

namespace viewer {
ItemInstances::ItemInstances() {
    // 25 base-36 digits give over 128 bits of randomness. Keep IDs short for
    // ground snapshots and case-insensitive for crafted item filenames.
    constexpr char alphabet[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    std::random_device random;
    std::uniform_int_distribution<int> digit(0, 35);
    for (int i = 0; i < 25; ++i) world_ += alphabet[digit(random)];
}

void ItemInstances::resumeAfter(std::uint64_t serial) {
    lastSerial_ = std::max(lastSerial_, serial);
}

Item ItemInstances::create(const Item& definition) {
    if (lastSerial_ == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Item instance IDs exhausted");
    // Ordered inventory maps break ties between equivalent stacks by ID.
    // Prefix the digit count so a9 sorts before b10 without 20-digit padding.
    const auto serial = std::to_string(++lastSerial_);
    const char length = static_cast<char>('a' + serial.size() - 1);
    return definition.renamed(length + serial + "_" + world_);
}

void ItemInstances::issueLoadout(PlayerInventory& inventory, Weapons& weapons) {
    if (inventory.held() || !inventory.shortcutItems().empty() || weapons.reloading())
        throw std::logic_error("Expected a starting loadout");
    InventoryContents issued;
    issued.definitions = inventory.definitions();
    issued.skills = inventory.skills();
    issued.hotbar = inventory.hotbar();
    std::map<std::string, WeaponItem> magazines;
    const auto slot = weapons.slot();
    const auto loaded = weapons.equipped().loaded;
    auto equipped = weapons.equipped().itemId;
    for (const auto& [key, source] : inventory.items()) {
        auto item = create(source);
        const auto id = item.id();
        issued.placements.emplace(id, inventory.placements().at(key));
        if (source.inventory().stackable || source.inventory().type == "ammo")
            issued.quantities.emplace(id, inventory.quantity(key));
        std::replace(issued.hotbar.begin(), issued.hotbar.end(), key, id);
        if (const auto magazine = weapons.carriedWeapon(key)) magazines.emplace(id, *magazine);
        if (key == equipped) equipped = id;
        if (weapons.craftedItem() && weapons.craftedItem()->id() == key)
            weapons.synchronizeCrafted(&item);
        issued.owned.emplace(id, std::move(item));
    }
    inventory = PlayerInventory(inventory.storage(), std::move(issued));
    weapons.synchronizeOwnership(inventory, slot, loaded, equipped, magazines);
}
} // namespace viewer
