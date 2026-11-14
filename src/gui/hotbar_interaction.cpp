#include "hotbar_interaction.hpp"
#include "action_hotbar.hpp"
#include "inventory/player_inventory.hpp"
#include "presentation_viewport.hpp"
#include <RmlUi/Core.h>
#include <utility>

namespace viewer {
HotbarInteraction::HotbarInteraction(Rml::ElementDocument& document, PlayerInventory& inventory)
    : document_(document), inventory_(inventory) {}
void HotbarInteraction::cancel() { pressed_.clear(); selected_.clear(); source_ = -1; }
std::vector<InventoryDragAction> HotbarInteraction::takeActions() { return std::exchange(actions_, {}); }
void HotbarInteraction::assign(int slot, const std::string& reference) {
    if (!inventory_.assignShortcut(slot, reference)) return;
    actions_.push_back({InventoryDragActionKind::AssignShortcut, reference, "", slot});
    populateActionHotbar(document_, inventory_);
    document_.UpdateDocument();
}
bool HotbarInteraction::process(const HudPointerEvent& event, int width, int height,
    const PresentationViewport& presentation, bool busy) {
    if (event.action == HudPointerAction::Cancel) { cancel(); return false; }
    if (event.action == HudPointerAction::Move) { x_ = event.x; y_ = event.y; }
    if (busy || inventory_.held()) { selected_.clear(); pressed_.clear(); source_ = -1; return false; }
    const auto point = presentation.scenePointer(x_, y_, width, height);
    int slot = -1;
    std::string reference;
    for (auto* element = document_.GetContext()->GetElementAtPoint({point.x, point.y});
         element && element != &document_; element = element->GetParentNode()) {
        if (slot < 0) slot = element->GetAttribute<int>("data-shortcut", -1);
        if (reference.empty()) {
            reference = element->GetAttribute<Rml::String>("data-skill", "");
            if (!reference.empty()) reference = "skill:" + reference;
            else reference = element->GetAttribute<Rml::String>("data-item", "");
        }
    }
    switch (event.action) {
    case HudPointerAction::Shortcut:
        if (!selected_.empty()) assign(static_cast<int>(event.x), selected_);
        return true;
    case HudPointerAction::RightPress:
        pressed_.clear(); source_ = -1;
        if (slot >= 0) { assign(slot, ""); return true; }
        selected_.clear();
        break;
    case HudPointerAction::Press:
        if (slot >= 0) {
            if (!selected_.empty()) {
                assign(slot, selected_); selected_.clear(); pressed_.clear(); source_ = -1;
                return true;
            }
            source_ = slot; pressed_ = inventory_.hotbar()[slot];
            return true;
        }
        if (!reference.empty()) {
            selected_ = pressed_ = reference;
            source_ = -1;
            if (reference.compare(0, 6, "skill:") == 0) {
                if (auto* name = document_.GetElementById("selected-skill-name"))
                    name->SetInnerRML(Rml::StringUtilities::EncodeRml(inventory_.skills().at(reference.substr(6))));
            }
            return reference.compare(0, 6, "skill:") == 0;
        }
        break;
    case HudPointerAction::Release:
        if (slot >= 0) {
            if (source_ >= 0 && source_ != slot) {
                if (inventory_.swapShortcuts(source_, slot)) {
                    actions_.push_back({InventoryDragActionKind::SwapShortcuts, "", "", source_, slot});
                    populateActionHotbar(document_, inventory_);
                    document_.UpdateDocument();
                }
            } else if (source_ < 0 && !pressed_.empty()) assign(slot, pressed_);
            selected_.clear();
        }
        pressed_.clear(); source_ = -1;
        break;
    default: break;
    }
    return false;
}
}
