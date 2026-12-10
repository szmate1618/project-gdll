#include "health_view.hpp"
#include "hud.hpp"
#include "item_previews.hpp"
#include "inventory/player_inventory.hpp"

#include <RmlUi/Core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace viewer {
namespace {
struct BodyRegion {
    InjuryBodyPart part;
    const char* name;
    int x, y, width, height;
    bool noteOnLeft;
};
// Front view in design dp, in the same row order as gui/health-body.svg.
// The player's right appears on the viewer's left.
constexpr std::array<BodyRegion, 29> body{{
    {InjuryBodyPart::Head, "Head", 268, 0, 44, 54, true},
    {InjuryBodyPart::Neck, "Neck", 270, 49, 40, 21, false},
    {InjuryBodyPart::RightShoulder, "Right shoulder", 233, 68, 29, 34, true},
    {InjuryBodyPart::LeftShoulder, "Left shoulder", 318, 68, 29, 34, false},
    {InjuryBodyPart::UpperTorso, "Upper torso", 250, 66, 80, 67, false},
    {InjuryBodyPart::RightUpperArm, "Right upper arm", 226, 99, 26, 45, true},
    {InjuryBodyPart::LeftUpperArm, "Left upper arm", 328, 99, 26, 45, false},
    {InjuryBodyPart::LowerTorso, "Lower torso", 258, 129, 64, 51, true},
    {InjuryBodyPart::RightElbow, "Right elbow", 224, 141, 19, 17, true},
    {InjuryBodyPart::LeftElbow, "Left elbow", 337, 141, 19, 17, false},
    {InjuryBodyPart::RightForearm, "Right forearm", 216, 154, 26, 49, true},
    {InjuryBodyPart::LeftForearm, "Left forearm", 338, 154, 26, 49, false},
    {InjuryBodyPart::Pelvis, "Pelvis", 256, 176, 68, 42, false},
    {InjuryBodyPart::RightWrist, "Right wrist", 213, 200, 15, 14, true},
    {InjuryBodyPart::LeftWrist, "Left wrist", 352, 200, 15, 14, false},
    {InjuryBodyPart::RightHip, "Right hip", 248, 182, 30, 40, true},
    {InjuryBodyPart::LeftHip, "Left hip", 302, 182, 30, 40, false},
    {InjuryBodyPart::RightHand, "Right hand", 202, 211, 25, 34, true},
    {InjuryBodyPart::LeftHand, "Left hand", 353, 211, 25, 34, false},
    {InjuryBodyPart::RightUpperLeg, "Right upper leg", 248, 217, 39, 82, true},
    {InjuryBodyPart::LeftUpperLeg, "Left upper leg", 293, 217, 39, 82, false},
    {InjuryBodyPart::RightKnee, "Right knee", 257, 300, 23, 22, true},
    {InjuryBodyPart::LeftKnee, "Left knee", 300, 300, 23, 22, false},
    {InjuryBodyPart::RightLowerLeg, "Right lower leg", 256, 321, 27, 76, true},
    {InjuryBodyPart::LeftLowerLeg, "Left lower leg", 297, 321, 27, 76, false},
    {InjuryBodyPart::RightAnkle, "Right ankle", 261, 398, 17, 15, true},
    {InjuryBodyPart::LeftAnkle, "Left ankle", 302, 398, 17, 15, false},
    {InjuryBodyPart::RightFoot, "Right foot", 248, 412, 31, 22, true},
    {InjuryBodyPart::LeftFoot, "Left foot", 301, 412, 31, 22, false}
}};
static_assert(body.size() == static_cast<std::size_t>(InjuryBodyPart::None));
constexpr std::array<const char*, static_cast<std::size_t>(InjuryType::Count)> injuryNames{
    "Cut", "Abrasion", "Puncture", "Bruise", "Blunt trauma", "Sprain", "Strain",
    "Dislocation", "Fracture", "Crush", "Burn", "Blood loss", "Minor bruises"
};

std::string encode(const std::string& text) { return Rml::StringUtilities::EncodeRml(text); }
std::string percent(float value) {
    std::ostringstream result;
    result.imbue(std::locale::classic());
    result << std::fixed << std::setprecision(0) << std::round(static_cast<double>(value) * 100) << '%';
    return result.str();
}
std::string rect(int x, int y, int width, int height) {
    return "left:" + std::to_string(x) + "dp;top:" + std::to_string(y) + "dp;width:" +
        std::to_string(width) + "dp;height:" + std::to_string(height) + "dp;";
}
std::string injuryFlags(const PlayerInjury& injury) {
    std::string flags;
    for (const auto& condition : {std::pair{injury.modifiers().bleeding, "Bleeding"},
                                  std::pair{injury.modifiers().swelling, "Swelling"},
                                  std::pair{injury.modifiers().infected, "Infected"}}) {
        if (!condition.first) continue;
        if (!flags.empty()) flags += " / ";
        flags += condition.second;
    }
    return flags;
}
// A display scale only: keep even painless records visible. Conditions provide
// a minimum tint; this does not assign damage or medical effects to injury types.
float severity(const PlayerInjury& injury) {
    return std::max({.15f, injury.pain(), injury.weakness(),
        injury.modifiers().bleeding || injury.modifiers().swelling ? .5f : 0.f,
        injury.modifiers().infected ? .75f : 0.f});
}
std::string injuryColor(float score) {
    constexpr std::array<int, 3> green{89, 196, 156}, yellow{231, 205, 101}, red{236, 105, 98};
    const auto& start = score < .5f ? green : yellow;
    const auto& end = score < .5f ? yellow : red;
    const float amount = score < .5f ? score * 2 : (score - .5f) * 2;
    std::string result = "rgb(";
    for (std::size_t i = 0; i < 3; ++i) {
        if (i) result += ",";
        result += std::to_string(static_cast<int>(std::round(start[i] + (end[i] - start[i]) * amount)));
    }
    return result + ")";
}
std::string stat(const char* label, std::optional<float> value, const char* color) {
    const bool known = value && std::isfinite(*value);
    return "<div class='health-stat'><div class='health-stat-label'>" + std::string(label) +
        "</div><div class='health-stat-value' style='color:" + color + "'>" +
        (known ? percent(*value) : "--") + "</div><div class='health-stat-track'>"
        "<div class='health-stat-fill' style='background-color:" + color + ";width:" +
        (known ? std::to_string(std::clamp(*value, 0.f, 1.f) * 100) : "0") + "%'></div></div></div>";
}
std::string bodyMarkup(const std::optional<PlayerHealth>& medical, bool canBandage) {
    std::string regions, notes, links;
    std::array<int, 2> nextNoteY{};
    for (std::size_t i = 0; i < body.size(); ++i) {
        const auto& part = body[i];
        std::vector<const PlayerInjury*> injuries;
        float score = 0;
        if (medical) for (const auto& injury : medical->injuries()) {
            if (injury.bodyPart() != part.part) continue;
            injuries.push_back(&injury);
            score = std::max(score, severity(injury));
        }
        const auto color = medical ? injuryColor(score) : "#f5f6f24d";
        // A single 3x atlas keeps curved outlines smooth without a live SVG renderer.
        const auto crop = std::to_string(i % 5 * 360) + " " + std::to_string(i / 5 * 300) + " " +
            std::to_string(part.width * 3) + " " + std::to_string(part.height * 3);
        regions += "<img class='health-part' id='health-part-" + std::to_string(static_cast<int>(part.part)) +
            "' src='health-body.png' rect='" + crop + "' data-region='" + part.name + "' style='" +
            rect(part.x, part.y, part.width, part.height) + "image-color:" + color + "' />";
        if (injuries.empty()) continue;
        std::string entries;
        int noteHeight = 28;
        for (const auto* injury : injuries) {
            const auto flags = injuryFlags(*injury);
            entries += "<div class='health-injury-entry'><div class='health-injury-type'>" +
                std::string(injuryNames.at(static_cast<std::size_t>(injury->type()))) +
                " · " + percent(injury->damage()) + " damage</div><div class='health-injury-scores'>Pain " + percent(injury->pain()) +
                " / Weakness " + percent(injury->weakness()) + "</div>" +
                (flags.empty() ? "" : "<div class='health-injury-flags'>" + flags + "</div>") +
                (canBandage && injury->modifiers().bleeding ?
                    "<button class='health-bandage' data-injury='" + std::to_string(injury->id()) + "'>Apply bandage</button>" : "") + "</div>";
            noteHeight += 52 + (flags.empty() ? 0 : 14) + (canBandage && injury->modifiers().bleeding ? 28 : 0);
        }
        auto& next = nextNoteY[part.noteOnLeft ? 0 : 1];
        const int top = std::max(next, std::min(part.y, 454 - noteHeight));
        const int edge = part.noteOnLeft ? 192 : 394;
        const int anchor = part.y + part.height / 2;
        // Route a short elbow from each note back to its anatomical location.
        const auto link = [&](int x, int y, int width, int height) {
            links += "<div class='health-injury-link' style='" + rect(x, y, width, height) + "'></div>";
        };
        link(part.noteOnLeft ? edge : part.x + part.width, anchor,
            part.noteOnLeft ? part.x - edge : edge - part.x - part.width, 1);
        link(edge, std::min(anchor, top + 12), 1, std::abs(anchor - top - 12) + 1);
        link(part.noteOnLeft ? 184 : edge, top + 12, part.noteOnLeft ? edge - 184 : 400 - edge, 1);
        notes += "<div class='health-injury-note' style='" + rect(part.noteOnLeft ? 4 : 400, top, 180, noteHeight) +
            "border-color:" + color + "'><div class='health-injury-part'>" + part.name + "</div>" + entries + "</div>";
        next = top + noteHeight + 8;
    }
    std::string systemic;
    if (medical) for (const auto& injury : medical->injuries()) if (injury.bodyPart() == InjuryBodyPart::None)
        systemic += "<div class='health-systemic'>" + std::string(injuryNames.at(static_cast<std::size_t>(injury.type()))) +
            " · " + percent(injury.damage()) + " damage</div>";
    return "<div style='height:" + std::to_string(std::max({454, nextNoteY[0], nextNoteY[1]})) +
        "dp'>" + links + regions + notes + "</div>" + systemic;
}
std::string medicalItems(const PlayerInventory& inventory, std::size_t& count) {
    std::string result;
    count = 0;
    for (const auto& match : inventory.findByTag("medical")) {
        const auto& item = *match.item;
        const auto quantity = item.inventory().stackable ? inventory.quantity(item.id()) : 1;
        if (quantity <= 0) continue;
        ++count;
        const auto& location = match.location;
        std::string storage = "In hand";
        if (location.placement) {
            const auto& reference = location.placement->storage;
            storage = "Body storage";
            for (const auto& equipment : inventory.storage().equipment)
                for (const auto& slot : equipment.slots)
                    if (bodyStorageReference(equipment.id, slot.id) == reference)
                        storage = equipment.name + " / " + slot.name;
            if (const auto& backpack = inventory.storage().backpack) {
                if (reference == backpackStorageReference(backpack->id)) storage = backpack->name + " / Main";
                for (const auto& slot : backpack->slots)
                    if (backpackStorageReference(backpack->id, slot.id) == reference)
                        storage = backpack->name + " / " + slot.name;
            }
        }
        result += "<div class='health-medical-item'>" + itemPreviewMarkup(item.id()) +
            "<div class='health-medical-name'>" + encode(item.inventory().name) + " × " + std::to_string(quantity) +
            "</div><div class='health-medical-location'>" + encode(storage) + "</div></div>";
    }
    return count ? result : "<div class='health-empty'>No medical supplies carried.</div>";
}
} // namespace

