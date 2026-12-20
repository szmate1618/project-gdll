#include "vehicle_player.hpp"
#include "physics_scene.hpp"
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
float yaw(const BoxPose& box) {
    const auto f = box.rotation * glm::vec3(0, 0, -1);
    return glm::degrees(std::atan2(f.z, f.x));
}
}
glm::vec3 vehicleSeat(const BoxPose& box) { return box.center + box.rotation * VehicleConfig{}.seats[0].eyePosition; }
std::optional<VehicleSeatRef> vehicleEntry(const VehicleLayer& cars, glm::vec3 eye, const CollisionWorld& world,
    const std::function<bool(std::size_t, std::size_t)>& available) {
    std::optional<VehicleSeatRef> result;
    float nearest = std::numeric_limits<float>::infinity();
    for (std::size_t car = 0; car < cars.count(); ++car) {
        if (glm::length(cars.velocity(car)) >= 1.5f) continue;
        const auto box = cars.pose(car).chassis;
        const auto& seats = cars.config(car).seats;
        for (std::size_t seat = 0; seat < seats.size(); ++seat) {
            if (available && !available(car, seat)) continue;
            const auto point = box.center + box.rotation * seats[seat].entryPosition;
            const float distance = glm::distance(eye, point);
            if (distance <= seats[seat].entryRadius && distance < nearest && world.lineOfSight(eye, point)) {
                result = VehicleSeatRef{car, seat}; nearest = distance;
            }
        }
    }
    return result;
}
std::vector<glm::vec3> vehicleExits(const VehicleLayer& cars, std::size_t car,
                                  const CollisionWorld& world, const FPSConfig& config, std::size_t seat) {
    if (glm::length(cars.velocity(car)) > 1.5f) return {};
    std::vector<glm::vec3> exits;
    const auto box = cars.pose(car).chassis;
    const auto& seats = cars.config(car).seats;
    for (std::size_t offset = 0; offset < seats.size(); ++offset) {
        const auto local = seats.at((seat + offset) % seats.size()).exitPosition;
        const auto preferred = box.center + box.rotation * local;
        const auto ground = world.groundAt(preferred.x, preferred.z, preferred.y - 2, preferred.y + .5f);
        if (!ground || ground->normal.y < .707f) continue;
        const glm::vec3 feet(preferred.x, ground->height + .005f, preferred.z);
        // Deep exits are checked at the opening, never snapped down to the bed.
        if (world.water().immersion(feet) >= .67f*config.height) continue;
        if (!world.lineOfSight(vehicleSeat(cars, car, seat), feet + glm::vec3(0, config.eyeHeight, 0))) continue;
        bool clear = true;
        for (const auto& c : world.contacts(feet, config.radius, config.height))
            if (c.depth > .002f) clear = false;
        if (clear && !world.insideBuilding(feet, config.radius, config.height)) exits.push_back(feet);
    }
    return exits;
}
std::optional<FPSState> vehicleExitState(const VehicleLayer& cars, std::size_t car, std::size_t seat,
                                        const CollisionWorld& world, const FPSController& player) {
    const auto& config = player.config();
    const auto previous = player.movementState();
    FPSState exit;
    exit.attributes = previous.attributes;
    exit.exertion = previous.exertion;
    exit.injuryMovement = previous.injuryMovement;
    exit.equipmentMassKg = previous.equipmentMassKg;
    exit.bodyYawDegrees = previous.bodyYawDegrees;
    exit.water = previous.water;
    exit.water.swimming = false;
    const auto box = cars.pose(car).chassis;
    const auto& seats = cars.config(car).seats;
    const auto eye = vehicleSeat(cars, car, seat);
    // Allow escape from drifting cars as soon as the door reaches deep water.
    // Probe at both door and window height, including the high side after a roll.
    for (std::size_t offset = 0; offset < seats.size(); ++offset) {
        const auto& door = seats.at((seat + offset) % seats.size());
        const auto outward = box.rotation * glm::vec3(door.exitPosition.x < 0 ? -1 : 1,0,0);
        for (float height : {door.exitPosition.y, door.eyePosition.y}) {
            auto local = door.exitPosition;
            local.y = height;
            const auto opening = box.center + box.rotation*local;
            const auto column = world.waterColumn(opening.x, opening.z);
            if (!column || column->depth() < .67f*config.height || opening.y < column->bed) continue;
            const auto sill = box.center + box.rotation*glm::vec3(local.x, .32f-vehiclePivotHeight, local.z);
            if (std::min(sill.y,opening.y) > column->surface.height) continue;
            const float crouchEye = config.crouchHeight - (config.height-config.eyeHeight);
            // With a door facing up, place the swimmer's center at the opening
            // so their feet clear the side panel instead of hanging through it.
            const float offsetY = glm::mix(crouchEye,.5f*config.crouchHeight,std::max(0.f,outward.y));
            const float y = std::clamp(opening.y-offsetY, column->bed+.01f, column->surface.height-.5f*config.height);
            const glm::vec3 feet(opening.x,y,opening.z);
            if (!world.lineOfSight(eye, feet + glm::vec3(0,crouchEye,0)) ||
                world.insideBuilding(feet,config.radius,config.crouchHeight)) continue;
            bool clear = true;
            for (const auto& c : world.contacts(feet,config.radius,config.crouchHeight))
                if (c.depth > .002f) clear = false;
            if (!clear) continue;
            const auto velocity = cars.pointVelocity(car,opening);
            exit.feet = feet;
            exit.water.swimming = true;
            exit.stance = exit.takeoffStance = PlayerStance::Crouched;
            exit.posture = 1;
            exit.verticalVelocity = velocity.y;
            exit.horizontalVelocity = {velocity.x,velocity.z};
            return exit;
        }
    }
    // Resolve the capsule's precise ground contact before the first walking
    // tick. A delayed snap would be counted as impact velocity by the server.
    FPSController candidate(config);
    for (const auto feet : vehicleExits(cars, car, world, config, seat)) {
        if (!candidate.spawn(feet + glm::vec3(0,config.eyeHeight,0), world)) continue;
        exit.feet = candidate.feet();
        exit.grounded = candidate.grounded();
        exit.groundNormal = candidate.groundNormal();
        return exit;
    }
    return {};
}

