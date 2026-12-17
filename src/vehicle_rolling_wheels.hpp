#pragma once
#include "model.hpp"
#include "vehicle_config.hpp"

namespace viewer {
// The static index buffer is [chassis, all road wheels]. A posed car draws
// only the prefix, then shares one right-facing wheel with other nearby cars.
struct RollingWheels {
    std::size_t bodyIndices = 0;
    std::vector<glm::vec3> offsets; // Visual hub minus physical anchor in chassis metres.
    Primitive prototype;
};

// Rejoin the two atlas draws for parked and distant cars. Leave untagged
// or incompatible models intact. The optional round tread is built on demand.
std::optional<RollingWheels> prepareRollingWheels(Model& model, const VehicleConfig& config);
Primitive rollingWheelMesh(const RollingWheels& wheels);
bool wheelsAtRestPose(const glm::mat4& chassis, const std::array<glm::mat4,4>& poses,
                      const VehicleConfig& config);
void appendRollingWheels(const RollingWheels& wheels, const glm::mat4& chassis,
                         const std::array<glm::mat4,4>& poses, std::vector<glm::mat4>& instances);
}
