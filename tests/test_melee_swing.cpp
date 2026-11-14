#include "melee_swing.hpp"
#include "sword_melee.hpp"
#include "crafted_swing.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
glm::vec3 point(const viewer::MeleeSwingSample& sample, glm::vec3 local) {
    return glm::vec3(sample.transform * glm::vec4(local, 1));
}
void armArc() {
    const glm::vec3 pivot(0, -.06f, 0);
    for (glm::vec2 direction : {glm::vec2(-1, 0), {1, 0}, {0, -1}, {0, 1},
            {-1, -1}, {-1, 1}, {1, -1}, {1, 1}}) {
        direction = glm::normalize(direction);
        const auto start = viewer::sampleMeleeSwing(direction, viewer::swordWindupSeconds);
        const auto end = viewer::sampleMeleeSwing(direction, viewer::swordWindupSeconds + viewer::swordCutSeconds);
        require(glm::distance(point(start, {}), point(end, {})) > 1.2f,
                "The hands must cross the body instead of rotating a weapon at a fixed grip");
        require(point(start, {}).z < -.2f && point(end, {}).z < -.2f,
                "The hands must remain ahead of the torso at both cut endpoints");
        for (const auto& sample : {start, end}) {
            const auto blade = point(sample, {0, 1, 0}) - point(sample, {});
            require(std::abs(blade.z) < 1e-6f,
                    "The weapon must retain its 90-degree start and finish orientations");
        }
        for (int step = 0; step <= 40; ++step) {
            const float elapsed = viewer::swordWindupSeconds + viewer::swordCutSeconds * step / 40;
            const auto sample = viewer::sampleMeleeSwing(direction, elapsed);
            const float reach = glm::distance(point(sample, {}), pivot);
            require(reach >= .6799f && reach <= .7201f,
                    "A mostly extended arm must not collapse or extend beyond its reach");
            require(std::abs(glm::determinant(glm::mat3(sample.transform)) - 1) < 1e-5f,
                    "Swinging must preserve a rigid weapon frame");
        }
        const auto middle = viewer::sampleMeleeSwing(direction,
            viewer::swordWindupSeconds + viewer::swordCutSeconds * .5f);
        require(glm::distance(point(middle, {}), glm::vec3(0, -.06f, -.72f)) < 1e-6f &&
                glm::distance(point(middle, {0, 1.04f, 0}), glm::vec3(0, -.06f, -1.76f)) < 1e-5f,
                "Forward crossing must preserve existing grip height and full forward reach");
    }
}
void contactVelocity() {
    const auto world = glm::translate(glm::mat4(1), {4, 2, -3}) *
        glm::rotate(glm::mat4(1), .7f, glm::normalize(glm::vec3(1, 2, 3)));
    constexpr float delta = .0001f;
    for (const glm::vec2 direction : {glm::vec2(-1, 0), {0, 1}, glm::normalize(glm::vec2(1, -1))})
        for (const float rate : {.4f, 1.f, 1.7f}) for (const float progress : {.1f, .3f, .5f, .8f}) {
            const float elapsed = viewer::swordWindupSeconds + progress * viewer::swordCutSeconds;
            const auto sample = viewer::sampleMeleeSwing(direction, elapsed, rate).transformed(world);
            const auto before = viewer::sampleMeleeSwing(direction, elapsed - delta * rate).transformed(world);
            const auto after = viewer::sampleMeleeSwing(direction, elapsed + delta * rate).transformed(world);
            for (const glm::vec3 local : {glm::vec3(0), {0, 1.04f, 0}, {.12f, -.2f, .03f}}) {
                const auto measured = (point(after, local) - point(before, local)) / (2 * delta);
                require(glm::distance(sample.velocityAt(point(sample, local)), measured) < .012f,
                        "Impact velocity must match the moving rendered weapon, including arm translation and playback speed");
            }
        }
    const auto windup = viewer::sampleMeleeSwing({-1, 0}, 0);
    const auto finished = viewer::sampleMeleeSwing({-1, 0}, viewer::swordWindupSeconds + viewer::swordCutSeconds + .01f);
    require(glm::length(windup.gripVelocity) == 0 && glm::length(windup.angularVelocity) == 0 &&
            glm::length(finished.gripVelocity) == 0 && glm::length(finished.angularVelocity) == 0,
            "A held cut endpoint must not publish active motion");
}
void movingGripImpact() {
    viewer::CraftedSwingProperties mass;
    mass.massKg = 2;
    mass.centerOfMass = {0, .5f, 0};
    mass.inertiaKgM2 = 2.f / 3; // Uniform 1 m stick held at its end.
    const auto sample = viewer::sampleMeleeSwing({-1, 0},
        viewer::swordWindupSeconds + .5f * viewer::swordCutSeconds);
    const auto grip = point(sample, {}), tip = point(sample, {0, 1, 0});
    const auto normal = glm::normalize(sample.velocityAt(tip));
    const auto near = viewer::meleeSwingImpact(sample, mass, grip, {}, normal);
    const auto far = viewer::meleeSwingImpact(sample, mass, tip, {}, normal);
    require(near.energyJoules > 0 && far.energyJoules > near.energyJoules,
            "A moving handle must carry impact energy while its faster tip still hits harder");
    // At forward crossing the hands travel around the body at 3/4 of blade
    // angular speed: equivalent instantaneous centre is 0.54 m behind the grip.
    const float inertia = 2.f / 3 * (std::pow(1.54f, 3) - std::pow(.54f, 3));
    const float energy = .5f * inertia * glm::dot(sample.angularVelocity, sample.angularVelocity);
    require(far.energyJoules < energy,
            "Impact cannot transfer more than the weapon's instantaneous rotational kinetic energy");
    const auto coMoving = viewer::meleeSwingImpact(sample, mass, tip, -sample.velocityAt(tip), normal);
    require(coMoving.energyJoules == 0, "Zero relative contact speed must transfer no collision energy");
    const auto expected = viewer::bluntImpact(inertia, {0, -1, 0}, {0, 0, -1.54f}, sample.velocityAt(tip), normal);
    require(std::abs(expected.energyJoules - far.energyJoules) < .001f,
            "A moving grip must shift both inertia and lever arm to the actual motion axis");
    const auto frame = glm::translate(glm::mat4(1), {3, 7, -2}) *
        glm::rotate(glm::mat4(1), .8f, glm::normalize(glm::vec3(2, -1, 3)));
    const auto moved = viewer::meleeSwingImpact(sample.transformed(frame), mass,
        glm::vec3(frame * glm::vec4(tip, 1)), {}, glm::mat3(frame) * normal);
    require(std::abs(moved.energyJoules - far.energyJoules) < .001f,
            "Changing world orientation and origin must preserve the shifted inertia and impact energy");
}
}
int main() {
    try { armArc(); contactVelocity(); movingGripImpact(); std::cout << "Melee arm arc and contact velocity checks passed\n"; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
