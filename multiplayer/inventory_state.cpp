#include "inventory_state.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <set>
#include <utility>

namespace multiplayer {
namespace {
bool sameRotation(glm::quat a,glm::quat b) {
    a=glm::normalize(a); b=glm::normalize(b);
    // q and -q describe the same frame; restoration may renormalize by an ULP.
    return glm::length(a-b)<1e-6f || glm::length(a+b)<1e-6f;
}
bool sameCrafting(const viewer::Item& item,const viewer::CraftedItemData& data) {
    if (!item.custom()) return false;
    const auto a=viewer::captureCraftedItem(item);
    if (a.id!=data.id || a.prototype!=data.prototype || a.name!=data.name || a.acoustics!=data.acoustics ||
        a.width!=data.width || a.height!=data.height || a.tags!=data.tags || a.meleeDamage!=data.meleeDamage || a.model.massKg!=data.model.massKg ||
        a.model.parts.size()!=data.model.parts.size() || a.model.mesh.size()!=data.model.mesh.size() || a.grips.size()!=data.grips.size()) return false;
    for (std::size_t i=0;i<a.model.parts.size();++i) {
        const auto& p=a.model.parts[i]; const auto& q=data.model.parts[i];
        if (p.name!=q.name || p.material!=q.material || p.shape!=q.shape || p.center!=q.center || p.size!=q.size ||
            p.color!=q.color || p.topSize!=q.topSize || p.massKg!=q.massKg || p.tags!=q.tags ||
            p.bladeEdges!=q.bladeEdges || p.thrustPoint!=q.thrustPoint || !sameRotation(p.rotation,q.rotation)) return false;
    }
    for (std::size_t i=0;i<a.grips.size();++i)
        if (a.grips[i].position!=data.grips[i].position || !sameRotation(a.grips[i].rotation,data.grips[i].rotation)) return false;
    for (std::size_t i=0;i<a.model.mesh.size();++i)
        if (a.model.mesh[i].position!=data.model.mesh[i].position ||
            glm::distance(glm::normalize(a.model.mesh[i].normal),glm::normalize(data.model.mesh[i].normal))>1e-6f ||
            a.model.mesh[i].color!=data.model.mesh[i].color) return false;
    return true;
}
bool validMagazine(const viewer::Item& item, const InventoryEntryState& entry) {
    const auto& magazine = *entry.weapon;
    return !entry.quantity && viewer::nativeWeaponSlot(item) == magazine.slot &&
        item.gameplay().validLoad(magazine.loaded) &&
        std::isfinite(magazine.readyAt) && magazine.readyAt >= 0;
}
}
std::optional<glm::vec2> takeInventoryActions(Command& command, std::vector<viewer::InventoryDragAction>& queued) {
    auto& actions=command.inventoryActions;
    actions=std::exchange(queued,{});
    const auto release=std::find_if(actions.begin(),actions.end(),[](const auto& action) {
        return action.releasePointer.has_value();
    });
    if (release==actions.end()) return {};
    const auto pointer=release->releasePointer;
    const auto next=std::find_if(release+1,actions.end(),[](const auto& action) {
        using Kind=viewer::InventoryDragActionKind;
        return action.kind==Kind::SetGripBegin || action.kind==Kind::HandGrabWorld ||
               action.kind==Kind::HandPickUp || action.releasePointer.has_value();
    });
    queued.assign(next,actions.end());
    actions.erase(next,actions.end());
    return pointer;
}
InventoryState captureInventory(const viewer::PlayerInventory& inventory, const viewer::Weapons* weapons) {
    if (inventory.held()) throw std::logic_error("Cannot capture an unfinished inventory move");
    InventoryState state;
    state.hotbar = inventory.hotbar();
    state.vacantSlots = inventory.vacantSlots();
    for (const auto& [id, item] : inventory.shortcutItems()) {
        InventoryShortcutState entry;
        entry.id = id; entry.prototype = item.prototype();
        entry.ground = inventory.shortcutGround(id);
        if (item.custom()) entry.crafted = viewer::captureCraftedItem(item);
        state.shortcutItems.push_back(std::move(entry));
    }
    for (const auto& [id, item] : inventory.items()) {
        state.items.push_back({id, item.prototype(), static_cast<std::uint32_t>(inventory.quantity(id)), inventory.placements().at(id)});
        if (item.custom()) state.items.back().crafted=viewer::captureCraftedItem(item);
        if (item.hasLiquidFill()) state.items.back().liquidFillLitres=item.liquidFillLitres();
        if (item.hasRuntimeTagState()) state.items.back().tagState=item.tagState();
        if (weapons && viewer::nativeWeaponSlot(item))
            state.items.back().weapon = weapons->carriedWeapon(id);
    }
    return state;
}
void applyInventoryQuantities(viewer::PlayerInventory& inventory, const PlayerState& player) {
    if (player.ammoItemIds.size() != player.ammoQuantities.size()) throw std::runtime_error("Invalid authoritative ammo IDs");
    for (std::size_t index = 0; index < player.ammoItemIds.size(); ++index) {
        const auto id = player.ammoItemIds[index];
        const auto* item = inventory.find(id);
        if (!item) continue; // Already applied, or the local move finished first.
        const auto count = player.ammoQuantities[index];
        if (item->inventory().stackable) {
            if (!inventory.setQuantity(id, static_cast<int>(count)))
                throw std::runtime_error("Invalid authoritative stack quantity");
            continue;
        }
        if (!player.inventoryDragging || count) throw std::runtime_error("Invalid authoritative item consumption");
        if (item->gameplay().grenade) {
            // A full layout (including shortcuts) waits until the move ends.
            const auto* next = inventory.find(player.equippedItem);
            if (!inventory.consumeGrenade(id, next && next->gameplay().id == item->gameplay().id ? next->id() : 0))
                throw std::runtime_error("Invalid authoritative grenade consumption");
        } else if (!inventory.consume(id, 1)) throw std::runtime_error("Invalid authoritative item consumption");
    }
}
void applyCarriedWeapons(viewer::Weapons& weapons, const viewer::PlayerInventory& inventory, const PlayerState& player) {
    // Validate the entire loadout before synchronizeOwnership clears the old
    // magazines. Its defaults for local setup must never fill a missing replica.
    if (!player.inventoryState || player.inventoryState->items.size() != inventory.items().size() ||
        player.slot >= viewer::equipmentSlotCount || weapons.reloading())
        throw std::runtime_error("Invalid inventory weapon snapshot");
    std::map<viewer::ItemId, viewer::WeaponItem> magazines;
    for (const auto& entry : player.inventoryState->items) {
        const auto* item = inventory.find(entry.id);
        if (!item) throw std::runtime_error("Unknown inventory item in weapon snapshot");
        if (entry.weapon && (!validMagazine(*item, entry) || !magazines.emplace(entry.id, *entry.weapon).second))
            throw std::runtime_error("Invalid or duplicate carried weapon");
    }
    for (const auto& [id, item] : inventory.items()) {
        if (viewer::nativeWeaponSlot(item) && !magazines.count(id))
            throw std::runtime_error("Carried weapon missing from inventory snapshot");
    }
    if (player.slot < viewer::weaponIds.size()) {
        const auto equipped = magazines.find(player.equippedItem);
        if (equipped == magazines.end() || equipped->second.slot != player.slot ||
            static_cast<std::uint32_t>(equipped->second.loaded) != player.loaded)
            throw std::runtime_error("Equipped weapon disagrees with inventory snapshot");
    } else if (player.slot == viewer::craftedSlot) {
        const auto* item = inventory.find(player.equippedItem);
        if (!item || !item->crafted()) throw std::runtime_error("Equipped crafted item missing from inventory");
    } else if (viewer::spraySlot(player.slot)) {
        const auto* can=inventory.find(player.equippedItem);
        if (!can || viewer::firstSpraySlot+can->sprayColor()!=player.slot)
            throw std::runtime_error("Equipped spray can disagrees with inventory snapshot");
    } else if (!weapons.state(player.slot).owned || weapons.state(player.slot).itemId != player.equippedItem)
        throw std::runtime_error("Equipped item disagrees with inventory snapshot");
    weapons.synchronizeOwnership(inventory, player.slot, static_cast<int>(player.loaded), player.equippedItem, magazines);
}
bool applyInventory(viewer::PlayerInventory& inventory, const viewer::PlayerInventory& catalog, const InventoryState& state, bool* layoutChanged) {
    bool changed = inventory.items().size() != state.items.size() || inventory.hotbar() != state.hotbar;
    for (const auto& entry : state.items) {
        const auto found = inventory.placements().find(entry.id);
        changed |= found == inventory.placements().end() || found->second.storage != entry.placement.storage ||
            found->second.x != entry.placement.x || found->second.y != entry.placement.y || found->second.rotation != entry.placement.rotation;
        if (entry.crafted) {
            const auto* current=inventory.find(entry.id);
            changed |= !current || !sameCrafting(*current,*entry.crafted);
        } else if (const auto* current=inventory.find(entry.id)) changed |= current->custom();
    }
    viewer::InventoryContents contents;
    contents.skills = catalog.skills();
    contents.definitions = catalog.definitions();
    contents.hotbar = state.hotbar;
    contents.vacantSlots = state.vacantSlots;
    for (const auto& entry : state.shortcutItems) {
        if (!entry.ground || contents.shortcutItems.count(entry.id)) return false;
        changed |= inventory.shortcutGround(entry.id) != entry.ground;
        try { contents.shortcutItems.emplace(entry.id, viewer::restoreItemDefinition(catalog, entry.id, entry.prototype, entry.crafted)); }
        catch (const std::exception&) { return false; }
        contents.shortcutGround.emplace(entry.id, entry.ground);
    }
    for (const auto& entry : state.items) {
        if (contents.owned.count(entry.id)) return false;
        std::optional<viewer::Item> item;
        try {
            item=viewer::restoreItemDefinition(catalog,entry.id,entry.prototype,entry.crafted);
            if (entry.liquidFillLitres.has_value()!=item->hasLiquidFill()) return false;
            if (entry.liquidFillLitres) *item=item->withLiquidFill(*entry.liquidFillLitres);
            if (entry.tagState) *item=item->withTagState(*entry.tagState);
        }
        catch (const std::exception&) { return false; }
        if (entry.quantity>static_cast<std::uint32_t>(item->inventory().maxStack) ||
            (entry.quantity && (entry.crafted || item->gameplay().grenade))) return false;
        if (entry.weapon && !validMagazine(*item, entry)) return false;
        contents.owned.emplace(entry.id,*item);
        contents.placements.emplace(entry.id, entry.placement);
        if (item->inventory().stackable || item->inventory().type=="ammo") contents.quantities.emplace(entry.id, static_cast<int>(entry.quantity));
    }
    if (!inventory.synchronizeContents(std::move(contents))) return false;
    if (layoutChanged) *layoutChanged = changed;
    return true;
}
static std::vector<GroundItemState> groundState(const viewer::GroundItems& ground, std::optional<glm::vec3> observer) {
    auto poses = ground.poses();
    const auto distanceSquared = [&](const auto& pose) {
        const auto delta = pose.body.center - *observer;
        return glm::dot(delta, delta);
    };
    if (observer) poses.erase(std::remove_if(poses.begin(), poses.end(), [&](const auto& pose) {
        return !(distanceSquared(pose) <= 80 * 80);
    }), poses.end());
    // Furnished buildings can exceed the complete ground-list limit. Select by
    // proximity so old distant objects cannot hide a newly entered room.
    if (observer && poses.size() > 512) {
        std::partial_sort(poses.begin(), poses.begin() + 512, poses.end(), [&](const auto& a, const auto& b) {
            const auto first = distanceSquared(a), second = distanceSquared(b);
            return first != second ? first < second : a.entry.id < b.entry.id;
        });
        poses.erase(poses.begin() + 512, poses.end());
    }
    // Distance changes affect membership, while retained records keep a stable
    // wire order independent of observer motion and dense body-slot removal.
    std::vector<GroundItemState> result;
    result.reserve(poses.size());
    for (const auto& pose : poses) result.push_back(viewer::captureGroundItem(pose));
    if (!observer) ground.appendDormant(result);
    std::sort(result.begin(),result.end(),[](const auto& a, const auto& b) { return a.id < b.id; });
    return result;
}
std::vector<GroundItemState> captureGround(const viewer::GroundItems& ground, glm::vec3 observer) {
    return groundState(ground,observer);
}
std::vector<GroundItemState> captureAllGround(const viewer::GroundItems& ground) {
    return groundState(ground,{});
}
void applyGround(viewer::GroundItems& ground, const viewer::PlayerInventory& catalog, const std::vector<GroundItemState>& state) {
    std::vector<viewer::GroundItemPose> poses;
    std::set<std::uint64_t> ids;
    for (const auto& entry : state) {
        if (!ids.insert(entry.id).second) throw std::runtime_error("Duplicate ground item ID");
        poses.push_back(viewer::restoreGroundItem(catalog,entry));
    }
    ground.synchronize(poses);
}
}
