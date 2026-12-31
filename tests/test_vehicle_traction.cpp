#include "vehicle_traction.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <cmath>
#include <array>
#include <glm/gtc/quaternion.hpp>
#include <vector>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void contacts(bool wheelFirst) {
    viewer::PhysicsWorld world;
    b3World_SetGravity(world.id(), {0, 0, 0});
    b3BodyId wheel{}, floor{};
    auto* cylinder = b3CreateCylinder(.24f, .36f, -.12f, 24);
    const auto makeWheel = [&] {
        auto body = b3DefaultBodyDef(); body.type = b3_dynamicBody;
        body.position = {0, .355f, 0}; body.rotation = b3ComputeQuatBetweenUnitVectors(b3Vec3_axisY, b3Vec3_axisX);
        wheel = b3CreateBody(world.id(), &body);
        auto shape = b3DefaultShapeDef(); b3CreateHullShape(wheel, &shape, cylinder);
    };
    const auto makeFloor = [&] {
        auto body = b3DefaultBodyDef(); body.type = b3_kinematicBody; body.position = {0, -.25f, 0};
        floor = b3CreateBody(world.id(), &body);
        auto shape = b3DefaultShapeDef(); const auto hull = b3MakeBoxHull(10, .25f, 10);
        b3CreateHullShape(floor, &shape, &hull.base);
    };
    if (wheelFirst) { makeWheel(); makeFloor(); } else { makeFloor(); makeWheel(); }
    world.step(1.f / 60);
    auto state = viewer::sampleWheelTraction(wheel);
    require(state.motion == viewer::WheelMotion::Rolling, "Supported stationary tires must use rolling grip");
    // Wheel moves at 5 m/s relative to a platform moving at 3 m/s.
    b3Body_SetLinearVelocity(floor, {0, 0, -3});
    b3Body_SetLinearVelocity(wheel, {0, 0, -8});
    b3Body_SetAngularVelocity(wheel, {-5.f / .36f, 0, 0});
    state = viewer::sampleWheelTraction(wheel, state);
    require(state.motion == viewer::WheelMotion::Rolling && std::abs(state.forwardSpeed - 5) < .01f &&
            std::abs(state.longitudinalSlip) < .15f && std::abs(state.lateralSlip) < .01f,
            "A rolling wheel must cancel contact velocity relative to moving ground");
    b3Body_SetAngularVelocity(wheel, {0, 0, 0});
    const auto locked = viewer::sampleWheelTraction(wheel, state);
    require(locked.motion == viewer::WheelMotion::Sliding && std::abs(locked.longitudinalSlip) > 4.9f,
            "A locked wheel moving along the ground must be detected as sliding");
    b3Body_SetAngularVelocity(wheel, {-5.f / .36f, 0, 0});
    b3Body_SetLinearVelocity(wheel, {3, 0, -8});
    const auto sideways = viewer::sampleWheelTraction(wheel, locked);
    require(sideways.motion == viewer::WheelMotion::Sliding && std::abs(sideways.lateralSlip) > 2.9f &&
            !sideways.longitudinalSliding && sideways.friction == viewer::rollingTireFriction &&
            sideways.lateralFriction < viewer::lateralTireFriction &&
            sideways.lateralFriction >= viewer::slidingLateralTireFriction - .0001f,
            "A sideways skid must progressively lose lateral grip and retain forward rolling grip");
    b3Body_SetLinearVelocity(wheel, {0, 0, -8});
    state = viewer::sampleWheelTraction(wheel, sideways);
    require(state.motion == viewer::WheelMotion::Rolling && state.friction > locked.friction &&
            std::abs(locked.friction - viewer::slidingTireFriction) < .001f,
            "Regaining traction must restore peak grip after a developed locked-wheel skid");
    // Both slip speeds are between the thresholds for starting and ending a skid.
    b3Body_SetLinearVelocity(wheel, {.6f, 0, -8});
    b3Body_SetAngularVelocity(wheel, {-5.6f / .36f, 0, 0});
    const auto afterLock = viewer::sampleWheelTraction(wheel, locked);
    const auto afterSide = viewer::sampleWheelTraction(wheel, sideways);
    require(afterLock.longitudinalSliding && !afterLock.lateralSliding &&
            !afterSide.longitudinalSliding && afterSide.lateralSliding,
            "Only the previously sliding axis should stay in a skid at intermediate slip");
    // Changing telemetry history must never change the force limit.
    for (float direction : {-1.f, 1.f}) {
        float previousForward = viewer::rollingTireFriction, previousSide = viewer::lateralTireFriction;
        for (int n = 0; n <= 100; ++n) {
            const float slip = direction * n * .05f;
            b3Body_SetLinearVelocity(wheel, {0, 0, -8});
            b3Body_SetAngularVelocity(wheel, {-(5 + slip) / .36f, 0, 0});
            const auto forward = viewer::sampleWheelTraction(wheel);
            const auto forwardHistory = viewer::sampleWheelTraction(wheel, locked);
            require(forward.friction <= previousForward + .002f && previousForward - forward.friction < .07f &&
                    forward.friction == forwardHistory.friction && forward.lateralFriction == viewer::lateralTireFriction,
                    "Longitudinal grip must fade continuously without reducing pure lateral grip");
            previousForward = forward.friction;
            b3Body_SetAngularVelocity(wheel, {-5.f / .36f, 0, 0});
            b3Body_SetLinearVelocity(wheel, {slip, 0, -8});
            const auto side = viewer::sampleWheelTraction(wheel);
            const auto sideHistory = viewer::sampleWheelTraction(wheel, sideways);
            require(side.lateralFriction <= previousSide + .002f && previousSide - side.lateralFriction < .055f &&
                    side.lateralFriction == sideHistory.lateralFriction && side.friction == viewer::rollingTireFriction,
                    "Lateral grip must fade continuously without switching longitudinal grip");
            previousSide = side.lateralFriction;
        }
        require(std::abs(previousForward - viewer::slidingTireFriction) < .001f &&
                std::abs(previousSide - viewer::slidingLateralTireFriction) < .001f,
                "Large tire slips must converge to sliding grip");
    }
    b3Body_SetTransform(wheel, {0, 10, 0}, b3Body_GetRotation(wheel));
    world.step(1.f / 60);
    state = viewer::sampleWheelTraction(wheel, locked);
    require(state.motion == viewer::WheelMotion::Airborne && state.longitudinalSlip == 0 && state.lateralSlip == 0,
            "Airborne wheels must not retain a stale ground-slip classification");
    b3DestroyBody(wheel); b3DestroyHull(cylinder);
}
void loadedContacts() {
    viewer::PhysicsWorld world;
    auto body = b3DefaultBodyDef(); body.position = {0, -.25f, 0};
    const auto floor = b3CreateBody(world.id(), &body);
    auto shape = b3DefaultShapeDef(); const auto hull = b3MakeBoxHull(10, .25f, 10);
    b3CreateHullShape(floor, &shape, &hull.base);
    body.type = b3_dynamicBody; body.position = {0, .36f, 0};
    body.rotation = b3ComputeQuatBetweenUnitVectors(b3Vec3_axisY, b3Vec3_axisX);
    const auto wheel = b3CreateBody(world.id(), &body);
    auto* cylinder = b3CreateCylinder(.24f, .36f, -.12f, 24);
    b3CreateHullShape(wheel, &shape, cylinder);
    // Advancing at 30 and 60 fps must report the same fixed-step support force.
    for (float dt : {1.f / 30, 1.f / 60}) {
        float force = 0; int samples = 0;
        for (int frame = 0; frame < 120; ++frame) {
            world.step(dt, [&](float) { b3Body_SetAwake(wheel, true); }, [&](float seconds) {
                if (frame >= 60) { force += viewer::sampleWheelTraction(wheel, {}, seconds).normalForce; ++samples; }
            });
        }
        force /= samples;
        const float weight = b3Body_GetMass(wheel) * std::abs(b3World_GetGravity(world.id()).y);
        require(force > weight * .95f && force < weight * 1.05f,
                "Wheel contact impulses must measure the supported weight in newtons");
        const auto lightlyLoaded = viewer::sampleWheelTraction(wheel, {}, viewer::PhysicsWorld::fixedStepSeconds, weight * 2);
        const auto heavilyLoaded = viewer::sampleWheelTraction(wheel, {}, viewer::PhysicsWorld::fixedStepSeconds, weight * .5f);
        require(lightlyLoaded.friction > heavilyLoaded.friction &&
                lightlyLoaded.lateralFriction > heavilyLoaded.lateralFriction,
                "Grip per newton must decrease smoothly as tire load rises");
    }
    b3DestroyBody(wheel); b3DestroyBody(floor); b3DestroyHull(cylinder);
}
// A rotation-locked contact body measures the solver's actual drag independently
// of wheel motor/suspension behavior. Local X denotes the tire axle.
glm::vec3 drag(bool meshGround, bool triangleMaterial, bool overflow, float steering, glm::vec3 localVelocity,
               bool directional = true, bool forceSse2 = false) {
    viewer::PhysicsWorld world;
    if (forceSse2) b3World_EnableSSE2Fallback(world.id(), true);
    std::vector<b3BodyId> floors;
    b3MeshData* mesh = nullptr;
    auto floorShape = b3DefaultShapeDef(); floorShape.baseMaterial.friction = 1;
    auto material = b3DefaultSurfaceMaterial(); material.friction = .25f;
    if (triangleMaterial) { floorShape.materials = &material; floorShape.materialCount = 1; }
    if (meshGround) {
        std::array<b3Vec3, 4> vertices{{{-30, 0, -30}, {-30, 0, 30}, {30, 0, 30}, {30, 0, -30}}};
        std::array<int32_t, 6> indices{{0, 1, 2, 0, 2, 3}};
        std::array<uint8_t, 2> materials{{0, 0}};
        b3MeshDef def{}; def.vertices = vertices.data(); def.vertexCount = 4;
        def.indices = indices.data(); def.triangleCount = 2; def.materialIndices = materials.data();
        def.weldVertices = true; def.weldTolerance = .0001f; def.identifyEdges = true;
        mesh = b3CreateMesh(&def, nullptr, 0);
        auto body = b3DefaultBodyDef(); floors.push_back(b3CreateBody(world.id(), &body));
        b3CreateMeshShape(floors.back(), &floorShape, mesh, {1, 1, 1});
    } else {
        for (int i = 0; i < (overflow ? 32 : 1); ++i) {
            // Coincident static floors force graph overflow without introducing
            // pad edges that could physically obstruct the sliding test body.
            auto body = b3DefaultBodyDef(); body.position = {0, -.25f, 0};
            floors.push_back(b3CreateBody(world.id(), &body));
            const auto hull = b3MakeBoxHull(30.f, .25f, 30.f);
            b3CreateHullShape(floors.back(), &floorShape, &hull.base);
        }
    }
    auto bodyDef = b3DefaultBodyDef(); bodyDef.type = b3_dynamicBody; bodyDef.position = {0, .13f, 0};
    const auto orientation = glm::angleAxis(steering, glm::vec3(0, 1, 0));
    bodyDef.rotation = {{orientation.x, orientation.y, orientation.z}, orientation.w};
    const auto body = b3CreateBody(world.id(), &bodyDef);
    b3Body_SetFixedRotation(body, true);
    auto shapeDef = b3DefaultShapeDef(); shapeDef.baseMaterial.friction = 3;
    const auto hull = b3MakeBoxHull(.5f, .1f, .5f);
    const auto shape = b3CreateHullShape(body, &shapeDef, &hull.base);
    if (directional) b3Shape_SetFrictionAxle(shape, {1, 0, 0}, 2);
    for (int i = 0; i < 120; ++i) world.step(1.f / 60);
    const auto velocity = orientation * localVelocity;
    b3Body_SetLinearVelocity(body, {velocity.x, velocity.y, velocity.z});
    world.step(1.f / 60);
    if (overflow) require(b3World_GetCounters(world.id()).colorCounts[23] > 0,
                          "Directional-friction fixture must exercise the scalar overflow solver");
    for (int i = 0; i < 5; ++i) world.step(1.f / 60);
    const auto final = b3Body_GetLinearVelocity(body);
    const auto localFinal = glm::conjugate(orientation) * glm::vec3(final.x, final.y, final.z);
    b3DestroyBody(body);
    for (auto floor : floors) b3DestroyBody(floor);
    if (mesh) b3DestroyMesh(mesh);
    return localVelocity - localFinal;
}
// A single static floor puts these independent contacts in the same solver
// color. Ordinary shapes must keep their circular grip beside a tire.
void mixedContacts(bool forceSse2) {
    viewer::PhysicsWorld world;
    if (forceSse2) b3World_EnableSSE2Fallback(world.id(), true);
    auto def = b3DefaultBodyDef();
    def.position = {0, -.25f, 0};
    auto material = b3DefaultShapeDef();
    material.baseMaterial.friction = 1;
    const auto floor = b3MakeBoxHull(12, .25f, 12);
    b3CreateHullShape(b3CreateBody(world.id(), &def), &material, &floor.base);
    def.type = b3_dynamicBody;
    def.fixedRotation = true;
    const auto pad = b3MakeBoxHull(.5f, .1f, .5f);
    std::array<b3BodyId, 8> bodies{};
    for (int i = 0; i < 8; ++i) {
        def.position = {2.f * i - 7.f, .1f, 0};
        bodies[i] = b3CreateBody(world.id(), &def);
        const auto shape = b3CreateHullShape(bodies[i], &material, &pad.base);
        if (i % 2) b3Shape_SetFrictionAxle(shape, b3Vec3_axisX, .25f);
    }
    for (int i = 0; i < 60; ++i) world.step(1.f / 60);
    for (auto body : bodies) b3Body_SetLinearVelocity(body, {8, 0, 0});
    for (int i = 0; i < 6; ++i) world.step(1.f / 60);
    for (int i = 0; i < 8; ++i) {
        // The default mixer gives coefficients 1 and sqrt(.25) respectively.
        const float drag = 8.f - b3Body_GetLinearVelocity(bodies[i]).x;
        require(std::abs(drag - (i % 2 ? .49f : .98f)) < .03f,
                "A tire changed the grip of another shape in its solver batch");
    }
}
void directionalSolver() {
    mixedContacts(false);
    mixedContacts(true);
    for (int mode = 0; mode < 4; ++mode) for (float steering : {0.f, .7f, 1.5707963f}) {
        const bool mesh = mode == 1 || mode == 2, materials = mode == 2, overflow = mode == 3;
        const auto roll = drag(mesh, materials, overflow, steering, {0, 0, -8});
        const auto sideways = drag(mesh, materials, overflow, steering, {8, 0, 0});
        std::cout << "directional mode=" << mode << " steer=" << steering << " drag=" << -roll.z << ',' << sideways.x << '\n';
        require(-roll.z > sideways.x * 1.1f && -roll.z < sideways.x * 1.4f,
                "Rolling-axis grip must exceed sideways grip and follow steering on every solver path");
        require(std::abs(roll.x) < .03f && std::abs(sideways.z) < .03f,
                "Directional friction must oppose motion without introducing cross-axis drift");
        const auto diagonal = drag(mesh, materials, overflow, steering, {8, 0, -8});
        if (mode == 0) {
            const auto fallback = drag(false, false, false, steering, {8, 0, -8}, true, true);
            require(glm::distance(fallback, diagonal) < .01f,
                    "The SSE2 solver must preserve directional grip at every steering angle");
        }
        const float grip = std::hypot(diagonal.x / sideways.x, diagonal.z / roll.z);
        require(grip > .85f && grip < 1.05f,
                "Diagonal motion must share an elliptical grip budget instead of doubling both axis limits");
    }
    const auto forward = drag(false, false, false, .7f, {0, 0, -8}, false);
    const auto sideways = drag(false, false, false, .7f, {8, 0, 0}, false);
    require(std::abs(-forward.z - sideways.x) < .01f,
            "Shapes without a friction axle must retain isotropic friction");
    const auto base = drag(true, false, false, 0, {0, 0, -8});
    const auto reduced = drag(true, true, false, 0, {0, 0, -8});
    require(-reduced.z < -base.z * .7f, "Directional tires must still respect per-triangle ground material friction");
}

}
int main() {
    try { contacts(false); contacts(true); loadedContacts(); directionalSolver(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