const char* VehiclePlayer::status() const {
    if (climbing()) return "CLIMBING";
    if (driving()) return "DRIVING";
    if (seat_ == vehicleTrunk) return "TRUNK";
    return seat_ == 0 ? "DRIVER SEAT" : "PASSENGER";
}
std::string VehiclePlayer::exitPrompt(const VehicleLayer& cars) const {
    const auto water = cars.pose(car_.value()).water;
    std::string status;
    if (water.stalled) status = "Engine flooded / ";
    if (water.fill > 0) status += "Cabin " + std::to_string(int(std::ceil(100*water.fill))) + "% full / ";
    if (climbing()) return access_.climb->exiting ? "Climbing out" : "Climbing in";
    if (water.fill > 0) status += "Ctrl + Space to swim out / ";
    if (driving()) return status + "Enter to stop driving / Space to brake / Alt for camera";
    if (seat_ == 0) status += "Enter to drive / ";
    const auto part = vehicleOpening(cars.panelLayout(*car_),seat_);
    if (vehicleOpeningClear(cars,{*car_,seat_}))
        return status + "Face opening and hold W to leave / Ctrl + S to close";
    return status + (part==VehiclePart::Trunk ? "Ctrl + W to lift lid" : "Ctrl + W to open door");
}

std::optional<float> VehiclePlayer::cameraWaterDepth(const VehicleLayer& cars) const {
    if (!car_ || thirdPerson_) return {};
    const auto level = vehicleCabinLevel(cars.config(*car_),cars.pose(*car_));
    return level ? std::max(0.f,*level-eyePosition(cars).y) : 0.f;
}

