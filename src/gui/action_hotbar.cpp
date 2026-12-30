#include "action_hotbar.hpp"
#include "item_previews.hpp"
#include "inventory/player_inventory.hpp"
#include "action_selection.hpp"
#include "weapons.hpp"
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>
#include <algorithm>
#include <stdexcept>

namespace viewer {
namespace {
bool usesEquipmentPreview(const ActionShortcut& action, const PlayerInventory& inventory) {
    if (action.equipment == craftedSlot) return !inventory.shortcutGround(action.item);
    return action.equipment && spraySlot(*action.equipment) && inventory.owns(action.item);
}
}
const char* equipmentIconClass(std::size_t equipment) {
    constexpr std::array icons{"pistol","smg","shotgun","sniper","grenade","molotov","stake","fists","handling","sword","axe","axe","kick"};
    static_assert(icons.size()==firstSpraySlot,"Every equipment slot requires a HUD icon");
    if (spraySlot(equipment)) return "spray";
    return equipment<icons.size() ? icons[equipment] : "unconfirmed";
}
void populateActionHotbar(Rml::ElementDocument& document, const PlayerInventory& inventory) {
    std::string contents;
    const auto actions = actionShortcuts(inventory);
    for (std::size_t slot = 0; slot < actions.size(); ++slot) {
        const auto& action = actions[slot];
        contents += "<div class='action-slot " + std::string(action.name.empty() ? "empty" : action.skill ? "skill" : "item") +
            (slot == 9 ? " last" : "") + "' data-shortcut='" + std::to_string(slot) + "'><span class='action-number'>" + std::to_string(slot) + "</span>";
        if (action.name.empty()) contents += "<div class='assignment-name'>Unassigned</div>";
        else {
            const auto& id = inventory.hotbar()[slot];
            const bool owned = inventory.owns(id);
            const bool preview = action.equipment ? usesEquipmentPreview(action, inventory) : owned;
            const auto icon = action.equipment && !preview ? equipmentIconClass(*action.equipment) : "";
            const bool handOnly = !owned && action.equipment == craftedSlot && !inventory.shortcutGround(id);
            const std::string label = action.skill ? "SKILL" : owned ? "ITEM" : handOnly ? "HELD" : "GROUND";
            contents += "<span class='assignment-type'>" + label +
                "</span><div class='selection-icon " + icon + "'>" +
                (preview ? itemPreviewMarkup(id) : "") +
                "</div><div class='assignment-name'>" + Rml::StringUtilities::EncodeRml(action.name) + "</div>";
        }
        contents += "</div>";
    }
    auto* host = document.GetElementById("hotbar-slots");
    if (!host) throw std::runtime_error("Missing action hotbar host");
    host->SetInnerRML(contents);
}
void populateWeaponSelection(Rml::ElementDocument& document, const PlayerInventory& inventory, int selected) {
    auto* host = document.GetElementById("selection-slots");
    if (!host) throw std::runtime_error("Missing weapon selection host");
    const auto actions = actionShortcuts(inventory);
    std::string contents;
    int left = 0;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const auto& action = actions[i];
        const bool preview = usesEquipmentPreview(action, inventory);
        const auto icon = action.equipment && !preview ? equipmentIconClass(*action.equipment) : "";
        const bool enlarged = static_cast<int>(i) == selected;
        contents += "<div class='selection-slot" + std::string(enlarged ? " selected" : "") +
            (action.skill ? " skill" : "") + (action.name.empty() ? " empty" : "") +
            "' style='left:" + std::to_string(left) + "dp'><div class='selection-key'>" + std::to_string(i) +
            "</div><div class='selection-marker'></div><div class='selection-icon " + icon + "'>" +
            (preview ? itemPreviewMarkup(action.item) : "") + "</div><div class='selection-name'>" +
            Rml::StringUtilities::EncodeRml(action.name.empty() ? "Unassigned" : action.name) + "</div></div>";
        left += (enlarged ? 112 : 22) + 4;
    }
    host->SetInnerRML(contents);
}
} // namespace viewer
