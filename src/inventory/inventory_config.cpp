#include "inventory_config.hpp"
#include "item_config.hpp"
#include "loadout_keys.hpp"
#include "furniture.hpp"
#include "skills/skills_config.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace viewer {
namespace {
using Path = std::filesystem::path;
[[noreturn]] void invalid(const Path& file, const std::string& reason) {
    throw std::runtime_error(file.string() + ": " + reason);
}
toml::table read(const Path& file) {
    try { return toml::parse_file(file.u8string()); }
    catch (const toml::parse_error& error) { invalid(file, std::string(error.description())); }
}
template<class T>
T required(const toml::table& table, const char* key, const Path& file) {
    auto value = table[key].value<T>();
    if (!value) invalid(file, std::string("missing or invalid ") + key);
    return *value;
}
std::string label(const toml::table& table, const char* key, const Path& file) {
    auto value = required<std::string>(table, key, file);
    if (value.empty()) invalid(file, std::string(key) + " must not be empty");
    return value;
}
int stackQuantity(const toml::table& table, const Item& item, const Path& file, const std::string& field) {
    if (item.inventory().quantityUnit == "count" && !table["quantity"].is_integer())
        invalid(file, field + ".quantity must be an integer");
    const auto amount = table["quantity"].value<double>();
    const auto quantity = amount ? itemQuantityFromDisplay(item.inventory(), *amount) : std::nullopt;
    if (!quantity || *quantity > item.inventory().maxStack)
        invalid(file, field + ".quantity exceeds stack limits or quantity precision");
    return *quantity;
}
} // namespace

