#pragma once

#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace viewer {
struct VehicleConfig;

// Pairs run left then right in the chassis frame. Quarter lights are separate
// from rear door glass on estates. A byte is the fraction of total travel.
enum class VehiclePart : std::uint8_t {
    FrontLeft, FrontRight, RearLeft, RearRight, Trunk,
    LeftGlass, RightGlass, RearLeftGlass, RearRightGlass, LeftQuarter, RightQuarter,
    WindshieldLeft, WindshieldRight, BackLeft, BackRight, None
};
constexpr unsigned partIndex(VehiclePart p) { return static_cast<unsigned>(p); }
constexpr bool vehicleGlass(VehiclePart p) {
    return p >= VehiclePart::LeftGlass && p < VehiclePart::None;
}
constexpr bool vehicleSlider(VehiclePart p) {
    return vehicleGlass(p) && p < VehiclePart::WindshieldLeft;
}

struct VehiclePanels {
    std::array<std::uint8_t, partIndex(VehiclePart::WindshieldLeft)> travel{};
    std::uint16_t broken = 0;
    bool brokenPane(VehiclePart p) const {
        return vehicleGlass(p) && (broken & (1u << (partIndex(p)-partIndex(VehiclePart::LeftGlass))));
    }
    // Leave a reachable strip above the sill, even at the bottom stop.
    float slide(VehiclePart p) const {
        return vehicleSlider(p) ? .85f*travel[partIndex(p)]/255.f : 0;
    }
    bool operator==(const VehiclePanels& b) const { return broken == b.broken && travel == b.travel; }
    bool changed() const { return !(*this == VehiclePanels{}); }
};

// A trapezoid on the original shell in local metres. The top spans
// [left, right] in bottom-edge units. Depth only accommodates curved or
// simplified surfaces when selecting fragments and physical impact points.
struct VehiclePanelArea {
    VehiclePart part, hinge;
    glm::vec3 base, across, up;
    float left, right, depth;
    glm::vec3 normal() const { return glm::normalize(glm::cross(across,up)); }
    // Measure height along chassis Y in the closed frame so two
    // adjoining surfaces meet at exactly the same sill even on curved paint.
    glm::vec3 heightAxis() const { return up.y!=0 ? glm::vec3(0,1/up.y,0) : glm::vec3(0,0,1/up.z); }
    glm::vec3 point(float u, float v) const {
        return base + across*glm::mix(u,glm::mix(left,right,u),v) + up*v;
    }
    std::optional<float> intersect(glm::vec3 origin, glm::vec3 direction, float reach) const;
    bool contains(glm::vec3 point, float margin = 0) const;
};

struct VehicleHinge {
    glm::vec3 pivot{0}, axis{0}; // Unit axis points in the positive opening direction.
    float radians = 0;
};
struct VehiclePanelLayout {
    std::array<VehicleHinge,5> hinges{};
    // Pane masks precede their surrounding frames. No model data is needed on the server.
    std::vector<VehiclePanelArea> areas;
    explicit VehiclePanelLayout(const VehicleConfig& config);
    glm::mat4 hingeTransform(VehiclePart hinge, const VehiclePanels& state) const;
    // The part above the belt line, after sliding and hinging.
    VehiclePanelArea posed(const VehiclePanelArea& area, const VehiclePanels& state) const;
    // Physics contacts are on the simplified hull. Match the fitted pane in
    // chassis coordinates and reject hits on perpendicular roof/pillar faces.
    VehiclePart glassAt(glm::vec3 point, glm::vec3 normal, const VehiclePanels& state) const;
};
struct VehiclePanelHit {
    std::size_t car;
    VehiclePart part; // None for a fixed body surface in front of a panel.
    glm::vec3 point;
    float distance;
};
}
