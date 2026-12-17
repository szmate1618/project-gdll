#pragma once

#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace vehicle_fixture {
constexpr float stepSeconds = 1.f / 60;
inline void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
struct Road {
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    b3MeshData* mesh = nullptr;
    b3BodyId floor{};
    viewer::VehicleLayer cars;

    explicit Road(const viewer::VehicleConfig& config, bool bump = false, float extent = 250) : cars(physics, {config}) {
        // Match the town's triangle ground and material, without loading map assets.
        std::vector<b3Vec3> vertices;
        std::vector<int32_t> indices;
        const std::vector<glm::vec2> sections = bump ?
            std::vector<glm::vec2>{{extent, 0}, {-10, 0}, {-11, .08f}, {-12, .08f}, {-13, 0}, {-extent, 0}} :
            std::vector<glm::vec2>{{extent, 0}, {-extent, 0}};
        for (const auto section : sections) {
            vertices.push_back({-80, section.y, section.x}); vertices.push_back({80, section.y, section.x});
            if (vertices.size() < 4) continue;
            const auto a = static_cast<int32_t>(vertices.size()) - 4;
            indices.insert(indices.end(), {a, a + 1, a + 3, a, a + 3, a + 2});
        }
        b3MeshDef definition{};
        definition.vertices = vertices.data(); definition.vertexCount = static_cast<int32_t>(vertices.size());
        definition.indices = indices.data(); definition.triangleCount = static_cast<int32_t>(indices.size() / 3);
        definition.weldVertices = true; definition.weldTolerance = .0001f;
        definition.identifyEdges = true;
        mesh = b3CreateMesh(&definition, nullptr, 0);
        require(mesh != nullptr, "Cannot create handling fixture ground");
        auto body = b3DefaultBodyDef(); floor = b3CreateBody(physics->id(), &body);
        auto shape = b3DefaultShapeDef(); shape.baseMaterial.friction = .6f;
        b3CreateMeshShape(floor, &shape, mesh, {1, 1, 1});
        cars.add({0, .8f, 0}); cars.setDriven(0, true);
        tick(120);
        require(cars.groundedWheels(0) == (config.id=="ural_4320" ? 6 : 4),
                config.name + ": fixture must load all tires");
    }
    ~Road() {
        b3DestroyBody(floor);
        b3DestroyMesh(mesh);
    }
    void tick(int frames) {
        for (int i = 0; i < frames; ++i)
            physics->step(stepSeconds, [&](float seconds) { cars.beforeStep(seconds); });
    }
};
} // namespace vehicle_fixture
