#pragma once

#include <glm/glm.hpp>

namespace viewer {

// A Y-up free-fly camera. Imported scene coordinates are interpreted as meters.
class Camera {
public:
    enum class ViewMode { original, zoom10, zoom1 };

    void frame(glm::vec3 minimum, glm::vec3 maximum, float aspect);
    [[nodiscard]] glm::mat4 view() const;
    // Default projection is the CPU/OpenGL [-1,1] convention. Reversed uses
    // [0,1], near=1 and far=0, and must be paired with clip control.
    [[nodiscard]] glm::mat4 projection(float aspect, bool reversed = false) const;

    // Inputs are signed axes; simultaneous movement is normalized. Up is world Y.
    void move(float forward, float right, float up, float dt, bool fast);
    // Mouse offsets are in pixels. Positive dy looks up; sensitivity scales with
    // perspective magnification to keep screen motion consistent at both zooms.
    void look(float dx, float dy);
    void adjustSpeed(float multiplier);
    // Cycle through the normal, 10-degree, and 1-degree vertical fields of view.
    void cycleViewMode();

    [[nodiscard]] glm::vec3 position() const { return position_; }
    [[nodiscard]] glm::vec3 direction() const { return forward(); }
    [[nodiscard]] float speed() const { return speed_; }
    [[nodiscard]] float yawDegrees() const { return yaw_; }
    [[nodiscard]] float pitchDegrees() const { return pitch_; }
    [[nodiscard]] float rollDegrees() const { return roll_; }
    [[nodiscard]] ViewMode viewMode() const { return viewMode_; }
    void setPosition(glm::vec3 position);
    void setOrientation(float yawDegrees, float pitchDegrees);
    void setRollDegrees(float degrees);
    // A ray-oriented clone for interaction queries, including exact vertical
    // rays. Ordinary viewing controls retain their +/-89 degree pitch limits.
    [[nodiscard]] Camera aimed(glm::vec3 direction) const;

private:
    [[nodiscard]] glm::vec3 forward() const;

    glm::vec3 position_{0.0F, 3.0F, 6.0F};
    float yaw_ = -90.0F;
    float pitch_ = -20.0F;
    float roll_ = 0;
    float speed_ = 10.0F;
    float near_ = 0.1F;
    float far_ = 10000.0F;
    ViewMode viewMode_ = ViewMode::original;
    float verticalFov_ = 60.0F;
};

}  // namespace viewer
