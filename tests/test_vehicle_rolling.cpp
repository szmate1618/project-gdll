#include "physics_world.hpp"
#include "vehicle_traction.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void coast(bool meshGround, bool wheelFirst, bool overflow, float heading, float direction, float seconds, int substeps,
           bool forceSse2 = false) {
    viewer::PhysicsWorld world;
    if (forceSse2) b3World_EnableSSE2Fallback(world.id(), true);
    b3BodyId wheel{};
    b3MeshData* mesh = nullptr;
    auto* cylinder = b3CreateCylinder(.24f, .36f, -.12f, 24);
    const auto yaw = glm::angleAxis(heading, glm::vec3(0, 1, 0));
    const auto axleRotation = yaw * glm::angleAxis(-glm::half_pi<float>(), glm::vec3(0, 0, 1));
    const auto axle = yaw * glm::vec3(1, 0, 0);
    const auto velocity = yaw * glm::vec3(0, 0, -10 * direction);
    const auto makeWheel = [&] {
        auto body = b3DefaultBodyDef(); body.type = b3_dynamicBody; body.allowFastRotation = true;
        body.position = {0, .36f, 0}; body.rotation = {{axleRotation.x, axleRotation.y, axleRotation.z}, axleRotation.w};
        wheel = b3CreateBody(world.id(), &body);
        auto shape = b3DefaultShapeDef();
        const auto tire = b3CreateHullShape(wheel, &shape, cylinder);
        b3Shape_SetTireAxle(tire, {0, 1, 0});
        b3Shape_SetFrictionAxle(tire, {0, 1, 0}, .6f);
        // Keep an isolated wheel upright while leaving its actual rolling axis free.
        auto anchor = b3DefaultBodyDef();
        anchor.position = body.position;
        auto lock = b3DefaultMotionLockJointDef();
        lock.base.bodyIdA = b3CreateBody(world.id(), &anchor);
        lock.base.bodyIdB = wheel;
        lock.base.localFrameB.q = b3MakeQuatFromAxisAngle({1, 0, 0}, -glm::half_pi<float>());
        lock.base.localFrameA.q = b3MulQuat(body.rotation, lock.base.localFrameB.q);
        lock.lockAngularXY = true;
        b3CreateMotionLockJoint(world.id(), &lock);
    };
    const auto makeGround = [&] {
        auto shape = b3DefaultShapeDef();
        if (meshGround) {
            b3Vec3 vertices[] = {{-100, 0, -100}, {-100, 0, 100}, {100, 0, 100}, {100, 0, -100}};
            int32_t indices[] = {0, 1, 2, 0, 2, 3};
            b3MeshDef definition{}; definition.vertices = vertices; definition.vertexCount = 4;
            definition.indices = indices; definition.triangleCount = 2; definition.identifyEdges = true;
            mesh = b3CreateMesh(&definition, nullptr, 0);
            require(mesh != nullptr, "Cannot create rolling test mesh");
            auto body = b3DefaultBodyDef(); const auto floor = b3CreateBody(world.id(), &body);
            b3CreateMeshShape(floor, &shape, mesh, {1, 1, 1});
        } else for (int i = 0; i < (overflow ? 32 : 1); ++i) {
            auto body = b3DefaultBodyDef(); body.position = {0, -1, 0};
            const auto floor = b3CreateBody(world.id(), &body);
            const auto hull = b3MakeBoxHull(100, 1, 100); b3CreateHullShape(floor, &shape, &hull.base);
        }
    };
    if (wheelFirst) { makeWheel(); makeGround(); } else { makeGround(); makeWheel(); }
    for (int i = 0; i < 120; ++i) b3World_Step(world.id(), seconds, substeps);
    b3Body_SetLinearVelocity(wheel, {velocity.x, velocity.y, velocity.z});
    b3Body_SetAngularVelocity(wheel, {-10 * direction * axle.x / .36f, 0, -10 * direction * axle.z / .36f});
    auto* recording = overflow ? b3CreateRecording(1024 * 1024 * 16) : nullptr;
    if (recording) b3World_StartRecording(world.id(), recording);
    float support = 0; int samples = 0;
    for (int frame = 0; frame < int(3 / seconds); ++frame) {
        b3World_Step(world.id(), seconds, substeps);
        const auto normal = viewer::sampleWheelTraction(wheel, {}, seconds * viewer::PhysicsWorld::subStepCount / substeps);
        support += normal.normalForce; ++samples;
    }
    if (recording) {
        b3World_StopRecording(world.id());
        const bool replayed = b3ValidateReplay(b3Recording_GetData(recording), b3Recording_GetSize(recording), 1);
        b3DestroyRecording(recording);
        require(replayed, "Tire contact settings and cached anchors must survive snapshot-seeded replay");
    }
    const auto final = b3Body_GetLinearVelocity(wheel);
    const float speed = glm::dot(glm::vec3(final.x, final.y, final.z), velocity / 10.f);
    const float weight = b3Body_GetMass(wheel) * 9.8f;
    std::cout << "rolling mesh=" << meshGround << " first=" << wheelFirst << " overflow=" << overflow
              << " dt=" << seconds << " substeps=" << substeps << " speed=" << speed
              << " support/weight=" << support / samples / weight << '\n';
    require(speed > 9.8f && speed < 10.1f, "A free rolling tire must retain momentum without fictitious tread-anchor drag");
    const auto position = b3Body_GetPosition(wheel);
    require(position.y > .35f && position.y < .37f && std::abs(final.y) < .1f,
            "A rolling tire must stay supported at its radius without rising or sinking");
    if (overflow) require(b3World_GetCounters(world.id()).colorCounts[23] > 0,
                          "Rolling fixture must exercise the scalar overflow solver");
    b3DestroyBody(wheel); b3DestroyHull(cylinder);
    if (mesh) b3DestroyMesh(mesh);
}
}
int main() {
    try {
        for (bool mesh : {false, true}) for (bool first : {false, true})
            for (float direction : {-1.f, 1.f}) for (int substeps : {1, 4})
                coast(mesh, first, false, 0, direction, 1.f / 60, substeps);
        coast(false, false, true, 0, 1, 1.f / 60, 4);
        coast(true, false, false, glm::half_pi<float>(), 1, 1.f / 120, 4);
        // Exercise the four-lane solver even on AVX2 machines.
        coast(false, true, false, glm::half_pi<float>(), 1, 1.f / 60, 4, true);
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
