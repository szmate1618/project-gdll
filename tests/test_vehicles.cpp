#include "vehicle_player.hpp"
#include "vehicle_zombie_collision.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "zombie_layer.hpp"
#include "interior_fixture.hpp"
#include <box3d/box3d.h>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
viewer::Model ground(bool wall = false) {
    viewer::Model m; m.materials.push_back({});
    interior_fixture::quad(m, {-80, 0, -80}, {-80, 0, 80}, {80, 0, 80}, {80, 0, -80}, "terrain");
    if (wall) interior_fixture::quad(m, {-12, 0, -18}, {12, 0, -18}, {12, 5, -18}, {-12, 5, -18}, "building_test_walls", glm::mat4(1), true);
    interior_fixture::bounds(m); m.boundsMax.y = 8;
    return m;
}
struct Fixture {
    viewer::Model model;
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::CollisionWorld world;
    viewer::PhysicsScene scene;
    viewer::VehicleLayer cars{physics};
    Fixture(bool wall = false, std::vector<viewer::TrunkCollider> trunks = {}) : model(ground(wall)), world(model, trunks),
        scene(physics, world, model.boundsMin, model.boundsMax) {
        world.setVehicles(&cars);
        cars.add({0, .8f, 0}); cars.setDriven(0, true);
    }
    void tick(int n, float dt = 1.f / 60) {
        for (int i = 0; i < n; ++i) physics->step(dt, [&](float step) {
            viewer::prepareVehicleScene(cars, scene); cars.beforeStep(step);
        });
    }
};
void suspensionAndDrive() {
    Fixture f; f.tick(180);
    auto box = f.cars.pose(0).chassis;
    std::cout << "rest y=" << box.center.y << " grounded=" << f.cars.groundedWheels(0) << '\n';
    require(box.center.y > .5f && box.center.y < .85f && f.cars.groundedWheels(0) == 4,
            "All four cylindrical tires must support the chassis on the real ground");
    for (const auto& wheel : f.cars.pose(0).wheels) {
        const float suspension = glm::vec3(wheel[3]).y - box.center.y + .32f;
        require(std::abs(suspension) < .02f, "Preloaded springs must support the chassis at its configured loaded ride height");
    }
    f.cars.drive(0, 1, 0, false); f.tick(120);
    std::cout << "drive z=" << f.cars.pose(0).chassis.center.z << " v=" << f.cars.velocity(0).z << '\n';
    require(f.cars.pose(0).chassis.center.z < -4 && f.cars.velocity(0).z < -4, "W must accelerate along local -Z");
    require(std::abs(f.cars.pose(0).chassis.center.x) < .5f, "Centered tire colliders must keep straight-line driving stable");
    const float speed = glm::length(f.cars.velocity(0));
    f.cars.drive(0, 0, 0, false); f.tick(30);
    require(glm::length(f.cars.velocity(0)) > speed * .7f, "Releasing throttle must preserve rolling momentum");
    f.cars.drive(0, 0, 0, true); f.tick(180);
    require(glm::length(f.cars.velocity(0)) < .4f, "Brake must stop the car");
    f.cars.drive(0, -1, 0, false); f.tick(90);
    require(f.cars.velocity(0).z > 2, "S must reverse after stopping");
}
void accelerationAndGrip() {
    Fixture f; f.tick(120);
    for (const auto& wheel : f.cars.wheelTraction(0))
        require(wheel.motion == viewer::WheelMotion::Rolling, "Each parked wheel must independently report rolling contact");
    f.cars.drive(0, 1, 0, false);
    // Engine/clutch launch replaces the former constant-thrust envelope.
    // Keep a useful, bounded, steadily accelerating default-car launch.
    const std::array<float, 4> minimumSpeeds{.05f, .3f, 1.5f, 3.5f};
    const std::array<int, 4> frames{15, 15, 30, 60};
    float previousSpeed = 0, elapsed = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        f.tick(frames[i]);
        const float speed = -f.cars.velocity(0).z;
        elapsed += frames[i] / 60.f;
        std::cout << "launch " << i << " speed=" << speed << '\n';
        require(speed > previousSpeed && speed >= minimumSpeeds[i] && speed <= elapsed * 5 + .1f,
                "The default engine must launch progressively within its road-tire acceleration envelope");
        previousSpeed = speed;
    }
    Fixture skid; skid.tick(120); skid.cars.drive(0, 0, 0, false);
    const auto center = skid.cars.pose(0).chassis.center;
    skid.cars.applyImpulse(0, {3300, 0, 0}, center);
    bool detected = false;
    for (int frame = 0; frame < 20; ++frame) {
        skid.tick(1);
        for (const auto& wheel : skid.cars.wheelTraction(0)) if (wheel.motion == viewer::WheelMotion::Sliding) {
            detected = true;
            require(wheel.lateralFriction >= viewer::slidingLateralTireFriction * .8f &&
                    wheel.lateralFriction <= viewer::lateralTireFriction * 1.15f &&
                    wheel.friction >= viewer::slidingTireFriction * .8f,
                    "Sideways skids must respect the sliding/peak grip bounds with tire load correction");
        }
    }
    require(detected, "A sideways impulse must produce an observable per-wheel skid");
    skid.tick(120);
    for (const auto& wheel : skid.cars.wheelTraction(0))
        require(wheel.motion == viewer::WheelMotion::Rolling && wheel.friction > viewer::slidingTireFriction,
                "Settled wheels must recover rolling grip");
}
void groundQueries() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({0, .68f, 0});
    const auto roof = cars.groundAt(0, 0, 0, 3);
    require(roof && std::abs(roof->height - 1.56f) < .002f,
            "Ground queries must find the parked cabin roof");
    auto tilted = cars.pose(0);
    tilted.chassis.rotation = glm::angleAxis(.17f, glm::normalize(glm::vec3(1, 0, 1)));
    cars.setPose(0, tilted, {});
    const auto bounded = cars.groundAt(0, 0, -3, 3);
    require(bounded && bounded->normal.y > .9f, "Tilted cabin must retain upward ground support");
    const float limit = std::numeric_limits<float>::max();
    for (const auto interval : {glm::vec2(-limit, 3), glm::vec2(0, limit), glm::vec2(-limit, limit)}) {
        const auto hit = cars.groundAt(0, 0, interval.x, interval.y);
        require(hit && std::abs(hit->height - bounded->height) < .0001f &&
                glm::distance(hit->normal, bounded->normal) < .0001f,
                "Unbounded ground queries must match local roof height and normal without overflowing");
    }
    require(cars.groundAt(0, 0, bounded->height, bounded->height).has_value(),
            "A roof exactly on the query boundary must remain discoverable");
    require(!cars.groundAt(0, 0, 3, limit) && !cars.groundAt(0, 0, -limit, -3) &&
            !cars.groundAt(10, 10, -limit, limit),
            "Unbounded ground searches must still respect height and horizontal boundaries");
}
void passiveContactResistance() {
    Fixture f; f.tick(120);
    const auto pose = f.cars.pose(0);
    f.cars.setPose(0, pose, {0, 0, -.1f});
    const glm::vec3 normal(0, 0, -1);
    for (const float side : {-.7f, .7f, 0.f}) {
        const auto point = pose.chassis.center + glm::vec3(side, .3f, -1.8f);
        const float before = glm::dot(f.cars.pointVelocity(0, point), normal);
        f.cars.applyContactResistance(0, normal, 100000, point);
        const float after = glm::dot(f.cars.pointVelocity(0, point), normal);
        require(std::abs(after - std::min(before, 0.f)) < .0001f,
                "Blocked actors must stop closing contact motion without reversing it or opposing separation");
    }
}
void crowdedStart(float rowSpacing) {
    Fixture f; f.tick(120);
    viewer::ZombieLayer zombies; zombies.assets.emplace_back(); zombies.attachPhysics(f.physics);
    for (int row = 0; row < 3; ++row) for (int column = -1; column <= 1; ++column) {
        viewer::ZombieInstance z;
        z.restRoot = z.restTransform = z.transform = glm::translate(glm::mat4(1), glm::vec3(column * .65f, 0, -2.09f - row * rowSpacing));
        zombies.instances.push_back(z);
    }
    zombies.rebuildSpatialIndex();
    // Exercise both a packed jam and room to move individual actors aside.
    viewer::VehicleZombieCollision impacts;
    int stalledFrames = 0;
    f.cars.drive(0, 1, 0, false);
    // Road-tire grip limits make this slower than the old high-friction setup.
    // Retain the same required progress and low-speed living-actor behavior.
    for (int frame = 0; frame < 360; ++frame) {
        f.physics->step(1.f / 60, [&](float seconds) {
            viewer::prepareVehicleScene(f.cars, f.scene);
            f.cars.beforeStep(seconds); impacts.capture(f.cars);
        }, [&](float seconds) {
            impacts.resolve(f.cars, zombies, f.world, seconds, 0);
        });
        if (std::abs(f.cars.velocity(0).z) < .5f && f.cars.powertrain(0).rpm > f.cars.config(0).engine.idleRpm + 300)
            ++stalledFrames;
    }
    std::cout << "crowded start z=" << f.cars.pose(0).chassis.center.z << '\n';
    if (rowSpacing < .8f)
        require(f.cars.pose(0).chassis.center.z > -1 && f.cars.pose(0).chassis.center.z < .3f && stalledFrames > 150,
                "A packed crowd must be able to stop the engine-limited car without an artificial thrust reserve");
    else
        require(f.cars.pose(0).chassis.center.z < -.6f,
                "A dead-stop start must push a loose standing crowd aside");
    require(zombies.ragdollCount() == 0, "Low-speed crowd pushing must keep living actors upright");
    const float loadedSpeed = -f.cars.velocity(0).z;
    for (auto& zombie : zombies.instances) zombie.removed = true;
    zombies.rebuildSpatialIndex();
    f.tick(60);
    require(-f.cars.velocity(0).z - loadedSpeed > 3 && -f.cars.velocity(0).z - loadedSpeed < 6.7f,
            "Clearing the crowd must restore normal engine-limited acceleration without a launch surge");
}

