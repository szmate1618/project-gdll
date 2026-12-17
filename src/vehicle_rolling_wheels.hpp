#pragma once
#include "vehicle_config.hpp"
#include "vehicle_wheel_detail.hpp"

namespace viewer {
struct WheelMount {
    glm::vec3 offset; // Visual hub minus physical anchor in chassis metres.
    float widthScale = 1, radiusScale = 1;
};

// Each type shares one right-facing wheel. Atlas cars keep a static
// [chassis, road wheels] buffer. Rounded cars replace tagged draws instead.
struct RollingWheels {
    std::vector<WheelMount> mounts;
    std::optional<VehicleWheelProfile> rounded;
    glm::vec4 frontWheelWell{0}; // Inner X, center YZ, squared radius. Zero disables masking.
    std::size_t bodyIndices = 0;
    Primitive prototype;
};

// Measure the mount points and rejoin split atlas draws when applicable.
// Leave untagged or incompatible models intact. Build tread on demand.
std::optional<RollingWheels> prepareRollingWheels(Model& model, const VehicleConfig& config);
Primitive rollingWheelMesh(const RollingWheels& wheels);
bool wheelsAtRestPose(const glm::mat4& chassis, const std::array<glm::mat4,4>& poses,
                      const VehicleConfig& config);
void appendRollingWheels(const RollingWheels& wheels, const glm::mat4& chassis,
                         const std::array<glm::mat4,4>& poses, std::vector<glm::mat4>& instances);
}
