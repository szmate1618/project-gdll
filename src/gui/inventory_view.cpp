#include "inventory_view.hpp"
#include "body_diagram.hpp"
#include "body_storage_layout.hpp"
#include "item_previews.hpp"
#include "inventory/storage_config.hpp"
#include "inventory/player_inventory.hpp"
#include "inventory/inventory_placement.hpp"
#include "inventory/inventory_access.hpp"

#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <RmlUi/Core.h>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace viewer {
namespace {
std::string number(double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed << std::setprecision(2) << value;
    return stream.str();
}
std::string size(const StorageGrid& grid) {
    return std::to_string(grid.width) + " × " + std::to_string(grid.height);
}
std::string position(double x, double y) {
    return "left:" + number(x) + "dp;top:" + number(y) + "dp;";
}
std::string quantityBadge(const ItemInventoryConfig& item, int quantity) {
    // A unit marker stays legible even in a single cell. Exact amounts are
    // shown in the details panel.
    if (item.liquidContainer) return "L";
    return item.quantityUnit == "m" ? "m" : formatItemQuantity(item, quantity);
}
std::string grenadeQuantity(const Item& item, const Weapons* weapons, const GroundItem* ground = nullptr) {
    if (item.gameplay().isHEGrenade()) return "1";
    if (ground) return ground->weapon ? std::to_string(ground->weapon->loaded) : "—";
    if (weapons) if (const auto weapon = weapons->carriedWeapon(item.id())) return std::to_string(weapon->loaded);
    return "—"; // No combat state available; ownership alone does not imply a live grenade.
}
template<class FindItem, class Quantity>
std::string gridMarkup(const InventoryContainer& container, double cell, FindItem findItem, Quantity quantity,
                       const std::string& reference, const std::map<ItemId, ItemPlacement>* placements = nullptr) {
    const bool ground = !placements;
    const auto& grid = container.grid;
    std::string result = "<div class='storage-grid' data-storage=\"" + Rml::StringUtilities::EncodeRml(reference) + "\" style='width:" + number(grid.width * cell) + "dp'>";
    for (int row = 0; row < grid.height; ++row) {
        result += std::string("<div class='storage-row") + (row + 1 == grid.height ? " last" : "") + "' style='height:" + number(cell) + "dp'>";
        for (int column = 0; column < grid.width; ++column) result += "<div class='storage-cell'></div>";
        result += "</div>";
    }
    for (const auto& rectangle : container.items) {
        const auto* item = findItem(rectangle.item);
        const std::string style = !item ? " placeholder" : item->hasTag("explosive") ? " explosive" : "";
        result += "<div class='storage-item" + style + "' " + std::string(ground ? "data-ground" : "data-item") + "=\"" + std::to_string(rectangle.item) + "\" style='" +
            position(rectangle.x * cell, rectangle.y * cell) + "width:" + number(rectangle.width * cell) +
            "dp;height:" + number(rectangle.height * cell) + "dp;font-size:" + number(std::min(10.0, cell * .48)) + "dp'>";
        if (item) {
            const int rotation = placements ? placements->at(rectangle.item).rotation : 0;
            result += itemPreviewMarkup(rectangle.item, rotation, ground);
            if (item->inventory().stackable || item->inventory().liquidContainer || item->gameplay().grenade)
                result += "<span class='storage-item-quantity' id='quantity-" + std::string(ground ? "ground-" : "") + std::to_string(rectangle.item) + "'>" +
                    (item->gameplay().grenade && !ground ? grenadeQuantity(*item, nullptr) :
                        quantityBadge(item->inventory(), quantity(rectangle.item))) + "</span>";
        }
        result += "</div>";
    }
    return result + "</div>";
}

std::string gridMarkup(const InventoryContainer& container, double cell, const PlayerInventory& inventory, const std::string& reference) {
    return gridMarkup(container, cell, [&](ItemId id) { return inventory.find(id); },
        [&](ItemId id) { return inventory.quantity(id); }, reference, &inventory.placements());
}
std::size_t itemCount(const InventoryContainer& container, const PlayerInventory& inventory) {
    return std::count_if(container.items.begin(), container.items.end(),
        [&](const auto& rect) { return inventory.owns(rect.item); });
}
std::string occupants(const InventoryContainer& container, const PlayerInventory& inventory) {
    if (container.items.empty()) return {};
    const auto count = itemCount(container, inventory);
    if (!count) return "Consumed";
    if (count == 1) {
        for (const auto& rect : container.items)
            if (const auto* item = inventory.find(rect.item)) return item->inventory().name;
    }
    return std::to_string(count) + " items";
}

std::string timing(const StorageGrid& grid) {
    return size(grid) + " / " + number(grid.accessTime) + "s";
}

std::string backpackPocket(const StorageSlot& slot, const InventoryContainer& container, const PlayerInventory& inventory,
                           const std::string& reference) {
    // Top and bottom pockets put their labels beside the grid. Side pockets
    // use the narrow gutters to either side of the main compartment.
    const bool endPocket = std::abs(slot.y) == 1;
    const double width = endPocket ? 260 : 90;
    const double cell = std::min({24.0, (endPocket ? 80.0 : width) / slot.grid.width, 48.0 / slot.grid.height});
    const double height = endPocket ? 48 : 64 + slot.grid.height * cell;
    constexpr double panelWidth = 388, panelHeight = 344;
    const double left = std::clamp((slot.x + 1) * panelWidth / 2 - width / 2, 0.0, panelWidth - width);
    const double top = std::clamp((slot.y + 1) * panelHeight / 2 - height / 2, 0.0, panelHeight - height);
    const std::string style = endPocket ? " pocket-end" : "";
    return "<div class='storage-slot" + style + "' style='" + position(left, top) + "width:" + number(width) + "dp'>"
        "<div class='storage-label'>" + Rml::StringUtilities::EncodeRml(slot.name) + "</div>" +
        gridMarkup(container, cell, inventory, reference) +
        "<div class='storage-occupants'>" + Rml::StringUtilities::EncodeRml(occupants(container, inventory)) + "</div>" +
        "<div class='storage-time'>" + timing(slot.grid) + "</div></div>";
}

std::string bodyFigure(int height) {
    constexpr double scale = BodyStorageLayout::figureScale;
    std::string result = "<div class='body-figure'>";
    for (std::size_t i = 0; i < bodyDiagram::body.size(); ++i) {
        const auto& part = bodyDiagram::body[i];
        if (part.y * scale >= height) continue;
        const double left = BodyStorageLayout::width / 2 + (part.x - bodyDiagram::centerX) * scale;
        result += "<img src='health-body.png' rect='" + bodyDiagram::crop(i) + "' style='" +
            position(left, part.y * scale) + "width:" + number(part.width * scale) +
            "dp;height:" + number(part.height * scale) + "dp' />";
    }
    return result + "</div>";
}

std::string bodyCard(const BodyStorageCard& card, int cell, const PlayerInventory& inventory) {
    const auto& gear = inventory.storage().equipment[card.equipment];
    const auto& first = gear.slots[card.pockets.front().slot];
    const bool single = card.pockets.size() == 1;
    std::string result = "<div class='body-card' style='" + position(card.left, card.top) +
        "width:" + std::to_string(card.width) + "dp;height:" + std::to_string(card.height) + "dp'>" +
        "<div class='body-heading'><div class='storage-label'>" +
        Rml::StringUtilities::EncodeRml(single ? first.name : gear.name) + "</div></div>";
    std::string contents;
    bool uniform = true;
    std::size_t count = 0;
    for (const auto& pocket : card.pockets) {
        const auto& slot = gear.slots[pocket.slot];
        const auto reference = bodyStorageReference(gear.id, slot.id);
        const auto& container = inventory.layout().at(reference);
        result += "<div class='body-pocket' style='" + position(pocket.left, pocket.top) + "'>" +
            gridMarkup(container, cell, inventory, reference) + "</div>";
        count += itemCount(container, inventory);
        if (single) contents = occupants(container, inventory);
        if (slot.grid.width != first.grid.width || slot.grid.height != first.grid.height ||
            slot.grid.accessTime != first.grid.accessTime) uniform = false;
    }
    if (!single) contents = std::to_string(card.pockets.size()) + " slots · " + std::to_string(count) +
        (count == 1 ? " item" : " items");
    return result + "<div class='storage-occupants'>" + Rml::StringUtilities::EncodeRml(contents) + "</div>" +
        "<div class='storage-time'>" + (uniform ? timing(first.grid) : "Varies by slot") + "</div></div>";
}

void set(Rml::ElementDocument& document, const char* id, const std::string& markup) {
    auto* element = document.GetElementById(id);
    if (!element) throw std::runtime_error(std::string("Missing inventory element: ") + id);
    element->SetInnerRML(markup);
}
} // namespace

