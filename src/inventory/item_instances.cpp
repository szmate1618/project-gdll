#include "item_instances.hpp"
#include "player_inventory.hpp"
#include "weapons.hpp"
#include "application_paths.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <random>
#include <stdexcept>

namespace viewer {
const std::filesystem::path& ItemInstances::craftedDirectory() {
    if (directory_.empty()) {
        // Unsaved worlds have no persistent run ID. Create a private directory
        // only when the player first saves an item.
        const auto root = userDataDirectory() / "crafted_items";
        std::filesystem::create_directories(root);
        std::random_device random;
        do {
            directory_ = root / ("freeplay-" + std::to_string(random()) + "-" + std::to_string(random()));
        } while (!std::filesystem::create_directory(directory_));
    }
    return directory_;
}

void ItemInstances::resumeWorld(const std::filesystem::path& directory, ItemId saved) {
    directory_ = directory;
    resumeAfter(saved);
    // Craft files are published immediately, even before the next checkpoint.
    // After an interruption their names reserve every ID already on disk.
    if (!std::filesystem::exists(directory_)) return;
    for (const auto& file : std::filesystem::directory_iterator(directory_)) {
        if (file.path().extension() == ".toml" && file.is_regular_file())
            resumeAfter(parseItemId(file.path().stem().u8string()));
    }
}

void ItemInstances::resumeAfter(std::uint64_t serial) {
    lastSerial_ = std::max(lastSerial_, serial);
}

Item ItemInstances::create(const Item& definition) {
    if (lastSerial_ == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Item instance IDs exhausted");
    return definition.withId(++lastSerial_);
}

void ItemInstances::issueLoadout(PlayerInventory& inventory, Weapons& weapons) {
    if (inventory.held() || !inventory.shortcutItems().empty() || weapons.reloading())
        throw std::logic_error("Expected a starting loadout");
    InventoryContents issued;
    issued.definitions = inventory.definitions();
    issued.skills = inventory.skills();
    issued.hotbar = inventory.hotbar();
    std::map<ItemId, WeaponItem> magazines;
    const auto slot = weapons.slot();
    const auto loaded = weapons.equipped().loaded;
    const auto initial = weapons.equipped().itemId;
    auto equipped = initial;
    const auto crafted = weapons.craftedItem() ? weapons.craftedItem()->id() : 0;
    for (const auto& [key, source] : inventory.items()) {
        auto item = create(source);
        const auto id = item.id();
        issued.placements.emplace(id, inventory.placements().at(key));
        if (source.inventory().stackable || source.inventory().type == "ammo")
            issued.quantities.emplace(id, inventory.quantity(key));
        for (std::size_t i = 0; i < issued.hotbar.size(); ++i)
            if (inventory.hotbar()[i].item == key) issued.hotbar[i] = id;
        if (const auto magazine = weapons.carriedWeapon(key)) magazines.emplace(id, *magazine);
        if (key == initial) equipped = id;
        if (key == crafted)
            weapons.synchronizeCrafted(&item);
        issued.owned.emplace(id, std::move(item));
    }
    inventory = PlayerInventory(inventory.storage(), std::move(issued));
    weapons.synchronizeOwnership(inventory, slot, loaded, equipped, magazines);
}
} // namespace viewer
