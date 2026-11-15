#include "equipment_drawer.hpp"
#include "item_previews.hpp"
#include "hud.hpp"
#include "inventory/player_inventory.hpp"
#include "inventory/inventory_access.hpp"
#include "presentation_viewport.hpp"
#include <RmlUi/Core.h>
#include <iomanip>
#include <sstream>
#include <utility>

namespace viewer {
namespace {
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
}
EquipmentDrawer::EquipmentDrawer(Rml::ElementDocument& document, PlayerInventory& inventory)
    : document_(document), inventory_(inventory), drawer_(document.GetElementById("equipment-drawer")),
      list_(document.GetElementById("equipment-list")), status_(document.GetElementById("equipment-status")),
      tab_(document.GetElementById("equipment-tab")), close_(document.GetElementById("equipment-close")) {}
void EquipmentDrawer::openForCrafting() {
    open_ = true;
    pressedToggle_ = nullptr;
    drawer_->SetClass("expanded", true);
}
bool EquipmentDrawer::contains(Rml::Element& element) const {
    const auto origin = element.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return pointer_.x >= origin.x && pointer_.x < origin.x + size.x &&
        pointer_.y >= origin.y && pointer_.y < origin.y + size.y;
}
void EquipmentDrawer::populate(bool crafting) {
    std::ostringstream html;
    for (const auto& [id, item] : inventory_.items()) {
        const auto found = inventory_.placements().find(id);
        if (found == inventory_.placements().end()) continue;
        const auto& placement = found->second;
        const auto encode = [](const std::string& value) { return Rml::StringUtilities::EncodeRml(value); };
        html << "<div class=\"equipment-row\" item=\"" << encode(id) << "\">" << itemPreviewMarkup(id) << "<div class=\"equipment-name\">"
             << encode(item.inventory().name);
        if (item.inventory().stackable)
            html << (item.inventory().quantityUnit == "m" ? " · " : " × ")
                 << formatItemQuantity(item.inventory(), inventory_.quantity(id));
        html << "</div><div class=\"equipment-access\">";
        if (!crafting) {
            const auto access=inventoryAccess(inventory_.layout().at(placement.storage),inventoryRectangle(item,placement));
            html << std::fixed << std::setprecision(1) << access.seconds << "s · ";
        }
        html << encode(storageName(inventory_.storage(),placement.storage)) << "</div></div>";
    }
    if (html.str().empty()) html << "<div class=\"equipment-empty\">No equipment</div>";
    const auto next = html.str();
    if (next != signature_) { signature_ = next; list_->SetInnerRML(next); }
}
void EquipmentDrawer::process(const HudState& state, const std::vector<HudPointerEvent>& events,
    int width, int height, const PresentationViewport& presentation) {
    if (state.handStoreRejections != seenRejections_) {
        seenRejections_ = state.handStoreRejections;
        rejectionUntil_ = state.seconds + 1.4;
    }
    const bool rejected = state.seconds < rejectionUntil_;
    drawer_->SetClass("rejected", rejected);
    const bool crafting = state.screen == HudScreen::Crafting;
    if (crafting != crafting_) {
        open_ = crafting;
        pressedToggle_ = nullptr;
        pendingItem_.clear();
        crafting_ = crafting;
    }
    const bool visible = state.objectHandling && hudShowsGameplay(state.screen);
    drawer_->SetClass("available", visible);
    const bool sleepOpen = document_.IsClassSet("sleep-expanded");
    if (!visible || (!crafting && (state.mouseCaptured || sleepOpen))) open_ = false;
    if (visible) populate(crafting);
    auto* context = document_.GetContext();
    for (const auto& event : events) {
        if (event.action == HudPointerAction::Cancel) {
            if (pressed_ || state.handInventoryActive) actions_.push_back({InventoryDragActionKind::HandRelease, "", ""});
            pressed_ = false; pressedToggle_ = nullptr; pendingItem_.clear();
            if (!crafting) open_ = false;
            pointer_ = {-1,-1};
        }
        if (!visible || state.mouseCaptured || sleepOpen) continue;
        if (event.action == HudPointerAction::Move) {
            pointer_ = presentation.scenePointer(event.x, event.y, width, height);
            context->ProcessMouseMove(int(pointer_.x), int(pointer_.y), 0);
            if (!crafting) open_ = contains(*drawer_);
            drawer_->SetClass("expanded", open_);
            if (crafting && !pendingItem_.empty() && !contains(*drawer_)) {
                const auto dimensions=context->GetDimensions();
                if (pointer_.x>=0 && pointer_.y>=0 && pointer_.x<dimensions.x && pointer_.y<dimensions.y) {
                    actions_.push_back({InventoryDragActionKind::HandPickUp,std::exchange(pendingItem_,{}),""});
                    pressed_=true;
                }
            }
        }
        if (crafting && event.action == HudPointerAction::Press) {
            if (contains(*tab_)) pressedToggle_ = tab_;
            else if (open_ && close_ && close_->IsVisible(true) && contains(*close_)) pressedToggle_ = close_;
            if (pressedToggle_) continue;
        }
        if (event.action == HudPointerAction::Release && pressedToggle_) {
            if (pressedToggle_!=drawer_ && contains(*pressedToggle_)) open_ = !open_;
            pressedToggle_ = nullptr;
            drawer_->SetClass("expanded", open_);
            continue;
        }
        if (event.action == HudPointerAction::Wheel && open_ && (!crafting || contains(*list_)))
            list_->SetScrollTop(list_->GetScrollTop() - event.x * 48 * context->GetDensityIndependentPixelRatio());
        if (event.action == HudPointerAction::Press && open_ && contains(*list_)) {
            for (int index = 0; index < list_->GetNumChildren(); ++index) {
                auto* row = list_->GetChild(index);
                if (!row->HasAttribute("item") || !contains(*row)) continue;
                if (!state.handInventoryActive && state.weaponSwitchRemaining <= 0 && state.reloadRemaining <= 0) {
                    const auto item=row->GetAttribute<Rml::String>("item", "");
                    if (crafting) pendingItem_=item;
                    else {
                        actions_.push_back({InventoryDragActionKind::HandPickUp,item,""});
                        pressed_ = true;
                    }
                }
                break;
            }
            if (crafting) {
                if (!pressed_ && pendingItem_.empty()) pressedToggle_=drawer_; // Consume inactive rows/scrollbar chrome.
                continue;
            }
        }
        if (event.action == HudPointerAction::Press) {
            if (contains(*drawer_)) {
                if (crafting) pressedToggle_=drawer_;
                continue;
            }
            const auto dimensions=context->GetDimensions();
            if (pointer_.x>=0 && pointer_.y>=0 && pointer_.x<dimensions.x && pointer_.y<dimensions.y)
                actions_.push_back({InventoryDragActionKind::HandGrabWorld,"",""});
            continue;
        }
        if (event.action == HudPointerAction::Release) {
            if (!pendingItem_.empty()) { pendingItem_.clear(); continue; }
            if (crafting) {
                auto* craftingDrawer=document_.GetElementById("crafting-drawer");
                const bool store=(open_ && contains(*drawer_)) ||
                    (craftingDrawer && craftingDrawer->IsVisible(true) && contains(*craftingDrawer));
                actions_.push_back({store ? InventoryDragActionKind::HandStore : InventoryDragActionKind::HandEndDrag,"",""});
            } else actions_.push_back({contains(*drawer_) && open_ ? InventoryDragActionKind::HandStore : InventoryDragActionKind::HandRelease, "", ""});
            pressed_ = false;
        }
    }
    for (int index = 0; index < list_->GetNumChildren(); ++index) {
        auto* row = list_->GetChild(index);
        row->SetClass("hovered", open_ && !state.mouseCaptured && contains(*list_) && contains(*row));
    }
    drawer_->SetClass("expanded", open_);
    std::ostringstream status;
    if (rejected) status << "Can't store item";
    else if (state.handAccessRemaining > 0) status << "Retrieving · " << std::fixed << std::setprecision(1) << state.handAccessRemaining << "s";
    else status << "Drag out to hold · release here to store";
    if (statusText_ != status.str()) { statusText_ = status.str(); status_->SetInnerRML(statusText_); }
}
std::vector<InventoryDragAction> EquipmentDrawer::takeActions() { return std::exchange(actions_, {}); }
}
