#include "camera.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
namespace {

float validAspect(float aspect) {
    return std::isfinite(aspect) && aspect > 0.0F ? aspect : 1.0F;
}

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

}  // namespace

void Camera::setPosition(glm::vec3 position) {
    if (!finite(position)) throw std::invalid_argument("Camera position must be finite");
    position_ = position;
}

void Camera::setOrientation(float yawDegrees, float pitchDegrees) {
    if (!std::isfinite(yawDegrees) || !std::isfinite(pitchDegrees))
        throw std::invalid_argument("Camera orientation must be finite");
    yaw_ = std::remainder(yawDegrees, 360.0f);
    pitch_ = std::clamp(pitchDegrees, -89.0f, 89.0f);
}
void Camera::setRollDegrees(float degrees) {
    if (!std::isfinite(degrees)) throw std::invalid_argument("Camera roll must be finite");
    roll_ = std::remainder(degrees, 360.f);
}

Camera Camera::aimed(glm::vec3 direction) const {
    const auto length = glm::length(direction);
    if (!finite(direction) || !std::isfinite(length) || length < 1e-6f)
        throw std::invalid_argument("Interaction direction must be finite and nonzero");
    auto result = *this;
    direction /= length;
    result.yaw_ = glm::degrees(std::atan2(direction.z,direction.x));
    result.pitch_ = glm::degrees(std::atan2(direction.y,glm::length(glm::vec2(direction.x,direction.z))));
    return result;
}

glm::vec3 Camera::forward() const {
    const float yaw = glm::radians(yaw_);
    const float pitch = glm::radians(pitch_);
    return glm::normalize(glm::vec3{std::cos(yaw) * std::cos(pitch),
                                    std::sin(pitch), std::sin(yaw) * std::cos(pitch)});
}

void Camera::frame(glm::vec3 minimum, glm::vec3 maximum, float aspect) {
    if (!finite(minimum) || !finite(maximum) ||
        glm::any(glm::greaterThan(minimum, maximum))) {
        throw std::invalid_argument("Cannot frame invalid model bounds");
    }

    const glm::vec3 halfExtent = (maximum - minimum) * 0.5F;
    const glm::vec3 center = minimum + halfExtent;
    const float radius = std::max(glm::length(halfExtent), 0.5F);
    const float halfVertical = glm::radians(verticalFov_) * 0.5F;
    const float halfHorizontal = std::atan(std::tan(halfVertical) * validAspect(aspect));
    const float distance = 1.2F * radius / std::sin(std::min(halfVertical, halfHorizontal));

    // Fitting the enclosing sphere also fits all corners of an arbitrarily offset
    // model. The margin keeps the model clear of the initial window edges.
    const glm::vec3 direction = glm::normalize(glm::vec3{-1.0F, -0.75F, -1.0F});
    position_ = center - direction * distance;
    yaw_ = glm::degrees(std::atan2(direction.z, direction.x));
    pitch_ = glm::degrees(std::asin(direction.y));
    far_ = std::max(10000.0F, distance + radius * 4.0F);
    speed_ = std::clamp(radius * 0.45F, 1.0F, 5000.0F);
}

glm::mat4 Camera::view() const {
    // Adding a unit direction to a distant float position loses aim precision.
    // Build rotation at the origin, then translate using that same float basis.
    auto view = glm::lookAt(glm::vec3(0), forward(), glm::vec3(0, 1, 0));
    if (roll_ != 0) view = glm::rotate(glm::mat4(1), glm::radians(roll_), glm::vec3(0, 0, 1)) * view;
    const glm::dvec3 eye(position_);
    for (int row = 0; row < 3; ++row) {
        const glm::dvec3 axis(view[0][row], view[1][row], view[2][row]);
        view[3][row] = static_cast<float>(-glm::dot(axis, eye));
    }
    return view;
}

glm::mat4 Camera::projection(float aspect, bool reversed) const {
    // Scope views need depth precision for millimeter-scale facial surfaces at
    // tens/hundreds of meters. A 10 cm near plane spends that precision on
    // nearby geometry even through the 1-degree sight. Keep walking's close
    // visibility, but use 1 m and 10 m near planes for the two distance views.
    const float near = viewMode_ == ViewMode::zoom1 ? 10.0F :
        viewMode_ == ViewMode::zoom10 ? 1.0F : near_;
    if (reversed)
        return glm::perspectiveRH_ZO(glm::radians(verticalFov_), validAspect(aspect), far_, near);
    return glm::perspective(glm::radians(verticalFov_), validAspect(aspect), near, far_);
}

void Camera::cycleViewMode() {
    switch (viewMode_) {
        case ViewMode::original:
            viewMode_ = ViewMode::zoom10;
            verticalFov_ = 10.0F;
            break;
        case ViewMode::zoom10:
            viewMode_ = ViewMode::zoom1;
            verticalFov_ = 1.0F;
            break;
        case ViewMode::zoom1:
            viewMode_ = ViewMode::original;
            verticalFov_ = 60.0F;
            break;
    }
}

void Camera::move(float forwardInput, float rightInput, float upInput, float dt, bool fast) {
    if (!std::isfinite(dt) || dt <= 0.0F || !std::isfinite(forwardInput) ||
        !std::isfinite(rightInput) || !std::isfinite(upInput)) {
        return;
    }
    const glm::vec3 forwardDirection = forward();
    const glm::vec3 rightDirection = glm::normalize(
        glm::cross(forwardDirection, glm::vec3{0.0F, 1.0F, 0.0F}));
    glm::vec3 movement = forwardDirection * forwardInput + rightDirection * rightInput +
                         glm::vec3{0.0F, upInput, 0.0F};
    const float length = glm::length(movement);
    if (length > 1.0F) {
        movement /= length;
    }
    position_ += movement * speed_ * dt * (fast ? 4.0F : 1.0F);
}

void Camera::look(float dx, float dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) {
        return;
    }
    // Match mouse motion on screen across zoom levels: perspective magnification
    // is proportional to 1 / tan(FOV / 2). Normal view keeps its original speed.
    const float degreesPerPixel = 0.1F * std::tan(glm::radians(verticalFov_ * 0.5F)) /
        std::tan(glm::radians(60.0F * 0.5F));
    yaw_ = std::remainder(yaw_ + dx * degreesPerPixel, 360.0F);
    pitch_ = std::clamp(pitch_ + dy * degreesPerPixel, -89.0F, 89.0F);
}

void Camera::adjustSpeed(float multiplier) {
    if (std::isfinite(multiplier) && multiplier > 0.0F) {
        speed_ = std::clamp(speed_ * multiplier, 0.1F, 100000.0F);
    }
}

}  // namespace viewer