std::string storageName(const StorageLoadout& storage, const std::string& reference) {
    for (const auto& equipment : storage.equipment)
        for (const auto& slot : equipment.slots)
            if (bodyStorageReference(equipment.id, slot.id) == reference) return slot.name;
    if (storage.backpack) {
        if (backpackStorageReference(storage.backpack->id) == reference) return storage.backpack->name;
        for (const auto& slot : storage.backpack->slots)
            if (backpackStorageReference(storage.backpack->id, slot.id) == reference) return slot.name;
    }
    return {};
}

void populateInventory(Rml::ElementDocument& document, const PlayerInventory& inventory) {
    const auto& loadout = inventory.storage();
    const auto& layout = inventory.layout();
    const auto diagram = layoutBodyStorage(loadout.equipment);
    std::string body = "<div class='body-chart' style='height:" + std::to_string(diagram.height) +
        "dp'>" + bodyFigure(diagram.height);
    for (const auto& card : diagram.cards) body += bodyCard(card, diagram.cell, inventory);
    if (diagram.cards.empty()) body += "<div class='storage-empty'>NO BODY STORAGE EQUIPPED</div>";
    set(document, "body-storage-slots", body + "</div>");
    const std::string hint = diagram.height > diagram.viewportHeight ?
        "Front view · Hold an item at the top or bottom to scroll" : "FRONT VIEW";
    set(document, "body-storage-caption", hint);
    auto* caption = document.GetElementById("body-storage-caption");
    caption->SetAttribute("data-default", hint);
    caption->RemoveAttribute("data-pocket");
    set(document, "body-storage-count", std::to_string(loadout.equipment.size()) + " EQUIPPED");

    if (!loadout.backpack) {
        set(document, "backpack-name", "BACKPACK");
        set(document, "backpack-size", "NONE");
        set(document, "backpack-storage", "<div class='storage-empty'>NO BACKPACK EQUIPPED</div>");
        set(document, "backpack-access", "");
        set(document, "backpack-caption", "");
        return;
    }
    const auto& backpack = *loadout.backpack;
    const auto& grid = backpack.grid;
    const double cell = std::min({36.0, 192.0 / grid.width, 240.0 / grid.height});
    const double top = (344 - grid.height * cell) / 2;
    std::string contents = "<div class='main-storage' style='" +
        position((388 - grid.width * cell) / 2, top) + "'>" +
        gridMarkup(layout.at(backpackStorageReference(backpack.id)), cell, inventory, backpackStorageReference(backpack.id)) + "</div>";
    for (const auto& slot : backpack.slots)
        contents += backpackPocket(slot, layout.at(backpackStorageReference(backpack.id, slot.id)), inventory,
                                   backpackStorageReference(backpack.id, slot.id));
    set(document, "backpack-storage", contents);
    set(document, "backpack-name", Rml::StringUtilities::EncodeRml(backpack.name));
    set(document, "backpack-size", size(grid));
    const auto range = inventoryAccessRange(grid);
    set(document, "backpack-access", "ACCESS / " + number(range.best) + "–" + number(range.worst) + "s");
    set(document, "backpack-caption", std::to_string(grid.width * grid.height) +
        " internal cells · " + std::to_string(backpack.slots.size()) + " external compartments");
}

