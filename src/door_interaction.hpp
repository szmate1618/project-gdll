#pragma once

#include "camera.hpp"
#include "door_layer.hpp"
#include <optional>

namespace viewer {
class CollisionWorld;
class WindowLayer;

// Input-independent door gesture. The borrowed door layer must outlive a grab.
class DoorInteraction {
public:
    bool grabbing() const { return grab_ || sash_; }
    std::optional<std::size_t> grabbedDoor() const { return grab_ ? std::optional<std::size_t>(grab_->door) : std::nullopt; }
    std::optional<std::uint32_t> grabbedWindow() const {
        return sash_ ? std::optional<std::uint32_t>(sash_->id) : std::nullopt;
    }
    void pressWindow(const Camera& camera, WindowLayer& layer, std::uint32_t id);
    bool press(const Camera& camera, DoorLayer& doors, const CollisionWorld& world);
    void release() { grab_.reset(); sash_.reset(); }
    // Pixels, positive dy upwards: drag right/left or push forward/pull back.
    // Camera look remains active during grabs; motion also moves the grip.
    void look(Camera& camera, float dx, float dy);
    void moveMouse(float dx, float dy);
    // Call after player movement. Integrates a bounded horizontal spring force
    // as a dt-scaled impulse, including displacement from walking/strafe.
    void update(const Camera& camera, float dt);
private:
    struct Grab {
        DoorLayer* doors;
        std::size_t door;
        glm::vec3 localPoint, eyeOffset, forward, right;
        glm::vec2 drag{0}; // Horizontal/depth offset in meters.
    };
    std::optional<Grab> grab_;
    struct Sash {
        WindowLayer* layer;
        std::uint32_t id;
        glm::vec3 eye;
        float start, drag;
    };
    std::optional<Sash> sash_;
};
} // namespace viewer