void reversePerformance() {
    Fixture forward, reverse;
    forward.tick(120); reverse.tick(120);
    forward.cars.drive(0, 1, 0, false); reverse.cars.drive(0, -1, 0, false);
    forward.tick(60); reverse.tick(60);
    const float forwardSpeed = -forward.cars.velocity(0).z;
    const float reverseSpeed = reverse.cars.velocity(0).z;
    std::cout << "one-second forward/reverse=" << forwardSpeed << '/' << reverseSpeed << '\n';
    require(forwardSpeed > 1.5f && reverseSpeed > .3f && reverseSpeed < forwardSpeed,
            "Both directions must launch usefully, with reverse delayed by its gear selection");

    forward.cars.drive(0, -1, 0, false); forward.tick(30);
    require(-forward.cars.velocity(0).z < forwardSpeed * .3f,
            "S must apply the service brakes before selecting reverse");

    reverse.tick(480);
    const float cruisingSpeed = reverse.cars.velocity(0).z;
    reverse.tick(90);
    const float finalSpeed = reverse.cars.velocity(0).z;
    std::cout << "reverse cruise=" << cruisingSpeed << '/' << finalSpeed << '\n';
    // The open differential governs average wheel speed; tire slip can reduce
    // the actual cruising speed. Check useful reverse motion, convergence and
    // the ideal rolling bound rather than requiring every wheel to roll at the cap.
    const auto& config = reverse.cars.config(0);
    const float rollingLimit = config.transmission.reverseMaxRpm * glm::two_pi<float>() * config.tireRadius /
        (60 * viewer::vehicleGearRatio(config.transmission, -1));
    require(cruisingSpeed > rollingLimit * .5f && finalSpeed <= rollingLimit + .1f &&
            std::abs(finalSpeed - cruisingSpeed) < .1f,
            "Reverse must settle below its wheel-speed limit without continuing to accelerate");
}