void describeBodySlot(Rml::ElementDocument& document, const PlayerInventory& inventory, const std::string& reference) {
    auto* caption = document.GetElementById("body-storage-caption");
    const auto body = reference.compare(0, 5, "body/") == 0 ? reference : "";
    if (caption->GetAttribute<Rml::String>("data-pocket", "") == body) return;
    caption->SetAttribute("data-pocket", body);
    if (body.empty()) {
        caption->SetInnerRML(caption->GetAttribute<Rml::String>("data-default", ""));
        return;
    }
    const auto& container = inventory.layout().at(body);
    const auto contents = occupants(container, inventory);
    caption->SetInnerRML(Rml::StringUtilities::EncodeRml(storageName(inventory.storage(), body) +
        " · " + timing(container.grid) + " · " + (contents.empty() ? "Empty" : contents)));
}

void refreshInventoryQuantities(Rml::ElementDocument& document, const PlayerInventory& inventory, const Weapons* weapons) {
    for (const auto& [id, item] : inventory.items()) {
        if (!item.inventory().stackable && !item.inventory().liquidContainer && !item.gameplay().grenade) continue;
        auto* element = document.GetElementById("quantity-" + std::to_string(id));
        if (!element) continue; // The held stack is drawn by the drag ghost.
        const auto quantity = item.gameplay().grenade ? grenadeQuantity(item, weapons) : quantityBadge(item.inventory(), inventory.quantity(id));
        if (element->GetInnerRML() != quantity) element->SetInnerRML(quantity);
    }
}

