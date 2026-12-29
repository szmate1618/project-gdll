#pragma once

#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>

namespace viewer {
enum class PunchStyle : std::uint8_t { straight, leftHook, rightHook, rising };
enum class PunchOutcome : std::uint8_t { none, miss, obstacle, hit, block };
inline constexpr double punchCooldown = .5;
inline constexpr const char* punchPrompt = "Left click to punch / Right-drag sideways or up / Hold B to guard";
// Absolute units in the same pool as running. One unit is the default capacity.
inline constexpr float blockCost = .04f;
inline constexpr float punchCost(PunchStyle style) {
    return style == PunchStyle::straight ? .032f : style == PunchStyle::rising ? .055f : .045f;
}

inline const char* punchStatus(float guard,float stamina) {
    if (guard >= .8f) return "Guard raised / Release B to punch";
    return stamina < punchCost(PunchStyle::straight) ? "Low stamina / Punching adds strain" : punchPrompt;
}

inline bool punchRight(PunchStyle style, bool nextRight) {
    if (style == PunchStyle::leftHook) return false;
    if (style == PunchStyle::rightHook) return true;
    return nextRight;
}

// Only the first crossing of the threshold counts. Reserving the entire press
// prevents a cancelled gesture or a held button from firing after recovery.
class PunchDrag {
public:
    void press(bool ready) { held_ = true; armed_ = ready; travel_ = {}; }
    void release() { held_ = armed_ = false; }
    void consume() { armed_ = false; }
    bool held() const { return held_; }

    std::optional<PunchStyle> move(glm::vec2 pixels) {
        if (!armed_ || !std::isfinite(pixels.x) || !std::isfinite(pixels.y)) return {};
        travel_ += pixels; // Positive Y is up.
        if (glm::length(travel_) < 12.f) return {};
        consume();
        if (travel_.y < -std::abs(travel_.x)) return {};
        if (travel_.y > std::abs(travel_.x)) return PunchStyle::rising;
        return travel_.x > 0 ? PunchStyle::leftHook : PunchStyle::rightHook;
    }
private:
    glm::vec2 travel_{};
    bool held_ = false, armed_ = false;
};
} // namespace viewer
