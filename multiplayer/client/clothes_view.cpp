#include "clothes_view.hpp"
#include "character_controls.hpp"
#include "character_creation.hpp"
#include <RmlUi/Core/Elements/ElementFormControlInput.h>

namespace multiplayer {
using namespace characterControls;
namespace {
constexpr std::array<const char*, viewer::clothingSlots> names{"Head", "Face", "Upper body", "Hands", "Lower body", "Feet"};
constexpr const char* channelNames[]{"Primary", "Secondary", "Tertiary"};
constexpr const char* presets[]{"F3E8D0", "283341", "AE374C", "E57042", "EBC253", "7E9953", "329894", "5474B5"};
}

Rml::Element& ClothesView::element(const std::string& id) const { return get(document_, id); }
ClothesView::ClothesView(Rml::ElementDocument& document, CharacterCreation& creation)
    : document_(document), creation_(creation), input_(dynamic_cast<Rml::ElementFormControlInput*>(&element("clothes-color"))) {
    if (!input_) throw std::runtime_error("Missing garment color input");
    std::string tabs, palette;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto n = std::to_string(i);
        tabs += "<button id='type-" + n + "' class='clothes-type' data-slot='" + n + "'>" + names[i] + "</button>";
    }
    for (const auto* color : presets)
        palette += std::string("<button class='color-chip' data-dye='") + color + "' title='#" + color +
            "' style='background-color:#" + color + ";'></button>";
    element("clothes-types").SetInnerRML(tabs);
    element("dye-palette").SetInnerRML(palette);
    rows();
}

void ClothesView::rows() {
    // Change the list only on a category change. Preserve scroll position,
    // keyboard focus and the double-click target during a try-on.
    std::string list;
    for (const auto& style : viewer::clothingStyles) {
        if (style.slot != slot_) continue;
        const std::string id(style.id);
        list += "<button class='clothing-row' id='row-" + id + "' data-item='" + id + "'>"
            "<clothing-preview data-item='" + id + "'></clothing-preview>"
            "<span class='item-name'>" + style.name + "</span><span class='item-type'>" + style.type +
            "</span><span class='item-status' id='status-" + id + "'></span><span class='item-chips'>";
        for (int c = 0; c < style.channels(); ++c)
            list += "<span class='item-chip' id='chip-" + id + std::to_string(c) + "'></span>";
        list += "</span></button>";
    }
    element("clothes-list").SetInnerRML(list);
    element("clothes-list").SetScrollTop(0);
    for (std::size_t i = 0; i < names.size(); ++i)
        element("type-" + std::to_string(i)).SetClass("selected", std::size_t(slot_) == i);
}

bool ClothesView::valid() const {
    return !creation_.clothesTab() || !creation_.item(slot_).style || syncInput_ || bool(parseColor(input_->GetValue()));
}

void ClothesView::inspect() {
    const auto& item = creation_.item(slot_);
    const auto* style = item.style;
    if (style != lastStyle_) {
        channel_ = 0;
        syncInput_ = true;
        lastStyle_ = style;
        std::string channels;
        for (int i = 0; style && i < style->channels(); ++i) {
            const auto n = std::to_string(i);
            channels += "<button id='channel-" + n + "' class='dye-button' data-channel='" + n +
                "'><span class='dye-chip' id='dye-" + n + "'></span><span class='dye-label'>" + channelNames[i] +
                "</span><span class='dye-part'>" + std::string(style->parts[i]) + "</span></button>";
        }
        element("dye-channels").SetInnerRML(channels);
    }
    element("clothes-details").SetClass("no-selection", !style);
    text(element("clothes-title"), style ? style->name : "Nothing equipped");
    if (!style) {
        text(element("clothes-description"), "Choose an item above to try it on and edit its colors.");
        return;
    }
    const auto* worn = creation_.outfit()[slot_].style;
    const auto detail = !creation_.tryingOn() ? "Equipped" : worn ? std::string("Replaces ") + worn->name : "Empty slot";
    text(element("clothes-description"), std::string(style->type) + " / " + detail);
    text(element("equip-item"), creation_.tryingOn() ? "EQUIP" : "REMOVE");
    for (int i = 0; i < style->channels(); ++i) {
        element("channel-" + std::to_string(i)).SetClass("selected", i == channel_);
        element("dye-" + std::to_string(i)).SetProperty("background-color", hex(item.colors[i]));
    }
    const auto color = hex(item.colors[channel_]);
    element("dye-sample").SetProperty("background-color", color);
    if (syncInput_) { input_->SetValue(color); syncInput_ = false; }
    input_->SetClass("invalid", !valid());
    element("equip-item").SetPseudoClass("disabled", !valid() && creation_.tryingOn());
}