HealthView::HealthView(Rml::ElementDocument& document) : document_(document) {
    for (const auto* event : {"click", "mouseover", "mouseout"}) document_.AddEventListener(event, this);
}
HealthView::~HealthView() {
    for (const auto* event : {"click", "mouseover", "mouseout"}) document_.RemoveEventListener(event, this);
}
void HealthView::ProcessEvent(Rml::Event& event) {
    if (event.GetId() != Rml::EventId::Click) {
        const auto region = event.GetTargetElement()->GetAttribute<Rml::String>("data-region", "");
        if (!region.empty()) markup("health-region", event.GetId() == Rml::EventId::Mouseover ? region : "Front view");
        return;
    }
    if (bandageItem_.empty()) return;
    for (auto* target = event.GetTargetElement(); target && target != &document_; target = target->GetParentNode()) {
        const auto id = target->GetAttribute<Rml::String>("data-injury", "");
        if (id.empty()) continue;
        InventoryDragAction action;
        action.kind = InventoryDragActionKind::ApplyBandage;
        action.item = bandageItem_;
        action.injury = std::stoull(id);
        actions_.push_back(std::move(action));
        event.StopPropagation();
        return;
    }
}
std::vector<InventoryDragAction> HealthView::takeActions() {
    std::vector<InventoryDragAction> result;
    result.swap(actions_);
    return result;
}
void HealthView::markup(const char* id, const std::string& value) {
    auto [entry, inserted] = contents_.emplace(id, value);
    if (!inserted && entry->second == value) return;
    auto* element = document_.GetElementById(id);
    if (!element) throw std::runtime_error(std::string("Missing health element: ") + id);
    element->SetInnerRML(value);
    entry->second = value;
}

