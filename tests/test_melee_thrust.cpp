#include "melee_thrust.hpp"
#include "sword_melee.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void near(float actual, float expected, float tolerance, const char* message) {
    require(std::abs(actual - expected) < tolerance, message);
}
glm::vec3 point(const viewer::MeleeSwingSample& sample, glm::vec3 local = {}) {
    return glm::vec3(sample.transform * glm::vec4(local, 1));
}
void forwardStroke() {
    const auto rest = viewer::sampleMeleeThrust(0);
    for (int column = 0; column < 4; ++column)
        require(glm::length(rest.transform[column] - viewer::swordRestPose()[column]) < 1e-6f,
            "Thrust windup must begin at the rendered guard pose");
    const auto ready = viewer::sampleMeleeThrust(viewer::swordWindupSeconds);
    const auto extended = viewer::sampleMeleeThrust(viewer::swordWindupSeconds + viewer::swordCutSeconds);
    near(glm::distance(point(ready), point(extended)), .48f, 1e-6f,
        "A thrust must extend the hands through a bounded forward stroke");
    for (int step = 0; step <= 40; ++step) {
        const auto motion = viewer::sampleMeleeThrust(viewer::swordWindupSeconds + viewer::swordCutSeconds * step / 40);
        const auto grip = point(motion), tip = point(motion, {0, 1.5f, 0});
        require(std::abs(grip.x) < 1e-6f && std::abs(grip.y + .06f) < 1e-6f &&
                grip.z <= -.2799f && grip.z >= -.7601f,
            "The thrust must extend along aim rather than sweeping across the screen");
        require(glm::distance(tip - grip, glm::vec3(0, 0, -1.5f)) < 1e-6f,
            "The held model's long axis must point along aim throughout the thrust");
        near(glm::determinant(glm::mat3(motion.transform)), 1, 1e-6f,
            "Thrusting must preserve the held object's rigid shape");
        require(glm::length(motion.angularVelocity) == 0,
            "A straight thrust must not invent rotational contact velocity");
    }
    require(glm::length(ready.gripVelocity) == 0 && glm::length(extended.gripVelocity) < 1e-5f &&
            glm::length(viewer::sampleMeleeThrust(.04f).gripVelocity) == 0 &&
            glm::length(viewer::sampleMeleeThrust(viewer::swordDurationSeconds).gripVelocity) == 0,
        "Windup, stroke endpoints and recovery must not publish damaging velocity");
}
void contactVelocity() {
    const auto world = glm::translate(glm::mat4(1), {4, 2, -3}) *
        glm::rotate(glm::mat4(1), .9f, glm::normalize(glm::vec3(1, 2, 3)));
    constexpr float delta = .0001f;
    for (const float rate : {.4f, 1.f, 2.5f}) for (const float progress : {.1f, .3f, .5f, .8f}) {
        const float elapsed = viewer::swordWindupSeconds + progress * viewer::swordCutSeconds;
        const auto motion = viewer::sampleMeleeThrust(elapsed, rate).transformed(world);
        const auto before = viewer::sampleMeleeThrust(elapsed - delta * rate).transformed(world);
        const auto after = viewer::sampleMeleeThrust(elapsed + delta * rate).transformed(world);
        for (const glm::vec3 local : {glm::vec3(0), {.1f, 1.5f, -.05f}}) {
            const auto measured = (point(after, local) - point(before, local)) / (2 * delta);
            require(glm::distance(motion.velocityAt(point(motion, local)), measured) < .006f,
                "Thrust impact velocity must match the rendered weapon in real seconds under any aim");
        }
    }
}
void massAndStrength() {
    const float middle = viewer::swordWindupSeconds + viewer::swordCutSeconds * .5f;
    const float referenceRate = viewer::meleeThrustPlaybackRate(1.25f);
    const auto reference = viewer::sampleMeleeThrust(middle, referenceRate);
    near(glm::length(reference.gripVelocity), 4, 1e-6f,
        "The default player must reach the reference weapon's calibrated peak speed");
    require(viewer::meleeThrustPlaybackRate(.01f) > referenceRate &&
            viewer::meleeThrustPlaybackRate(30) < referenceRate &&
            viewer::meleeThrustPlaybackRate(30000) < viewer::meleeThrustPlaybackRate(30),
        "Heavy objects must slow a thrust without an artificial minimum speed");
    require(glm::length(viewer::sampleMeleeThrust(middle, viewer::meleeThrustPlaybackRate(.00001f)).gripVelocity) < 4.77f,
        "The effective arm mass must bound the speed of very light items");
    const auto weak = viewer::sampleMeleeThrust(middle, viewer::meleeThrustPlaybackRate(1.25f, .5f));
    const auto strong = viewer::sampleMeleeThrust(middle, viewer::meleeThrustPlaybackRate(1.25f, 2));
    const auto impact = viewer::meleeThrustImpact(reference, 1.25f, {}, {0, 0, -1});
    const auto weakImpact = viewer::meleeThrustImpact(weak, 1.25f, {}, {0, 0, -1});
    const auto strongImpact = viewer::meleeThrustImpact(strong, 1.25f, {}, {0, 0, -1});
    near(weakImpact.energyJoules, impact.energyJoules * .5f, 1e-5f,
        "Half upper-body muscle mass must supply half the thrust work budget");
    near(strongImpact.energyJoules, impact.energyJoules * 2, 1e-5f,
        "Double upper-body muscle mass must supply double the thrust work budget");
    near(viewer::meleeThrustPlaybackRate(1.25f, 100), viewer::meleeThrustPlaybackRate(1.25f, 2), 1e-6f,
        "Thrust strength must respect the player attribute limits");
    for (const float mass : {.01f, 1.25f, 30.f, 30000.f}) {
        const auto sample = viewer::sampleMeleeThrust(middle, viewer::meleeThrustPlaybackRate(mass));
        const auto contact = viewer::meleeThrustImpact(sample, mass, {}, {0, 0, -1});
        const float kineticEnergy = .5f * mass * glm::dot(sample.gripVelocity, sample.gripVelocity);
        require(contact.energyJoules > 0 && contact.energyJoules < kineticEnergy,
            "Finite-target collision energy must stay below the stationary-target weapon kinetic energy");
    }
}
void relativeImpact() {
    const auto motion = viewer::sampleMeleeThrust(viewer::swordWindupSeconds + viewer::swordCutSeconds * .5f, 2);
    const auto impact = viewer::meleeThrustImpact(motion, 2, {}, {0, 0, -1});
    near(impact.effectiveMassKg, 5.f / 3, 1e-6f,
        "A translating weapon must use its reduced mass against the finite target");
    near(impact.damage, viewer::bluntDamageFromEnergy(impact.energyJoules), 1e-6f,
        "Thrusts must retain the existing collision-energy damage calibration");
    require(viewer::meleeThrustImpact(motion, 2, {}, {0, 0, 1}).damage == 0 &&
            viewer::meleeThrustImpact(motion, 2, -motion.gripVelocity, {0, 0, -1}).damage == 0 &&
            viewer::meleeThrustImpact({}, 2, {}, {0, 0, -1}).damage == 0,
        "Separating, co-moving and stationary contacts must not deal thrust damage");
    const auto advancing = viewer::meleeThrustImpact(motion, 2, {0, 0, -2}, {0, 0, -1});
    require(advancing.damage > impact.damage &&
            viewer::meleeThrustImpact(motion, 2, {}, glm::normalize(glm::vec3(1, 0, -1))).damage < impact.damage,
        "Player/target relative motion and contact angle must affect thrust damage");
    const auto world = glm::translate(glm::mat4(1), {4, 2, -3}) *
        glm::rotate(glm::mat4(1), .9f, glm::normalize(glm::vec3(1, 2, 3)));
    const auto rotated = viewer::meleeThrustImpact(motion.transformed(world), 2,
        glm::mat3(world) * glm::vec3(0, 0, -2), glm::mat3(world) * glm::vec3(0, 0, -1));
    near(rotated.energyJoules, advancing.energyJoules, 1e-5f,
        "Aiming and translating the player must not alter the same relative collision energy");
    require(viewer::meleeThrustImpact(motion, 0, {}, {0, 0, -1}).damage == 0 &&
            viewer::meleeThrustImpact(motion, 2, {}, {}).damage == 0 &&
            viewer::meleeThrustImpact(motion, 2, {std::numeric_limits<float>::infinity(), 0, 0}, {0, 0, -1}).damage == 0,
        "Invalid physical contacts must not produce damage");
}
}
int main() {
    try {
        forwardStroke(); contactVelocity(); massAndStrength(); relativeImpact();
        std::cout << "Melee thrust motion, work budget and contact energy checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
