#pragma once

#include "weapon_config.hpp"
#include "item_model.hpp"
#include "spray_can.hpp"
#include "liquid_container.hpp"
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace viewer {
struct ChopGeometry;
struct ItemGrip {
    glm::vec3 position{0}; // Palm heel in model-local metres.
    // Palm-to-model rotation: +Z into the object, +Y toward fingers, +X across the palm.
    glm::quat rotation{1,0,0,0};
};
struct ItemInventoryConfig {
    std::string name, type;
    int width = 0, height = 0; // Grid cells, not world dimensions.
    std::string ammoType{};
    bool stackable = false;
    int maxStack = 1;
    std::string acoustics{}; // Definition ID, retained when stacks receive instance IDs.
    // Quantities and maxStack use integer quanta: counts, or millimetres for "m".
    std::string quantityUnit = "count";
    ItemModelConfig model{};
    // Explicit base melee damage in normalized health units; absent uses impact
    // physics, while an authored zero is a harmless item.
    std::optional<float> meleeDamage{};
    std::optional<LiquidContainerConfig> liquidContainer{};
    // Optional native swing and visual geometry. The original model boxes
    // still determine mass, inertia and thrust contacts.
    std::shared_ptr<const ChopGeometry> chop{};
};

int itemQuantityScale(const ItemInventoryConfig& inventory);
// Convert authored/display units to exact nonnegative quanta; no silent rounding.
std::optional<int> itemQuantityFromDisplay(const ItemInventoryConfig& inventory, double amount);
// Counts have no suffix; metre quantities include " m" and omit trailing zeros.
std::string formatItemQuantity(const ItemInventoryConfig& inventory, int amount);

// Complete string metadata for an instance; geometry and gameplay remain owned
// by the item definition. Part lists follow model.parts order.
struct ItemTagState {
    std::vector<std::string> tags;
    std::vector<std::vector<std::string>> partTags;
};
bool validItemTag(std::string_view tag);
void validateItemTags(const std::vector<std::string>& tags);

// One immutable equippable item definition, with inventory and gameplay
// components. Placement/ammo/cooldown state belongs to their runtime owners.
// IDs identify owned instances; several ammo stacks can share a definition.
class Item {
public:
    Item(std::string id, ItemInventoryConfig inventory, WeaponConfig gameplay, std::vector<std::string> tags);
    const std::string& id() const { return id_; }
    const ItemInventoryConfig& inventory() const { return inventory_; }
    const WeaponConfig& gameplay() const { return gameplay_; }
    const std::vector<std::string>& tags() const { return tags_; }
    bool hasTag(std::string_view tag) const;
    Item withTag(std::string tag) const;
    Item withPartTag(std::size_t part, std::string tag) const;
    ItemTagState tagState() const;
    Item withTagState(const ItemTagState& state) const;
    bool hasRuntimeTagState() const { return runtimeTags_; }
    // Starting definition or source-object provenance. Custom transfers also
    // carry their complete model and optional grips independently of catalog lookup.
    const std::string& prototype() const { return prototype_; }
    Item renamed(const std::string& id) const;
    Item withFootprint(int width,int height) const;
    // A sealed aerosol shares fill transfers but has no open cavity or pour sensor.
    std::uint8_t sprayColor() const { return custom_ ? noSprayColor : sprayColorIndex(prototype_); }
    bool hasLiquidFill() const { return inventory_.liquidContainer || sprayColor()!=noSprayColor; }
    float liquidFillLitres() const { return liquidFillLitres_; }
    Item withLiquidFill(float litres) const;
    // Mark a complete per-instance model; retain footprint, material tags and
    // existing grips. Flattened geometry replaces special canopy deployment.
    Item withModel(ItemModelConfig model) const;
    Item withCrafting(ItemModelConfig model, std::vector<ItemGrip> grips) const;
    bool custom() const { return custom_; }
    const std::vector<ItemGrip>& grips() const { return grips_; }
    bool crafted() const { return !grips_.empty(); }
private:
    std::string id_;
    std::string prototype_;
    ItemInventoryConfig inventory_;
    WeaponConfig gameplay_;
    std::vector<std::string> tags_;
    std::vector<ItemGrip> grips_;
    bool custom_=false;
    float liquidFillLitres_=0;
    bool runtimeTags_=false;
};
bool itemStacksCompatible(const Item& source, const Item& target);
} // namespace viewer