void HealthView::update(const HudState& state, const PlayerInventory& inventory) {
    markup("health-stats", stat("HEALTH", state.health ? std::optional<float>(*state.health / PlayerAttributes::defaults.health) : std::nullopt, "#59c49c") +
        stat("STAMINA", state.stamina, "#65a9e7") + stat("STRAIN", state.strain, "#ec6962") +
        stat("WEARINESS", state.weariness, "#e7cd65") +
        stat("PAIN TOLERANCE", state.medical ? std::optional<float>(state.medical->attributes().baseStats().painTolerance) : std::nullopt, "#f5f6f2"));
    bandageItem_.clear();
    if (state.health.value_or(0) > 0 && !inventory.held() && !state.handInventoryActive &&
        !state.sleepPlan.inSleepSession(state.localPlayer))
        for (const auto& match : inventory.findByTag("bandage"))
            if (match.item->inventory().type == "medical" && inventory.quantity(match.item->id()) > 0) {
                bandageItem_ = match.item->id(); break;
            }
    markup("health-body", bodyMarkup(state.medical, !bandageItem_.empty()));
    const auto count = state.medical ? state.medical->injuries().size() : 0;
    markup("health-injury-count", state.medical ? std::to_string(count) + (count == 1 ? " INJURY" : " INJURIES") : "--");
    markup("health-record-status", !state.medical ? "Medical records unavailable" :
        count == 0 ? "No recorded injuries" : "Base health regeneration: " + percent(state.medical->attributes().baseStats().healthRegeneration) + " per day; 2× asleep");
    std::size_t itemCount = 0;
    markup("health-medical-items", medicalItems(inventory, itemCount));
    markup("health-medical-count", std::to_string(itemCount) + (itemCount == 1 ? " ITEM" : " ITEMS"));
}
} // namespace viewer