void steering() {
    Fixture f; f.tick(120); f.cars.drive(0, 1, 0, false); f.tick(90);
    const auto before = f.cars.pose(0).chassis;
    f.cars.drive(0, 1, 1, false);
    float maximumSlip = 0;
    for (int frame = 0; frame < 70; ++frame) {
        f.tick(1);
        for (const auto wheel : f.cars.wheelTraction(0))
            maximumSlip = std::max(maximumSlip, std::abs(wheel.lateralSlip));
    }
    const auto after = f.cars.pose(0).chassis;
    const auto forward = after.rotation * glm::vec3(0, 0, -1);
    std::cout << "turn x=" << after.center.x << " forward x=" << forward.x << '\n';
    require(after.center.x > before.center.x + .5f && forward.x > .15f, "D must steer right while moving forward");
    // Chassis velocity can align with heading at an instant during a skid.
    // Actual wheel contact slip over the turn is the relevant measurement.
    require(maximumSlip > .1f && std::isfinite(glm::length(f.cars.velocity(0))),
            "Turning must retain finite tire slip, permitting drift");
}
void frameRates() {
    Fixture slow, fast;
    slow.tick(60, 1.f / 30); fast.tick(240, 1.f / 120);
    slow.cars.drive(0, 1, -.3f, false); fast.cars.drive(0, 1, -.3f, false);
    slow.tick(60, 1.f / 30); fast.tick(240, 1.f / 120);
    require(glm::distance(slow.cars.pose(0).chassis.center, fast.cars.pose(0).chassis.center) < .02f,
            "Drive forces and suspension must run at the shared fixed rate, independent of rendering");
}
void obstacles() {
    for (bool tree : {false, true}) {
        Fixture f(!tree, tree ? std::vector<viewer::TrunkCollider>{{{0, 0, -12}, .5f, 7}} : std::vector<viewer::TrunkCollider>{});
        f.tick(120); f.cars.drive(0, 1, 0, false); f.tick(300);
        const auto p = f.cars.pose(0).chassis.center;
        std::cout << "obstacle " << tree << " z=" << p.z << '\n';
        require(p.z > (tree ? -11.f : -17.f), "Vehicle must not pass through static walls or indexed tree trunks");
    }
}
void player() {
    Fixture f; f.tick(120);
    viewer::CameraRig rig(f.world, f.model.boundsMin, f.model.boundsMax, 1.5f);
    require(rig.enterWalking(glm::vec3(-1.8f, 1.7f, -.25f)), "Driver fixture must spawn beside car");
    viewer::VehiclePlayer driver;
    const auto walkingEye = rig.camera().position();
    require(!driver.toggleThirdPerson(f.cars, rig.camera(), f.world) && !driver.thirdPerson() &&
            rig.camera().position() == walkingEye, "Third person must be unavailable outside a car");
    // The box prototype has no fitted doorways. Assign it explicitly.
    rig.enterFreeFly();
    driver.followCar(0,f.cars,rig.camera());
    require(!driver.mapHeading(), "Sitting in first person before driving must keep camera heading");
    require(driver.toggleDriving(f.cars) && driver.driving(), "Assigned driver could not take control");
    const auto heading = driver.mapHeading();
    require(heading && std::abs(*heading + 90.f) < .1f, "First-person driver must point north with the car");
    const auto seat = rig.camera().position();
    rig.camera().look(100, 20); const float relativeYaw = rig.camera().yawDegrees();
    driver.updateCamera(f.cars, rig.camera(), f.world);
    require(glm::distance(seat, rig.camera().position()) < .001f && std::abs(relativeYaw - rig.camera().yawDegrees()) < .001f,
            "First person driver camera must retain mouse look");
    require(driver.mapHeading() == heading, "Looking around from the driver's seat turned the map marker");
    const float firstPitch = rig.camera().pitchDegrees();
    require(driver.toggleThirdPerson(f.cars, rig.camera(), f.world) && driver.thirdPerson(),
            "Driving must allow toggling third person");
    const auto pivot = f.cars.pose(0).chassis.center + glm::vec3(0, .65f, 0);
    const auto forward = f.cars.pose(0).chassis.rotation * glm::vec3(0,0,-1);
    require(driver.mapHeading() == heading && std::abs(*heading-glm::degrees(std::atan2(forward.z,forward.x))) < .001f,
            "Third-person map marker must follow the chassis");
    const auto chase = rig.camera().position();
    require(chase.y > pivot.y + 1 && glm::distance(chase, pivot) > 5.5f &&
            glm::dot(glm::normalize(pivot - chase), rig.camera().direction()) > .999f,
            "Third person must show the car from above and behind the viewing direction");
    require(glm::distance(driver.eyePosition(f.cars), seat) < .001f,
            "Third person must not move the driver or zombie perception target");
    rig.camera().look(160, 0); driver.updateCamera(f.cars, rig.camera(), f.world);
    require(driver.mapHeading()==heading, "Orbiting turned the vehicle map marker");
    require(glm::distance(chase, rig.camera().position()) > .5f, "Mouse look must orbit the car in third person");
    require(driver.toggleThirdPerson(f.cars, rig.camera(), f.world) && !driver.thirdPerson() &&
            glm::distance(rig.camera().position(), seat) < .001f && rig.camera().pitchDegrees() == firstPitch,
            "Toggling back must restore the seat and first person pitch");
    require(driver.mapHeading() == heading, "Returning to first person changed the driver's map heading");
    require(driver.toggleDriving(f.cars) && driver.occupied(), "Stopping driving must retain the seat");
    require(!driver.mapHeading(), "Releasing the controls must restore first-person camera heading");
    require(driver.toggleThirdPerson(f.cars, rig.camera(), f.world) && driver.mapHeading() == heading,
            "Orbiting while parked must still show the car's front");
    const auto exit=viewer::vehicleExitState(f.cars,0,0,f.world,rig.player());
    require(exit.has_value(),"Prototype must have a clear walking exit");
    driver.followCar({},f.cars,rig.camera());
    rig.resumeWalking(*exit);
    require(!driver.driving() && !driver.thirdPerson() && !driver.mapHeading() && rig.walking(),"Leaving retained vehicle controls");
    require(glm::distance(rig.player().feet(), f.cars.pose(0).chassis.center) > 1.2f, "Exit must place player outside the chassis");
}
void cameraObstacles() {
    auto model = ground();
    interior_fixture::quad(model, {-10, 0, 3}, {10, 0, 3}, {10, 5, 3}, {-10, 5, 3}, "camera_wall");
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::CollisionWorld world(model);
    viewer::VehicleLayer cars(physics); cars.add({0, .8f, 0}); cars.setDriven(0, true); world.setVehicles(&cars);
    viewer::CameraRig rig(world, model.boundsMin, model.boundsMax, 1.5f);
    require(rig.enterWalking(glm::vec3(-1.8f, 1.7f, -.25f)), "Camera fixture must start beside car");
    viewer::VehiclePlayer driver; driver.followCar(0,cars,rig.camera());
    driver.toggleThirdPerson(cars, rig.camera(), world);
    const auto pivot = cars.pose(0).chassis.center + glm::vec3(0, .65f, 0);
    require(rig.camera().position().z > 1 && rig.camera().position().z < 2.9f &&
            world.lineOfSight(pivot, rig.camera().position()), "Chase camera must pull in before a wall behind the car");
}
void zombies() {
    viewer::VehicleZombieCollision impacts;
    for (float speed : {1.f, 9.f}) {
        Fixture f; f.tick(120);
        viewer::ZombieLayer zombies; zombies.assets.emplace_back(); zombies.instances.emplace_back(); zombies.attachPhysics(f.physics);
        auto& z = zombies.instances[0];
        z.restRoot = z.restTransform = z.transform = glm::translate(glm::mat4(1), glm::vec3(0, 0, -2.08f));
        zombies.rebuildSpatialIndex();
        const auto previous = f.cars.pose(0).chassis;
        // Give the chassis actual momentum, then exercise swept chassis contacts.
        f.cars.applyImpulse(0, {0, 0, -1100 * speed}, previous.center);
        f.cars.drive(0, 0, 0, false);
        for (int step = 0; step < 2; ++step) f.physics->step(1.f / 60, [&](float seconds) {
            f.cars.beforeStep(seconds); impacts.capture(f.cars);
        }, [&](float seconds) { impacts.resolve(f.cars, zombies, f.world, seconds, 0); });
        if (speed < 5) {
            std::cout << "pushed z=" << z.restRoot[3].z << '\n';
            require(!z.ragdoll && z.restRoot[3].z < -2.10f, "Slow impacts must move the living zombie away");
            std::vector<std::size_t> found; zombies.queryLivingNear(glm::vec3(z.restRoot[3]), .05f, found);
            require(found.size() == 1 && found[0] == 0, "Pushing must update the living-body spatial index");
        } else {
            require(z.ragdoll && zombies.ragdollCount() == 1, "Fast impacts must use the owning ragdoll handoff");
            std::vector<std::size_t> found; zombies.queryLivingNear({0, 0, -2.08f}, 3, found);
            require(found.empty(), "Impact ragdolls must leave the living-body index");
        }
    }
}
}
int main() {
    try { suspensionAndDrive(); accelerationAndGrip(); groundQueries(); passiveContactResistance(); crowdedStart(.61f); crowdedStart(1.f); reversePerformance(); steering(); frameRates(); obstacles(); player(); cameraObstacles(); zombies(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