void ClothesView::refresh(bool reset) {
    // The parent also refreshes on idle frames to report painting and dialog
    // state. Leave the scrolled rows and their styles alone on those frames.
    if (!reset && !refreshPending_) return;
    refreshPending_ = false;
    auto& screen = element("character-screen");
    const bool clothes = creation_.clothesTab();
    screen.SetClass("dressing", clothes);
    screen.SetClass("trying", creation_.tryingOn());
    element("painting-tab").SetClass("selected", !clothes);
    element("clothes-tab").SetClass("selected", clothes);
    text(element("paint-hint"), clothes ? "Click to preview. Double-click or drag onto the character to equip." :
                                           "Drag to paint. Right-drag to rotate.");
    if (!clothes || !creation_.hasCharacter()) return;
    if (reset) syncInput_ = true;
    text(element("compare-clothes"), creation_.comparing() ? "SHOW PREVIEW" : "SHOW EQUIPPED");
    const auto& item = creation_.item(slot_);
    const auto* worn = creation_.outfit()[slot_].style;
    for (const auto& style : viewer::clothingStyles) {
        if (style.slot != slot_) continue;
        const std::string id(style.id);
        const bool selected = item.style == &style;
        element("row-" + id).SetClass("selected", selected);
        text(element("status-" + id), worn == &style ? "Equipped" : selected ? "Trying on" : "");
        const auto colors = creation_.choice(style).colors;
        for (int i = 0; i < style.channels(); ++i)
            element("chip-" + id + std::to_string(i)).SetProperty("background-color", hex(colors[i]));
    }
    inspect();
}

bool ClothesView::handle(Rml::Event& event) {
    refreshPending_ = true;
    const auto kind = event.GetId();
    if (kind == Rml::EventId::Change && event.GetTargetElement() == input_) {
        if (const auto color = parseColor(input_->GetValue())) creation_.recolor(slot_, channel_, *color);
        return true;
    }
    if (kind == Rml::EventId::Dragdrop && creation_.clothesTab() && event.GetTargetElement()->GetId() == "character-preview") {
        auto* row = static_cast<Rml::Element*>(event.GetParameter<void*>("drag_element", nullptr));
        if (!row || !row->IsClassSet("clothing-row")) return false;
        if (const auto* style = viewer::clothingStyle(row->GetAttribute<Rml::String>("data-item", ""))) {
            creation_.tryOn(*style);
            creation_.equip();
            syncInput_ = true;
        }
        return true;
    }
    if (kind != Rml::EventId::Click && kind != Rml::EventId::Dblclick) return false;
    for (auto* node = event.GetTargetElement(); node && node->GetId() != "character-screen"; node = node->GetParentNode()) {
        const auto& id = node->GetId();
        if (node->IsClassSet("clothing-row")) {
            if (const auto* style = viewer::clothingStyle(node->GetAttribute<Rml::String>("data-item", ""))) {
                creation_.tryOn(*style);
                if (kind == Rml::EventId::Dblclick) creation_.equip();
            }
        } else if (kind != Rml::EventId::Click) continue;
        else if (id == "painting-tab" || id == "clothes-tab") creation_.setClothesTab(id == "clothes-tab");
        else if (node->HasAttribute("data-slot")) {
            const auto slot = viewer::ClothingSlot(node->GetAttribute<int>("data-slot", 0));
            if (slot != slot_) {
                creation_.cancelPreview();
                slot_ = slot;
                rows();
            }
        } else if (id == "cancel-try") creation_.cancelPreview();
        else if (id == "compare-clothes") creation_.compare();
        else if (id == "equip-item") {
            if (!creation_.tryingOn()) creation_.remove(slot_);
            else if (valid()) creation_.equip();
        } else if (id == "restore-dyes") creation_.restoreDyes(slot_);
        else if (node->HasAttribute("data-channel")) channel_ = node->GetAttribute<int>("data-channel", 0);
        else if (node->HasAttribute("data-dye")) {
            if (const auto color = parseColor(node->GetAttribute<Rml::String>("data-dye", "")))
                creation_.recolor(slot_, channel_, *color);
        } else continue;
        syncInput_ = true;
        return true;
    }
    return false;
}
} // namespace multiplayer