std::map<std::string, ItemId> loadoutItemIds(const Path& root) {
    return loadoutKeys(read(root / "inventory.toml"));
}
InventoryContents loadInventoryContents(const Path& root) {
    const auto file = root / "inventory.toml";
    const auto table = read(file);
    const auto* weapons = table["weapons"].as_table();
    if (!weapons) invalid(file, "expected [weapons] ownership table");
    InventoryContents result;
    const auto keys = loadoutKeys(table);
    auto definitions=std::make_shared<std::map<std::string,Item>>();
    // Load file-backed furniture from this inventory's root with the other
    // items below. Only compiled definitions come from the furniture catalog.
    for (const auto kind : furnitureKinds) {
        if (kind == FurnitureKind::WoodenPallet || kind == FurnitureKind::ShippingCrate) continue;
        const auto& item = furnitureItem(kind);
        definitions->emplace(item.prototype(), item);
    }
    const auto itemDirectory=root/"storage/items";
    if (std::filesystem::is_directory(itemDirectory))
        for (const auto& entry:std::filesystem::directory_iterator(itemDirectory)) {
            constexpr std::string_view suffix=".inventory.toml";
            const auto name=entry.path().filename().string();
            if (!entry.is_regular_file() || name.size()<=suffix.size() ||
                name.compare(name.size()-suffix.size(),suffix.size(),suffix)!=0) continue;
            const auto id=name.substr(0,name.size()-suffix.size());
            definitions->emplace(id,loadItem(itemDirectory,id));
        }
    for (const auto& [key, node] : *weapons) {
        const std::string id(key.str());
        if (id.empty() || !std::all_of(id.begin(), id.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        })) invalid(file, "invalid weapon ID " + id);
        const auto weapon = loadoutWeapon(id, node);
        auto found = definitions->find(weapon.prototype);
        if (found == definitions->end())
            found = definitions->emplace(weapon.prototype, loadItem(root / "storage/weapons", weapon.prototype)).first;
        const auto& item = found->second;
        if (item.inventory().type != "weapon" || !item.gameplay().validLoad(weapon.loaded))
            invalid(file, "invalid weapon or loaded round count for " + id);
        const auto keyId = keys.at(id);
        result.owned.emplace(keyId, item.withId(keyId));
    }
    if (table.contains("equipment")) {
        const auto* equipment=table["equipment"].as_table();
        if (!equipment) invalid(file,"equipment must be a table of item instances");
        for (const auto& [key,node] : *equipment) {
            const auto* entry=node.as_table();
            if (!entry) invalid(file,"equipment entries must specify an item");
            auto item=loadItem(root/"storage/items",label(*entry,"item",file));
            if (item.inventory().type!="equipment" && item.inventory().type!="liquid_container")
                invalid(file,"equipment must reference an equipment or liquid container item");
            const std::string id(key.str());
            if (id.empty() || !std::all_of(id.begin(),id.end(),[](char c) {
                return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='_';
            })) invalid(file,"invalid equipment ID "+id);
            const auto keyId = keys.at(id);
            auto instance = item.withId(keyId);
            if (entry->contains("fill_litres")) {
                const auto fill=(*entry)["fill_litres"].value<double>();
                if (!fill) invalid(file,"equipment."+id+".fill_litres must be a number");
                try { instance=instance.withLiquidFill(static_cast<float>(*fill)); }
                catch (const std::invalid_argument&) { invalid(file,"equipment."+id+".fill_litres exceeds its liquid capacity"); }
            }
            if (!result.owned.emplace(keyId,std::move(instance)).second)
                invalid(file,"duplicate owned item ID "+id);
            if (item.inventory().stackable)
                result.quantities.emplace(keyId, stackQuantity(*entry, item, file, "equipment." + id));
            else if (entry->contains("quantity")) invalid(file, "equipment." + id + ".quantity requires a stackable item");
        }
    }
    for (const auto* category : {"ammo", "medical"}) if (table.contains(category)) {
        const auto* stacks = table[category].as_table();
        if (!stacks) invalid(file, std::string(category) + " must be a table of stack IDs");
        for (const auto& [key, node] : *stacks) {
            const std::string id(key.str());
            if (id.empty() || !std::all_of(id.begin(), id.end(), [](char c) {
                    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
                })) invalid(file, "invalid stack ID " + id);
            const auto* stack = node.as_table();
            if (!stack) invalid(file, std::string(category) + "." + id + " must specify item and quantity");
            const auto definitionId = label(*stack, "item", file);
            const auto definition = loadItem(root / "storage" / category, definitionId);
            if (definition.inventory().type != category) invalid(file, std::string(category) + "." + id + " must reference a " + category + " item");
            const int quantity = stackQuantity(*stack, definition, file, std::string(category) + "." + id);
            definitions->emplace(definitionId, definition);
            const auto keyId = keys.at(id);
            auto instance = definition.withId(keyId);
            if (stack->contains("fill_litres")) {
                const auto fill=(*stack)["fill_litres"].value<double>();
                if (!fill) invalid(file,std::string(category)+"."+id+".fill_litres must be a number");
                try { instance=instance.withLiquidFill(static_cast<float>(*fill)); }
                catch (const std::invalid_argument&) { invalid(file,std::string(category)+"."+id+".fill_litres exceeds its liquid capacity"); }
            }
            if (!result.owned.emplace(keyId,std::move(instance)).second)
                invalid(file, "duplicate owned item ID " + id);
            result.quantities.emplace(keyId, quantity);
        }
    }
    if (table.contains("placements")) {
        const auto* placements = table["placements"].as_table();
        if (!placements) invalid(file, "placements must be a table keyed by owned item ID");
        for (const auto& [key, node] : *placements) {
            const std::string id(key.str());
            const auto* placement = node.as_table();
            if (!placement || !keys.count(id))
                invalid(file, "placements." + id + " must describe an owned item");
            ItemPlacement entry;
            entry.storage = label(*placement, "storage", file);
            const auto coordinate = [&](const char* axis) {
                if (!(*placement)[axis].is_integer())
                    invalid(file, "placements." + id + "." + axis + " must be an integer cell coordinate");
                const auto value = required<std::int64_t>(*placement, axis, file);
                if (value < 0 || value > 15)
                    invalid(file, "placements." + id + "." + axis + " must be between 0 and 15 cells");
                return static_cast<int>(value);
            };
            entry.x = coordinate("x");
            entry.y = coordinate("y");
            if (placement->contains("rotation")) {
                if (!(*placement)["rotation"].is_integer())
                    invalid(file, "placements." + id + ".rotation must be an integer angle");
                const auto rotation = required<std::int64_t>(*placement, "rotation", file);
                if (rotation < 0 || rotation > 270 || rotation % 90 != 0)
                    invalid(file, "placements." + id + ".rotation must be 0, 90, 180 or 270");
                entry.rotation = static_cast<int>(rotation);
            }
            result.placements.emplace(keys.at(id), std::move(entry));
        }
    }
    if (table.contains("hotbar")) {
        const auto* hotbar = table["hotbar"].as_table();
        if (!hotbar) invalid(file, "hotbar must be a table of slots 0–9");
        bool loadedSkills = false;
        for (const auto& [key, node] : *hotbar) {
            const auto slot = key.str();
            if (slot.size() != 1 || slot[0] < '0' || slot[0] > '9') invalid(file, "hotbar slots must be 0–9");
            auto& shortcut = result.hotbar[static_cast<std::size_t>(slot[0] - '0')];
            const auto id = node.value<std::string>();
            if (id && id->compare(0, 6, "skill:") == 0) {
                if (!loadedSkills) {
                    for (const auto& skill : loadMeleeSkills(root)) result.skills.emplace(skill.id, skill.name);
                    loadedSkills = true;
                }
                shortcut = Shortcut::forSkill(id->substr(6));
                if (!result.skills.count(shortcut.skill)) invalid(file, "hotbar slot " + std::string(slot) + " references an unknown skill");
            } else if (id && keys.count(*id)) {
                shortcut = keys.at(*id);
            } else invalid(file, "hotbar slot " + std::string(slot) + " must reference an owned item ID or skill:<ID>");
        }
    }
    result.definitions = std::move(definitions);
    return result;
}
PlayerInventory loadPlayerInventory(const Path& root) {
    return PlayerInventory(loadStorageLoadout(root / "storage"), loadInventoryContents(root));
}
} // namespace viewer
