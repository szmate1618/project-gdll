#include "player_interaction.hpp"
#include "collision_world.hpp"
#include "window_layer.hpp"
#include "vehicle_layer.hpp"
#include "object_throw.hpp"
#include "weapon_config.hpp"
#include "throw_charge.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
void PlayerInteraction::cancel() { chargeStarted_.reset(); thrownProp_.reset(); objects_.cancel(); doors_.release(); }
void PlayerInteraction::release(Hand hand, const Camera& camera, DoorLayer& doors, BoxLayer& boxes,
                                const CollisionWorld& world, double seconds) {
    if (hand == Hand::Left) {
        if (craftingMode()) objects_.endCraftingDrag(&camera);
        else objects_.cancel();
        doors_.release();
        return;
    }
    if (hand == Hand::Right) { objects_.endRotation(); return; }
    if (!chargeStarted_) return;
    const double duration = seconds - *chargeStarted_;
    chargeStarted_.reset();
    if (!std::isfinite(duration) || duration < 0) { cancel(); return; }
    const bool held = grabbing();
    if (chargingGrip_ && !held) { cancel(); return; }
    // A tap drops a held object; empty-handed taps give a small shove.
    // Free props use a mass-dependent throw; hinged doors retain their shove.
    const float charge = std::max(held ? 0.f : .2f, throwChargePower(duration));
    const auto throwImpulse = [&](float massKg) {
        return objectThrowImpulse(camera.direction(), massKg, charge) * throwSpeedScale_;
    };
    const auto doorImpulse = (camera.direction() * GrenadeConfig{}.throwSpeed + glm::vec3(0, 2, 0)) * (.45f * charge);
    if (const auto prop = objects_.heldProp()) {
        const auto center = prop->center();
        objects_.drop(); // Remove the constraint before applying momentum.
        if (glm::distance(center, camera.position()) <= 5) {
            prop->applyImpulse(throwImpulse(prop->mass()), center);
            if (charge > 0) thrownProp_ = prop;
        }
    } else if (doors_.grabbedWindow() || doors_.grabbedPanel()) {
        doors_.release();
    } else if (const auto heldDoor = doors_.grabbedDoor()) {
        const auto hit = doors.raycast(camera.position(), camera.direction(), 1.5f);
        doors_.release();
        if (hit && hit->door == *heldDoor && world.lineOfSight(camera.position(), hit->point))
            doors.applyImpulse(*heldDoor, doorImpulse, hit->point);
    } else {
        // Resolve at release, so charging never stores a remote or occluded target.
        const auto prop = raycastPhysicsProp(boxes.physicsWorld(), camera.position(), camera.direction(),
                                            ObjectInteraction::rayReach(camera.direction()));
        const auto door = doors.raycast(camera.position(), camera.direction(), 1.5f);
        if (door && (!prop || door->distance <= prop->distance)) {
            if (world.lineOfSight(camera.position(), door->point)) doors.applyImpulse(door->door, doorImpulse, door->point);
        } else if (prop && world.lineOfSight(camera.position(), prop->point)) {
            prop->prop.applyImpulse(throwImpulse(prop->prop.mass()), prop->point);
        }
    }
}
bool PlayerInteraction::press(Hand hand, const Camera& camera, DoorLayer& doors, BoxLayer& boxes,
                              const CollisionWorld& world, double seconds, const PlayerAttributes& attributes) {
    if (!std::isfinite(seconds)) return false;
    if (hand == Hand::Right) return !charging() && objects_.beginRotation(camera, boxes, world);
    if (hand == Hand::Throw) {
        objects_.endRotation();
        if (!chargeStarted_) {
            chargeStarted_ = seconds;
            chargingGrip_ = grabbing();
            throwSpeedScale_ = muscleSpeedMultiplier(attributes.upperBodyMuscleMass());
        }
        return true;
    }
    if (charging() || (grabbing() && !craftingMode())) return false;
    if (objects_.settingGrip()) return objects_.press(camera,boxes,world);
    const auto prop = raycastPhysicsProp(boxes.physicsWorld(),camera.position(),camera.direction(),ObjectInteraction::rayReach(camera.direction()));
    const auto door = doors.raycast(camera.position(), camera.direction(), 1.5f);
    auto* cars=world.vehicles();
    const auto panel=cars ? cars->panelHit(camera.position(),camera.direction(),1.8f) : std::nullopt;
    if (auto* windows=world.windows()) {
        const auto hit=windows->pick(camera.position(),camera.direction(),1.5f,true);
        if (hit && (!door || hit->distance<door->distance) && (!prop || hit->distance<prop->distance) &&
            (!panel || hit->distance<panel->distance) &&
            world.lineOfSight(camera.position(),hit->point)) {
            doors_.pressWindow(camera,*windows,hit->id,hit->point);
            return true;
        }
    }
    if (panel && (!door || panel->distance<door->distance) && (!prop || panel->distance<prop->distance)) {
        if (craftingMode() || panel->part>=VehiclePart::WindshieldLeft ||
            glm::length(cars->velocity(panel->car))>1.5f || !world.lineOfSight(camera.position(),panel->point)) return false;
        doors_.pressPanel(camera,world,*panel);
        return true;
    }
    if (door && (!prop || door->distance <= prop->distance)) return doors_.press(camera, doors, world);
    return objects_.press(camera, boxes, world);
}
void PlayerInteraction::look(Camera& camera, float dx, float dy) {
    if (rotating()) { objects_.rotateMouse(dx, dy); return; }
    moveGrip(dx, dy);
    camera.look(dx * .5f, 0);
}
void PlayerInteraction::moveGrip(float dx, float dy) {
    if (rotating()) objects_.rotateMouse(dx, dy);
    else {
        objects_.moveMouse(craftingMode() ? dx : 0, dy);
        doors_.moveMouse(dx, dy);
    }
}
void PlayerInteraction::update(const Camera& camera, float dt, DoorLayer& doors, BoxLayer& boxes,
                               const CollisionWorld& world, double seconds) {
    doors_.update(camera, dt);
    objects_.update(camera, dt);
    if (chargeStarted_ && std::isfinite(seconds) && seconds - *chargeStarted_ >= throwChargeSeconds)
        release(Hand::Throw, camera, doors, boxes, world, seconds);
}
} // namespace viewer