void populateInventoryDetails(Rml::ElementDocument& document, const PlayerInventory& inventory, ItemId selected,
                              const GroundItem* ground, const Weapons* weapons, int groundRotation) {
    auto* preview = document.GetElementById("inventory-item-preview");
    const bool placeholder = !ground && inventory.placeholders().count(selected);
    const auto markup = ground ? itemPreviewMarkup(ground->id,0,true) :
        inventory.find(selected) ? itemPreviewMarkup(selected) : "";
    const auto selection = ground ? "ground:"+std::to_string(ground->id) : markup.empty() ? "" : std::to_string(selected);
    if (preview->GetAttribute<Rml::String>("data-preview-selection", "") != selection) {
        preview->SetAttribute("data-preview-selection",selection);
        preview->SetInnerRML(markup);
    }
    auto* details = document.GetElementById("item-details");
    details->SetClass("has-item", placeholder || !markup.empty());
    details->SetClass("empty-frame", placeholder);
    const auto set = [&](const char* id, const std::string& value) {
        auto* element = document.GetElementById(id);
        const auto encoded = Rml::StringUtilities::EncodeRml(value);
        if (element->GetInnerRML() != encoded) element->SetInnerRML(encoded);
    };
    if (!placeholder && markup.empty()) {
        set("inventory-item-name", "Hover over an item");
        for (const auto* id : {"inventory-type", "inventory-quantity", "inventory-size", "inventory-tags", "inventory-current-location", "inventory-access-time"}) set(id, "—");
        return;
    }
    const auto& item = ground ? ground->item : inventory.layoutItem(selected);
    set("inventory-item-name", item.inventory().name);
    const bool held = !ground && inventory.held() && inventory.held()->item == selected;
    const auto placement = ground ? ItemPlacement{"ground", 0, 0, groundRotation} : held ? ItemPlacement{"", 0, 0, inventory.held()->rotation} : inventory.placements().at(selected);
    const auto rectangle = inventoryRectangle(item, placement);
    set("inventory-size", std::to_string(rectangle.width) + " × " + std::to_string(rectangle.height) + " / " + std::to_string(placement.rotation) + "°");
    if (placeholder) {
        set("inventory-type", "Consumed");
        set("inventory-quantity", "0");
        set("inventory-tags", "—");
        set("inventory-current-location", "EMPTY FRAME");
        set("inventory-access-time", "—");
        return;
    }
    const auto tagged = [&](const char* tag) { return std::find(item.tags().begin(), item.tags().end(), tag) != item.tags().end(); };
    set("inventory-type", tagged("long_gun") ? "Primary weapon" : tagged("handgun") ? "Handgun" : tagged("grenade") ? "Grenade" : item.inventory().type);
    set("inventory-quantity", item.sprayColor()!=noSprayColor ?
        std::to_string(int(std::ceil(item.liquidFillLitres()*1000)))+" / 400 mL" : item.inventory().liquidContainer ?
        number(item.liquidFillLitres())+" / "+number(item.inventory().liquidContainer->capacityLitres)+" L" : item.inventory().stackable ?
        formatItemQuantity(item.inventory(), ground ? ground->quantity : inventory.quantity(selected)) + " / " + formatItemQuantity(item.inventory(), item.inventory().maxStack) :
        item.gameplay().grenade ? grenadeQuantity(item, weapons, ground) : "1");
    std::string tags;
    for (const auto& tag : item.tags()) { if (!tags.empty()) tags += ", "; tags += tag; }
    set("inventory-tags", tags);
    set("inventory-current-location", ground ? "GROUND / WITHIN 2 METRES" : held ? "IN HAND" : storageName(inventory.storage(), placement.storage));
    std::ostringstream access;
    if (held || ground) access << "—";
    else {
        const auto time = inventoryAccess(inventory.layout().at(placement.storage), rectangle);
        access << std::fixed << std::setprecision(2) << time.seconds << "s";
    }
    set("inventory-access-time", access.str());
}
InventoryContainer populateGroundInventory(Rml::ElementDocument& document, const std::vector<GroundItem>& entries) {
    InventoryContainer container{StorageGrid{16, 16, 0, {}, {}}, {}};
    std::map<ItemId, Item> items;
    std::map<ItemId, int> quantities;
    // Stable ID order keeps cells still while bodies settle or change distance.
    auto sorted = entries;
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    int row = 0, column = 0, rowHeight = 0;
    for (const auto& entry : sorted) {
        const auto id = entry.id;
        const auto& dimensions = entry.item.inventory();
        if (column + dimensions.width > 16) { row += rowHeight; column = rowHeight = 0; }
        container.items.push_back({id, column, row, dimensions.width, dimensions.height});
        column += dimensions.width;
        rowHeight = std::max(rowHeight, dimensions.height);
        items.emplace(id, entry.item);
        quantities.emplace(id, entry.item.gameplay().grenade && entry.weapon ? entry.weapon->loaded : entry.quantity);
    }
    container.grid.height = std::max(16, row + rowHeight + 4);
    auto* host = document.GetElementById("ground-storage");
    const auto markup = gridMarkup(container, 18, [&](ItemId id) { return &items.at(id); },
        [&](ItemId id) { return quantities.at(id); }, "ground");
    if (host->GetInnerRML() != markup) host->SetInnerRML(markup);
    return container;
}
} // namespace viewer
