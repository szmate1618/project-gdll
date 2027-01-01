#include "ground_item_state.hpp"
#include "ground_items.hpp"
#include "canopy.hpp"
#include "inventory/item_mass.hpp"
#include <cmath>
#include <stdexcept>

namespace viewer {
Item restoreItemDefinition(const PlayerInventory& catalog,ItemId id,const std::string& prototype,
    const std::optional<CraftedItemData>& crafted) {
    if (crafted) {
        if (crafted->id!=id || crafted->prototype!=prototype) throw std::runtime_error("Custom item identity disagrees with transfer");
        return restoreCraftedItem(*crafted);
    }
    const auto* definition=catalog.definition(prototype);
    if (!definition) throw std::runtime_error("Unknown item prototype");
    return definition->withId(id);
}

GroundItemState captureGroundItem(const GroundItemPose& pose) {
    const auto& entry = pose.entry;
    GroundItemState state{entry.id, entry.item.id(), entry.item.prototype(), static_cast<std::uint32_t>(entry.quantity),
        entry.weapon ? static_cast<std::uint32_t>(entry.weapon->loaded) : 0,
        entry.weapon ? static_cast<float>(entry.weapon->readyAt) : 0,
        entry.weapon ? static_cast<std::uint8_t>(entry.weapon->slot) : std::uint8_t(255),
        pose.body.center, pose.body.halfExtents, pose.body.rotation};
    state.sourceStack=entry.sourceStack;
    if (entry.item.custom()) state.crafted=captureCraftedItem(entry.item);
    if (entry.item.hasLiquidFill()) state.liquidFillLitres=entry.item.liquidFillLitres();
    if (entry.item.hasRuntimeTagState()) state.tagState=entry.item.tagState();
    for (const auto& panel : pose.panels) state.panels.push_back({panel.center,panel.rotation});
    return state;
}

GroundItemPose restoreGroundItem(const PlayerInventory& catalog, const GroundItemState& entry) {
    auto item=restoreItemDefinition(catalog,entry.item,entry.prototype,entry.crafted);
    if (entry.liquidFillLitres.has_value()!=item.hasLiquidFill())
        throw std::runtime_error("Liquid fill disagrees with ground item type");
    if (entry.liquidFillLitres) item=item.withLiquidFill(*entry.liquidFillLitres);
    if (entry.tagState) item=item.withTagState(*entry.tagState);
    if (entry.sourceStack && (!item.inventory().stackable || entry.quantity!=1 || entry.sourceStack==entry.item))
        throw std::runtime_error("Invalid source stack for a split ground item");
    if (entry.quantity > static_cast<std::uint32_t>(item.inventory().maxStack) ||
        (item.inventory().stackable && entry.quantity==0) ||
        (entry.slot == 255) != (item.inventory().type!="weapon") ||
        (item.hasTag("canopy") ? entry.panels.size()!=Canopy::panelCount : !entry.panels.empty()) ||
        (entry.crafted && entry.quantity!=0) ||
        (entry.slot != 255 && (entry.slot>=weaponIds.size() || item.prototype() != weaponIds.at(entry.slot) ||
            entry.quantity || !item.gameplay().validLoad(static_cast<int>(entry.loaded)))))
        throw std::runtime_error("Invalid ground item definition");
    std::optional<WeaponItem> weapon;
    if (entry.slot != 255) weapon = WeaponItem{entry.slot, static_cast<int>(entry.loaded), entry.readyAt};
    GroundItemPose pose{{entry.id, item, static_cast<int>(entry.quantity), weapon, entry.sourceStack},
        {0, entry.center, entry.halfExtents, entry.rotation}};
    for (std::size_t p=0; p<entry.panels.size(); ++p)
        pose.panels.push_back({p,entry.panels[p].center,{.25f,Canopy::thickness*.5f,.25f},entry.panels[p].rotation});
    if (!entry.panels.empty() && (glm::distance(entry.panels[Canopy::rootPanel].center,entry.center)>.001f ||
        std::abs(glm::dot(entry.panels[Canopy::rootPanel].rotation,entry.rotation))<.99999f))
        throw std::runtime_error("Canopy root disagrees with its panel snapshot");
    if (itemMassKg(item,pose.entry.quantity)<=0)
        throw std::runtime_error("Cannot restore an empty ground item stack");
    return pose;
}
} // namespace viewer
