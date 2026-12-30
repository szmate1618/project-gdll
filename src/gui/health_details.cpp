#include "health_details.hpp"
#include "player_injury_animation.hpp"
#include "player_injury_arms.hpp"
#include "player_injury_movement.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
std::string percentagePoints(float fraction) {
    const auto tenths = std::lround(fraction * 1000);
    if (tenths == 0 && fraction > 0) return "&lt;0.1";
    return std::to_string(tenths / 10) + (tenths % 10 ? "." + std::to_string(tenths % 10) : "");
}
std::string woundPercentage(float fraction) { return percentagePoints(fraction) + "%"; }

namespace {
std::string row(const char* label, const std::string& value) {
    return "<div class='health-effect'>" + std::string(label) + "<span>" + value + "</span></div>";
}
std::string change(const char* label, float multiplier) {
    if (multiplier == 1) return {};
    const float difference = std::abs(multiplier - 1);
    if (difference < .0005f) return row(label, "&lt;0.1%");
    return row(label, (multiplier > 1 ? "+" : "-") + woundPercentage(difference));
}
std::string limp(const char* label, float severity) {
    if (severity <= 0) return {};
    return row(label, severity <= 1.f / 3 ? "Mild" : severity <= 2.f / 3 ? "Moderate" : "Severe");
}
std::string group(const char* title, const std::string& effects) {
    if (effects.empty()) return {};
    return "<div class='health-effect-group'>" + std::string(title) + "</div>" + effects;
}
std::string armEffects(const char* title, const PlayerInjuryArms::Arm& arm) {
    return group(title, change("Punch strength", arm.punchStrength()) +
        change("Grip strength", arm.gripStrength()) + change("Punch return time", arm.returnTimeScale()) +
        change("Block stamina cost", arm.blockStamina() / blockCost));
}
std::string duration(double hours) {
    if (hours > 9999) return "9999h+";
    const auto minutes = std::max(1L, std::lround(hours * 60));
    if (minutes < 60) return std::to_string(minutes) + "m";
    return std::to_string(minutes / 60) + "h" + (minutes % 60 ? " " + std::to_string(minutes % 60) + "m" : "");
}
} // namespace

std::string painReliefLabel(const PlayerHealth* health) {
    std::string label = "PAIN RELIEF";
    if (!health || health->painkillerDoses().empty()) return label;
    const auto count = health->painkillerDoses().size();
    if (count > 1) label += " ×" + std::to_string(count);
    return label + " · " + duration(health->painReliefHours());
}

std::string healthEffects(const PlayerHealth& health) {
    const auto movement = playerInjuryMovement(health);
    const auto legs = playerLegInjury(movement);
    const auto arms = playerInjuryArms(health);
    auto effects = group("MOVEMENT", change("Speed", movement.speed) +
        change("Forward / back accel.", movement.forwardAcceleration) +
        change("Left acceleration", movement.leftAcceleration) + change("Right acceleration", movement.rightAcceleration) +
        limp("Left limp", legs.x) + limp("Right limp", legs.y)) +
        armEffects("LEFT ARM", arms.left) + armEffects("RIGHT ARM", arms.right);
    if (effects.empty()) return "<div class='health-muted'>No movement or arm penalties</div>";
    return effects;
}

std::string healthRecovery(const PlayerHealth& health, const PlayerInjury& injury, const DayNightCycle& cycle) {
    const auto awake = health.recoveryHours(injury, cycle, false);
    const auto asleep = health.recoveryHours(injury, cycle, true);
    if (!awake || !asleep) {
        if (health.health() <= 0) return "No recovery at zero health";
        if (!(cycle.dayLengthSeconds > 0) || !std::isfinite(cycle.dayLengthSeconds)) return "Game clock paused";
        if (health.attributes().baseStats().healthRegeneration == 0) return "Regeneration disabled";
        return "Stop bleeding to estimate blood recovery";
    }
    return "<div class='health-time'>Awake <span>" + duration(*awake) +
        "</span></div><div class='health-time'>Asleep <span>" + duration(*asleep) + "</span></div>";
}

std::string healthTreatmentStatus(const PlayerInjury& injury) {
    const auto& status = injury.modifiers();
    if (injury.bodyPart() == InjuryBodyPart::None) return "Systemic · No direct treatment";
    std::string result;
    if (status.dressing == Dressing::Standard) result = "Bandaged";
    if (status.dressing == Dressing::Advanced) result = "Advanced bandage";
    if (status.splinted) result += result.empty() ? "Splinted" : " · Splinted";
    return result.empty() ? "Untreated" : result;
}
} // namespace viewer