bool placeVehicleNear(VehicleLayer& cars, const CollisionWorld& world,
                      glm::vec3 eye, glm::vec3 minimum, glm::vec3 maximum, std::size_t type) {
    const auto& definition = cars.typeConfig(type);
    const auto half = definition.dimensions * .5f;
    // Require supported, clear footprint on published terrain, rather than
    // dropping the car into a building or choosing a GIS/cache height.
    for (float distance : {5.f, 8.f, 12.f, 18.f, 25.f}) for (int a = 0; a < 16; ++a) {
        const float angle = glm::two_pi<float>() * a / 16;
        glm::vec3 p = eye + glm::vec3(std::cos(angle) * distance, 0, std::sin(angle) * distance);
        if (p.x < minimum.x + half.x || p.z < minimum.z + half.z ||
            p.x > maximum.x - half.x || p.z > maximum.z - half.z) continue;
        const auto ground = world.groundAt(p.x, p.z, minimum.y - 2, maximum.y + 2, true);
        if (!ground || ground->normal.y < .9f) continue;
        p.y = ground->height;
        bool clear = true;
        for (float x : {-half.x, 0.f, half.x}) for (float z : {-half.z, -half.z/2, 0.f, half.z/2, half.z}) {
            const auto sample = p + glm::vec3(x, .06f, z);
            const auto support = world.groundAt(sample.x, sample.z, p.y - .25f, p.y + .25f, true);
            if (!support || support->normal.y < .9f || world.insideBuilding(sample, .4f, definition.dimensions.y)) { clear = false; break; }
            for (const auto& c : world.contacts(sample, .42f, definition.dimensions.y))
                if (c.depth > .02f && c.normal.y < .7f) clear = false;
        }
        if (clear) { cars.add(p + glm::vec3(0, vehiclePivotHeight, 0),0,type); return true; }
    }
    return false;
}
void prepareVehicleScene(const VehicleLayer& cars, PhysicsScene& scene) {
    for (const auto i : cars.simulatedCars()) {
        const auto p = cars.pose(i).chassis.center;
        const auto travel = cars.velocity(i) * .25f;
        scene.ensureNear(p + glm::min(travel, glm::vec3(0)) - glm::vec3(5),
                         p + glm::max(travel, glm::vec3(0)) + glm::vec3(5));
    }
}
bool VehiclePlayer::move(float dt, const FPSInput& input, VehicleLayer& cars, CameraRig& rig, const CollisionWorld& world) {
    if (!car_) {
        if (!rig.walking()) return false;
        const auto place = access_.board(dt,cars,world,rig.player(),input);
        if (!place) return false;
        rig.enterFreeFly();
        followCar(place->car,cars,rig.camera(),place->seat,access_.climb,false);
        rig.setOccupantState(access_.movement(cars,*place,rig.player(),input.yawDegrees));
        return true;
    }
    const auto exit = access_.update(dt,cars,{*car_,seat_},world,rig.player(),input);
    if (exit) {
        if (driving()) cars.setDriven(*car_,false);
        followCar({},cars,rig.camera());
        rig.resumeWalking(*exit);
        return true;
    }
    rig.setOccupantState(access_.movement(cars,{*car_,seat_},rig.player(),input.yawDegrees));
    if (climbing() && thirdPerson_) toggleThirdPerson(cars,rig.camera(),world);
    return false;
}
void VehiclePlayer::followCar(std::optional<std::size_t> car, const VehicleLayer& cars, Camera& camera,
                              std::size_t seat, std::optional<VehicleClimb> climb, bool driving) {
    const bool changed = car != car_ || (car && seat != seat_);
    if (!changed && !car) return;
    if (changed) {
        if (car) (void)vehicleSeat(cars,*car,seat);
        if (car_) access_ = {};
        car_ = car; seat_ = seat;
        lean_ = 0; camera.setRollDegrees(0);
        turnYaw_ = turnPitch_ = turned_ = 0;
    }
    if ((changed || climb) && thirdPerson_) {
        camera.setOrientation(camera.yawDegrees(), firstPersonPitch_);
        thirdPerson_ = false;
    }
    if (!car) return;
    access_.driving = driving && seat == 0 && !climb;
    access_.climb = climb;
    if (changed) {
        lastYaw_ = yaw(cars.pose(*car).chassis);
        camera.setPosition(access_.eye(cars,{*car,seat}));
        if (climb && !climb->exiting) {
            turnYaw_ = std::remainder(lastYaw_ - camera.yawDegrees(),360.f);
            turnPitch_ = -camera.pitchDegrees();
        } else if (!climb) camera.setOrientation(lastYaw_, 0);
    }
}
void VehiclePlayer::predictClimb(float dt) {
    if (auto& climb = access_.climb)
        climb->progress = std::min(1.f,climb->progress + dt/VehicleClimb::seconds);
}
bool VehiclePlayer::toggleThirdPerson(const VehicleLayer& cars, Camera& camera, const CollisionWorld& world) {
    if (!occupied() || (climbing() && !thirdPerson_)) return false;
    thirdPerson_ = !thirdPerson_;
    if (thirdPerson_) {
        firstPersonPitch_ = camera.pitchDegrees();
        camera.setOrientation(camera.yawDegrees(), -18.f);
    } else camera.setOrientation(camera.yawDegrees(), firstPersonPitch_);
    updateCamera(cars, camera, world);
    return true;
}
glm::vec3 VehiclePlayer::eyePosition(const VehicleLayer& cars) const {
    const auto eye = access_.eye(cars,{car_.value(),seat_});
    return climbing() || seat_ == vehicleTrunk ? eye : eye + playerLeanEyeOffset(1.7f, leanYaw_, lean_);
}
Camera VehiclePlayer::firingCamera(const VehicleLayer& cars, const Camera& view, const CollisionWorld& world,
                                   float targetDistance) const {
    if (!occupied()) return view;
    auto aim = view;
    const auto eye = eyePosition(cars);
    if (thirdPerson_) {
        // Converge on the crosshair's first solid contact. The actual shot still
        // traces from the seat and can hit cover between the occupant and target.
        // Callers may supply the displayed enemy distance before the scenery hit.
        float clear = 0, distance = std::clamp(targetDistance, .01f, 2048.f);
        if (!world.lineOfSight(view.position(), view.position() + view.direction() * distance)) {
            for (int i = 0; i < 21; ++i) {
                const float middle = (clear + distance) * .5f;
                if (world.lineOfSight(view.position(), view.position() + view.direction() * middle)) clear = middle;
                else distance = middle;
            }
        }
        const auto target = view.position() + view.direction() * distance;
        if (glm::distance(target, eye) > .001f) {
            aim = view.aimed(target - eye);
            aim.setOrientation(aim.yawDegrees(), aim.pitchDegrees());
        }
        aim.setRollDegrees(8.f * lean_);
    }
    aim.setPosition(eye);
    return aim;
}
void VehiclePlayer::updateLean(float dt, float requested, const VehicleLayer& cars, Camera& camera, const CollisionWorld& world) {
    if (!car_) return;
    if (climbing() || seat_ == vehicleTrunk) { lean_ = 0; return; }
    lean_ = updatePlayerLean(lean_, requested, dt, vehicleSeat(cars, *car_, seat_),
        1.7f, camera.yawDegrees(), world, true);
    updateCamera(cars, camera, world);
}
void VehiclePlayer::updateCamera(const VehicleLayer& cars, Camera& camera, const CollisionWorld& world) {
    if (!car_) return;
    const auto box = cars.pose(*car_).chassis;
    const float current = yaw(box);
    const auto fraction = climbing() && !access_.climb->exiting ?
        glm::smoothstep(.38f,1.f,access_.climb->progress) : 1.f;
    const auto turn = fraction - turned_;
    camera.setOrientation(camera.yawDegrees() + std::remainder(current - lastYaw_, 360.f) + turn*turnYaw_,
                          camera.pitchDegrees() + turn*turnPitch_);
    turned_ = fraction;
    lastYaw_ = current;
    leanYaw_ = camera.yawDegrees();
    camera.setRollDegrees(thirdPerson_ ? 0 : 8.f * lean_);
    if (!thirdPerson_) {
        camera.setPosition(eyePosition(cars));
        return;
    }
    // Orbit above the car in world-up space; chassis yaw carries the view around
    // turns, while mouse look changes the occupant's relative viewing angle.
    camera.setOrientation(camera.yawDegrees(), std::clamp(camera.pitchDegrees(), -65.f, -5.f));
    const auto pivot = box.center + glm::vec3(0, .65f, 0);
    const auto backward = -camera.direction();
    float distance = 6.f;
    if (!world.lineOfSight(pivot, pivot + backward * distance)) {
        float clear = 0, blocked = distance;
        for (int i = 0; i < 12; ++i) {
            const float middle = (clear + blocked) * .5f;
            if (world.lineOfSight(pivot, pivot + backward * middle)) clear = middle;
            else blocked = middle;
        }
        distance = std::max(0.f, clear - .2f); // Keep the near plane away from the blocker.
    }
    camera.setPosition(pivot + backward * distance);
}
} // namespace viewer
