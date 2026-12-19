#include "fps_controller.hpp"
#include "collision_world.hpp"
#include "player_equipment_load.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
glm::vec3 FPSController::swim(float dt, const FPSInput& input, float surface, glm::vec2 current) {
    const float yaw = glm::radians(input.yawDegrees);
    const float pitch = glm::radians(std::clamp(input.pitchDegrees, -89.f, 89.f));
    const glm::vec2 forward(std::cos(yaw),std::sin(yaw));
    const glm::vec2 right(-forward.y,forward.x);
    const float error = surface + .18f - eyePosition().y;
    const bool submerged = error > .27f;
    // At the surface, allow looking a little down without initiating a dive.
    const bool pitchStroke = submerged || (input.forward * std::sin(pitch) < -.45f);
    const float vertical = input.jump || input.crouch ? float(input.jump)-float(input.crouch) :
        pitchStroke ? input.forward * std::sin(pitch) : 0;
    auto horizontal = forward * (input.forward * (pitchStroke ? std::cos(pitch) : 1.f)) + right * input.right;
    const float effort = std::sqrt(glm::dot(horizontal,horizontal)+vertical*vertical);
    const float scale = 1/std::max(1.f,effort);
    movementIntent_ = horizontal * scale;

    const float load = playerEquipmentPenalties(equipmentMassKg_,attributes_.lowerBodyMuscleMass()).movement;
    const float stroke = injuryMovement_.stroke * injuryMovement_.speed * (1-.55f*exertion_.exhaustion());
    const float speed = (submerged ? .9f : 1.2f) * (input.run ? 1.6f : 1.f) * stroke * (1-load);
    const auto target = current + speed * movementIntent_;
    horizontalVelocity_ += (target-horizontalVelocity_) * (1-std::exp(-4.f*dt));

    // Limit ascent above the waterline even with Space held. Heavy equipment
    // can overwhelm passive flotation. Active strokes can still counter it.
    const float sinking = std::clamp((load-.13f)*4.f,0.f,1.3f);
    const float rise = std::clamp(4*error,-1.5f,.56f);
    float desired = rise - sinking;
    if (vertical < -.01f) desired = speed*vertical*scale - sinking;
    if (vertical > .01f) desired = std::min(5*error, .56f + speed*vertical*scale - sinking);
    verticalVelocity_ += (desired-verticalVelocity_) * (1-std::exp(-7.f*dt));

    auto costs = config_.exertion;
    costs.runningDrain *= (input.run ? 1.45f : .45f) * (1+2*load);
    exertion_.advance(dt,effort > .01f,.55f,costs,attributes_.baseStats());
    return {horizontalVelocity_.x,0,horizontalVelocity_.y};
}

bool FPSController::mouthSubmerged(const CollisionWorld& world) const {
    return world.water().immersion(eyePosition() - glm::vec3(0,.09f,0)) > 0;
}

void FPSController::breathe(float dt, const FPSInput& input, const CollisionWorld& world) {
    if (!mouthSubmerged(world)) {
        water_.breath = std::min(PlayerWater::fullBreath,water_.breath + 4*dt);
        water_.distress = 0;
        return;
    }
    const bool effort = input.run && (input.forward || input.right || input.jump || input.crouch);
    water_.breath = std::max(0.f, water_.breath - dt*(1 + .5f*effort + .5f*exertion_.exhaustion()));
    if (water_.breath > 0) return;
    water_.distress += dt;
    if (water_.distress >= 1) {
        drowningDamage_ += .10f;
        water_.distress -= 1;
    }
}
}
