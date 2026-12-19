#include "inventory_state.hpp"
#include "inventory/inventory_config.hpp"
#include "furniture.hpp"
#include "item_model_geometry.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    try {
        const auto catalog = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
        constexpr auto kinds = viewer::furnitureKinds;
        constexpr std::size_t houses = 512/kinds.size();
        const auto storage = std::filesystem::path(VIEWER_ITEM_ROOT)/"storage";
        viewer::GroundItems authority(std::make_shared<viewer::PhysicsWorld>(storage));
        viewer::GroundItems replica(std::make_shared<viewer::PhysicsWorld>(storage), true);
        // A nearly full interest set must leave most packet space for actors.
        for (std::size_t house = 0; house < houses; ++house) for (const auto kind : kinds) {
            const auto& definition = viewer::furnitureItem(kind);
            require(catalog.definition(definition.id()) && !catalog.owns(definition.id()),
                "Furniture must resolve without granting it in the starting inventory");
            const auto bounds = viewer::itemModelBounds(definition.inventory().model);
            auto item = definition.renamed(definition.id() + "_" + std::to_string(house));
            if (house == 0 && (kind == viewer::FurnitureKind::WallClock || kind == viewer::FurnitureKind::Radiator))
                item = item.withTag("wall_mounted");
            authority.add(item, 0, {}, glm::vec3(house*2.f, 0, 0) +
                (bounds.minimum+bounds.maximum)*.5f, {},
                glm::angleAxis(glm::radians(31.f), glm::vec3(0,1,0)));
        }
        multiplayer::Snapshot snapshot;
        snapshot.groundItems = multiplayer::captureGround(authority, {});
        require(snapshot.groundItems.size() == houses*kinds.size(), "Nearby furniture must be replicated");
        for (const auto& item : snapshot.groundItems)
            require(!item.crafted && item.quantity == 0, "Native furniture must replicate by prototype ID");
        const auto bytes = multiplayer::encode(snapshot);
        require(bytes.size() < multiplayer::maxMessageBytes/4, "Furniture must leave snapshot room for players and enemies");
        const auto decoded = std::get<multiplayer::Snapshot>(multiplayer::decode(bytes.data(), bytes.size()));
        multiplayer::applyGround(replica, catalog, decoded.groundItems);
        const auto source = authority.poses(), restored = replica.poses();
        require(restored.size() == source.size(), "Furniture replication lost bodies");
        for (std::size_t i = 0; i < source.size(); ++i) {
            const auto& expected = source[i];
            const auto& actual = restored[i];
            require(actual.entry.item.inventory().acoustics == expected.entry.item.prototype(),
                "Replicated furniture must retain its prototype's acoustic profile");
            require(actual.entry.item.id() == expected.entry.item.id() &&
                    actual.entry.item.prototype() == expected.entry.item.prototype() &&
                    actual.entry.item.hasTag("wall_mounted") == expected.entry.item.hasTag("wall_mounted") &&
                    viewer::itemModelGeometryKey(actual.entry.item.inventory().model) ==
                        viewer::itemModelGeometryKey(expected.entry.item.inventory().model),
                "Furniture colors, parts and instance identity must survive replication");
            require(glm::distance(actual.body.center, expected.body.center) < .001f &&
                    std::abs(replica.prop(actual.entry.id)->mass() - authority.prop(expected.entry.id)->mass()) < .001f,
                "Replicas must retain furniture pose and compound mass");
        }
        viewer::InventoryContents empty;
        empty.definitions = catalog.definitions();
        viewer::PlayerInventory carried(catalog.storage(), empty);
        viewer::Weapons weapons(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/weapons",
            std::filesystem::path(VIEWER_ITEM_ROOT)/"inventory.toml", true);
        const auto backpack = viewer::backpackStorageReference(catalog.storage().backpack->id);
        require(!authority.take(source[0].entry.id, carried, weapons, {backpack,0,0,90}, source[0].body.center),
            "Heavy furniture must be dragged rather than stored in a backpack");
        require(authority.take(source[2].entry.id, carried, weapons, {backpack,0,0,0}, source[2].body.center) &&
                authority.take(source[kinds.size()+2].entry.id, carried, weapons, {backpack,3,0,0}, source[kinds.size()+2].body.center),
            "Distinct lightweight chairs must keep independent inventory ownership");
        std::cout << "Furniture replication passed: " << restored.size() << " bodies in " << bytes.size() << " bytes\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
