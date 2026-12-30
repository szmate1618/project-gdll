#include "player_inventory.hpp"
#include "item_mass.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace viewer {
PlayerInventory::PlayerInventory(StorageLoadout storage, InventoryContents contents)
    : storage_(std::move(storage)), contents_(std::move(contents)), layout_(buildInventoryLayout(storage_, contents_)) {
    for (const auto& [id, item] : items()) {
        const auto count = contents_.quantities.find(id);
        if ((item.inventory().stackable || item.inventory().type=="ammo") && (count == contents_.quantities.end() || count->second < 0 ||
            count->second > item.inventory().maxStack))
            throw std::invalid_argument("Missing or invalid stack quantity for " + id);
    }
    for (const auto& [id, count] : contents_.quantities) {
        (void)count;
        if (!owns(id) || (!find(id)->inventory().stackable && find(id)->inventory().type!="ammo"))
            throw std::invalid_argument("Quantity references non-stack item " + id);
    }
    for (const auto& id : hotbar())
        if (!id.empty() && !shortcutItem(id) && !(id.compare(0, 6, "skill:") == 0 && contents_.skills.count(id.substr(6))))
            throw std::invalid_argument("Inventory shortcut references unowned item or unknown skill " + id);
    for (const auto& [id, item] : contents_.shortcutItems)
        if (id != item.id() || owns(id) || std::find(hotbar().begin(), hotbar().end(), id) == hotbar().end())
            throw std::invalid_argument("Invalid remembered shortcut item " + id);
    for (const auto& [id, ground] : contents_.shortcutGround)
        if (!ground || !contents_.shortcutItems.count(id)) throw std::invalid_argument("Invalid shortcut ground identity " + id);
    validateVacancies();
}
std::uint64_t PlayerInventory::shortcutGround(const std::string& id) const {
    const auto found = contents_.shortcutGround.find(id);
    return found == contents_.shortcutGround.end() ? 0 : found->second;
}
void PlayerInventory::rememberGroundShortcut(const std::string& id, std::uint64_t ground) {
    if (ground && contents_.shortcutItems.count(id)) contents_.shortcutGround.insert_or_assign(id, ground);
}
const Item* PlayerInventory::shortcutItem(const std::string& id) const {
    if (const auto* item = find(id)) return item;
    const auto found = contents_.shortcutItems.find(id);
    return found == contents_.shortcutItems.end() ? nullptr : &found->second;
}
void PlayerInventory::assignPickupShortcut(const Item& item) {
    if (held_ || (item.inventory().type != "weapon" && !item.crafted() && item.sprayColor() == noSprayColor)) return;
    auto& slots = contents_.hotbar;
    auto slot = std::find(slots.begin(), slots.end(), item.id());
    if (slot == slots.end()) slot = std::find(slots.begin(), slots.end(), "");
    if (slot == slots.end()) return;
    if (!owns(item.id())) {
        if (!item.crafted()) return;
        contents_.shortcutItems.insert_or_assign(item.id(), item);
        contents_.shortcutGround.erase(item.id());
    }
    *slot = item.id();
}
bool PlayerInventory::assignShortcut(int slot, const std::string& reference) {
    if (held_ || slot < 0 || slot >= 10) return false;
    if (!reference.empty() && !shortcutItem(reference) &&
        !(reference.compare(0, 6, "skill:") == 0 && contents_.skills.count(reference.substr(6)))) return false;
    contents_.hotbar[slot] = reference;
    for (auto it = contents_.shortcutItems.begin(); it != contents_.shortcutItems.end();) {
        if (std::find(hotbar().begin(), hotbar().end(), it->first) == hotbar().end()) {
            contents_.shortcutGround.erase(it->first);
            it = contents_.shortcutItems.erase(it);
        }
        else ++it;
    }
    return true;
}
bool PlayerInventory::swapShortcuts(int source, int destination) {
    if (held_ || source < 0 || source >= 10 || destination < 0 || destination >= 10) return false;
    std::swap(contents_.hotbar[source], contents_.hotbar[destination]);
    return true;
}
void PlayerInventory::rebuild() {
    layout_ = buildInventoryLayout(storage_, contents_, held_ ? held_->item : "");
    // Swaps are reversible until the last drop. A cancelled chain must keep its reservations.
    if (!held_) forgetOccupiedSlots();
}
bool PlayerInventory::owns(const std::string& id) const { return find(id) != nullptr; }
const Item* PlayerInventory::find(const std::string& id) const {
    const auto found = contents_.owned.find(id);
    return found == contents_.owned.end() ? nullptr : &found->second;
}
const Item* PlayerInventory::definition(const std::string& prototype) const {
    if (const auto* item=find(prototype)) return item;
    if (!contents_.definitions) return nullptr;
    const auto found=contents_.definitions->find(prototype);
    return found==contents_.definitions->end() ? nullptr : &found->second;
}
int PlayerInventory::quantity(const std::string& id) const {
    const auto found = contents_.quantities.find(id);
    return found == contents_.quantities.end() ? 0 : found->second;
}
bool PlayerInventory::consume(const std::string& id, int amount) {
    const auto found = contents_.quantities.find(id);
    if (amount < 0 || found == contents_.quantities.end() || amount > found->second) return false;
    found->second -= amount;
    if (amount>0 && found->second==0 && !find(id)->inventory().stackable) {
        const auto placement = contents_.placements.find(id);
        if (placement != contents_.placements.end()) rememberUse(*find(id), placement->second);
        const auto consumed = id; // The caller may have passed the item's own ID.
        contents_.quantities.erase(found);
        contents_.owned.erase(consumed); contents_.placements.erase(consumed);
        for (auto& shortcut:contents_.hotbar) if (shortcut==consumed) shortcut.clear();
        rebuild();
    }
    return true;
}
bool PlayerInventory::setLiquidFill(const std::string& id, float litres) {
    const auto found=contents_.owned.find(id);
    if (found==contents_.owned.end()) return false;
    try { found->second=found->second.withLiquidFill(litres); }
    catch (const std::invalid_argument&) { return false; }
    return true;
}
bool PlayerInventory::setItemTags(const Item& source) {
    const auto found=contents_.owned.find(source.id());
    if (found==contents_.owned.end() || found->second.prototype()!=source.prototype()) return false;
    try { found->second=found->second.withTagState(source.tagState()); }
    catch (const std::invalid_argument&) { return false; }
    return true;
}
bool PlayerInventory::setQuantity(const std::string& id, int amount) {
    const auto* item = find(id);
    if (!item || (!item->inventory().stackable && item->inventory().type!="ammo") || amount < 0 || amount > item->inventory().maxStack) return false;
    contents_.quantities.at(id) = amount;
    return true;
}
int PlayerInventory::ammoCount(std::string_view ammoType) const {
    int result = 0;
    for (const auto& [id, item] : items())
        if (item.inventory().type == "ammo" && item.inventory().ammoType == ammoType) {
            if (item.inventory().liquidContainer && item.liquidFillLitres()<=0) continue;
            const int count = quantity(id);
            if (count > std::numeric_limits<int>::max() - result) return std::numeric_limits<int>::max();
            result += count;
        }
    return result;
}
float PlayerInventory::carriedMassKg() const {
    double total = 0;
    for (const auto& [id, item] : items()) total += itemMassKg(item, quantity(id));
    return static_cast<float>(total);
}
bool PlayerInventory::synchronizePlacements(const std::map<std::string, ItemPlacement>& placements) {
    if (held_ || placements.size() != items().size()) return false;
    auto candidate = contents_;
    candidate.placements = placements;
    InventoryLayout layout;
    try { layout = buildInventoryLayout(storage_, candidate); }
    catch (const std::runtime_error&) { return false; }
    contents_.placements = std::move(candidate.placements);
    layout_ = std::move(layout);
    forgetOccupiedSlots();
    return true;
}
bool PlayerInventory::synchronizeContents(InventoryContents contents) {
    if (held_) return false;
    try {
        PlayerInventory candidate(storage_, std::move(contents));
        contents_ = std::move(candidate.contents_);
        layout_ = std::move(candidate.layout_);
        return true;
    } catch (const std::exception&) { return false; }
}
bool PlayerInventory::insert(const Item& item, int quantity, const ItemPlacement& placement) {
    if (held_ || owns(item.id())) return false;
    auto candidate = contents_;
    candidate.owned.emplace(item.id(), item);
    candidate.placements.emplace(item.id(), placement);
    candidate.shortcutItems.erase(item.id());
    candidate.shortcutGround.erase(item.id());
    // The automatic search checks affinity first. Explicit ground-grid placement overrides it.
    auto& vacant = candidate.vacantSlots;
    if (!vacant.empty()) {
        if (placement.rotation < 0 || placement.rotation > 270 || placement.rotation % 90) return false;
        const auto rect = inventoryRectangle(item, placement);
        if (const auto grid = layout_.find(placement.storage);
            grid == layout_.end() || !inventoryRectangleFits(grid->second.grid, rect)) return false;
        vacant.erase(std::remove_if(vacant.begin(), vacant.end(), [&](const ReadyAccessSlot& slot) {
            return slot.placement.storage == placement.storage && inventoryRectanglesOverlap(rect, slot.rectangle());
        }), vacant.end());
    }
    if (item.inventory().stackable || item.inventory().type=="ammo") candidate.quantities.emplace(item.id(), quantity);
    return synchronizeContents(std::move(candidate));
}
bool PlayerInventory::hasTag(std::string_view tag) const {
    return std::any_of(items().begin(), items().end(), [&](const auto& entry) { return entry.second.hasTag(tag); });
}
bool PlayerInventory::hasType(std::string_view type) const {
    return std::any_of(items().begin(), items().end(), [&](const auto& entry) { return entry.second.inventory().type == type; });
}
std::optional<InventoryLocation> PlayerInventory::locationOf(const std::string& id) const {
    if (!owns(id)) return {};
    if (held_ && held_->item == id) return InventoryLocation{InventoryLocationKind::Hand, {}};
    return InventoryLocation{InventoryLocationKind::Storage, contents_.placements.at(id)};
}
std::vector<InventoryMatch> PlayerInventory::findByTag(std::string_view tag) const {
    std::vector<InventoryMatch> result;
    for (const auto& [id, item] : items()) if (item.hasTag(tag)) result.push_back({&item, *locationOf(id)});
    return result;
}
std::vector<InventoryMatch> PlayerInventory::findByType(std::string_view type) const {
    std::vector<InventoryMatch> result;
    for (const auto& [id, item] : items()) if (item.inventory().type == type) result.push_back({&item, *locationOf(id)});
    return result;
}
std::vector<InventoryMatch> PlayerInventory::itemsIn(const std::string& storage) const {
    std::vector<InventoryMatch> result;
    for (const auto& [id, placement] : placements())
        if (placement.storage == storage) result.push_back({find(id), {InventoryLocationKind::Storage, placement}});
    return result;
}
} // namespace viewer
