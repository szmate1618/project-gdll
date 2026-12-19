#include "health_view.hpp"
#include "health_details.hpp"
#include "hud.hpp"
#include "item_previews.hpp"
#include "player_medical.hpp"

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
    "Dislocation", "Fracture", "Crush", "Burn", "Blood loss", "Minor bruises", "Oxygen deprivation"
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
const PlayerInjury* selectedInjury(const std::optional<PlayerHealth>& medical, std::uint64_t selection) {
    if (!medical) return nullptr;
    const PlayerInjury* fallback = nullptr;
    for (const auto& injury : medical->injuries()) {
        if (injury.id() == selection) return &injury;
        if (!fallback || (injury.modifiers().bleeding && !fallback->modifiers().bleeding) ||
            (fallback->bodyPart() == InjuryBodyPart::None && injury.bodyPart() != InjuryBodyPart::None))
            fallback = &injury;
    }
    return fallback;
}
const char* injuryCause(InjuryCause cause) {
    switch (cause) {
    case InjuryCause::ZombieStrike: return "Zombie strike";
    case InjuryCause::ZombieGraze: return "Zombie graze";
    case InjuryCause::DogBite: return "Dog bite";
    case InjuryCause::BirdPass: return "Bird dive";
    case InjuryCause::Block: return "Blocked hit";
    case InjuryCause::HardLanding: return "Hard landing";
    case InjuryCause::SevereFall: return "Severe fall";
    case InjuryCause::Unspecified: return "";
    }
    return "";
}
std::string injuryDetails(const PlayerInjury& injury) {
    const auto location = std::find_if(body.begin(), body.end(), [&](const auto& region) {
        return region.part == injury.bodyPart();
    });
    auto flags = injuryFlags(injury);
    if (injury.cause() != InjuryCause::Unspecified)
        flags = std::string(injuryCause(injury.cause())) + " · " + (flags.empty() ? "No bleeding" : flags);
    const auto name = injuryNames.at(static_cast<std::size_t>(injury.type()));
    return "<div class='health-detail-name'>" + (location == body.end() ? std::string(name) :
        std::string(location->name) + " · " + name) + "</div><div>Damage " + woundPercentage(injury.damage()) +
        " · Pain " + woundPercentage(injury.pain()) + " · Weakness " + woundPercentage(injury.weakness()) +
        "</div><div class='health-detail-flags'>" + (flags.empty() ? "No bleeding, swelling or infection" : flags) +
        "</div><div class='health-detail-treatment'>" + healthTreatmentStatus(injury) + "</div>";
}
std::string bodyMarkup(const std::optional<PlayerHealth>& medical, std::uint64_t selected) {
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
        // Repeated clicks cycle the wounds at one location. Notes target a specific record.
        std::string select;
        if (!injuries.empty()) {
            const auto current = std::find_if(injuries.begin(), injuries.end(), [selected](const auto* injury) {
                return injury->id() == selected;
            });
            const auto* next = current == injuries.end() || current + 1 == injuries.end() ? injuries.front() : *(current + 1);
            select = " data-select='" + std::to_string(next->id()) + "'";
        }
        regions += "<img class='health-part" + std::string(injuries.empty() ? "" : " injured") +
            "' id='health-part-" + std::to_string(static_cast<int>(part.part)) + "'" + select +
            " src='health-body.png' rect='" + crop + "' data-region='" + part.name + "' style='" +
            rect(part.x, part.y, part.width, part.height) + "image-color:" + color + "' />";
        if (injuries.empty()) continue;
        std::string entries;
        int noteHeight = 28;
        for (const auto* injury : injuries) {
            const auto flags = injuryFlags(*injury);
            entries += "<div class='health-injury-entry" + std::string(injury->id() == selected ? " selected" : "") +
                "' data-select='" + std::to_string(injury->id()) + "'><div class='health-injury-type'>" +
                std::string(injuryNames.at(static_cast<std::size_t>(injury->type()))) +
                " · " + woundPercentage(injury->damage()) + " damage</div><div class='health-injury-scores'>Pain " + woundPercentage(injury->pain()) +
                " / Weakness " + woundPercentage(injury->weakness()) + "</div>" +
                (flags.empty() ? "" : "<div class='health-injury-flags'>" + flags + "</div>") + "</div>";
            noteHeight += 48 + (flags.empty() ? 0 : 14);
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
        notes += "<div class='health-injury-note'" + select + " style='" + rect(part.noteOnLeft ? 4 : 400, top, 180, noteHeight) +
            "border-color:" + color + "'><div class='health-injury-part'>" + part.name + "</div>" + entries + "</div>";
        next = top + noteHeight + 8;
    }
    std::string systemic;
    if (medical) for (const auto& injury : medical->injuries()) if (injury.bodyPart() == InjuryBodyPart::None)
        systemic += "<div class='health-systemic" + std::string(injury.id() == selected ? " selected" : "") +
            "' data-select='" + std::to_string(injury.id()) + "'>" + injuryNames.at(static_cast<std::size_t>(injury.type())) +
            " · " + woundPercentage(injury.damage()) + " damage</div>";
    return "<div style='height:" + std::to_string(std::max({454, nextNoteY[0], nextNoteY[1]})) +
        "dp'>" + links + regions + notes + "</div>" + systemic;
}
std::string treatmentDescription(Treatment treatment, const PlayerInjury* target) {
    if (target && !target->canTreat(treatment)) {
        const auto& status = target->modifiers();
        if (target->bodyPart() == InjuryBodyPart::None) return "No direct treatment";
        switch (treatment) {
        case Treatment::Bandage:
        case Treatment::AdvancedBandage: return status.dressing == Dressing::None ? "No bleeding" : "Already dressed";
        case Treatment::Painkiller: return status.painRelief ? "Pain relief applied" : "No pain";
        case Treatment::Splint: return status.splinted ? "Already splinted" : "No limb weakness to treat";
        }
    }
    switch (treatment) {
    case Treatment::Bandage: return "Stops bleeding";
    case Treatment::AdvancedBandage:
        return target ? "Stops bleeding · +" + percent(target->profile().advancedHealing - 1) + " healing speed" :
                        "Stops bleeding and speeds healing";
    case Treatment::Painkiller: return target ? "Pain −" + percent(target->profile().painRelief) : "Reduces pain";
    case Treatment::Splint: return target ? "Limb weakness −" + percent(target->profile().splintRelief) : "Reduces limb weakness";
    }
    return {};
}
std::string medicalItems(const PlayerInventory& inventory, const PlayerInjury* target, std::size_t& count) {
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
        const auto treatment = medicalTreatment(item);
        result += "<div class='health-medical-item'>" + itemPreviewMarkup(item.id()) +
            "<div class='health-medical-name'>" + encode(item.inventory().name) + " × " + std::to_string(quantity) +
            "</div><div class='health-medical-location'>" + encode(storage) + "</div>";
        if (treatment) {
            result += "<div class='health-medical-effect'>" + treatmentDescription(*treatment, target) + "</div>";
            if (target && target->canTreat(*treatment))
                result += "<button class='health-apply" + std::string(*treatment == Treatment::Bandage ? " health-bandage" : "") +
                    "' data-injury='" + std::to_string(target->id()) + "' data-supply='" + encode(item.id()) + "'>Apply</button>";
        }
        result += "</div>";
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
    for (auto* target = event.GetTargetElement(); target && target != &document_; target = target->GetParentNode()) {
        const auto select = target->GetAttribute<Rml::String>("data-select", "");
        if (!select.empty()) {
            selected_ = std::stoull(select);
            event.StopPropagation();
            return;
        }
        const auto id = target->GetAttribute<Rml::String>("data-injury", "");
        if (id.empty()) continue;
        InventoryDragAction action;
        action.kind = InventoryDragActionKind::TreatInjury;
        action.item = target->GetAttribute<Rml::String>("data-supply", "");
        action.injury = std::stoull(id);
        if (action.injury != selected_) return; // A selection changed in the same input batch.
        actions_.push_back(std::move(action));
        event.StopPropagation();
        return;
    }
}
void HealthView::reset() {
    selected_ = 0;
    actions_.clear();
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
    const auto* selected = selectedInjury(state.medical, selected_);
    selected_ = selected ? selected->id() : 0;
    markup("health-body", bodyMarkup(state.medical, selected_));
    markup("health-effects", state.medical ? healthEffects(*state.medical) : "--");
    markup("health-detail", selected ? injuryDetails(*selected) :
        state.medical ? "No wound selected" : "Medical records unavailable");
    markup("health-recovery", selected ? healthRecovery(*state.medical, *selected, state.dayNight) : "--");
    const auto rate = state.medical ? state.medical->attributes().baseStats().healthRegeneration : 0.f;
    markup("health-regeneration", state.medical ?
        std::string(selected ? "Wound healing " : "Base healing ") +
        woundPercentage(rate * (selected ? static_cast<float>(selected->healingMultiplier()) : 1.f)) +
        " per game day · 2× asleep" : "");
    const auto count = state.medical ? state.medical->injuries().size() : 0;
    markup("health-injury-count", state.medical ? std::to_string(count) + (count == 1 ? " INJURY" : " INJURIES") : "--");
    markup("health-record-status", !state.medical ? "Medical records unavailable" :
        count == 0 ? "No recorded injuries" : "Select an injury note or click an injured region to cycle through its wounds.");
    markup("health-bleeding", state.medical && state.medical->bleeding() ?
        "Blood loss " + woundPercentage(static_cast<float>(state.medical->bloodLossPerHour())) + " per game hour" : "");
    const bool available = state.health.value_or(0) > 0 && state.medical && state.medical->health() > 0 &&
        !inventory.held() && !state.handInventoryActive && !state.sleepPlan.inSleepSession(state.localPlayer);
    std::size_t itemCount = 0;
    markup("health-medical-items", medicalItems(inventory, available ? selected : nullptr, itemCount));
    markup("health-medical-count", std::to_string(itemCount) + (itemCount == 1 ? " ITEM" : " ITEMS"));
}
} // namespace viewer
