#pragma once
#include "opengl.hpp"
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace viewer {
class CollisionWorld;
struct VehicleConfig;
struct RollingWheels;

class VehiclePatchRenderer {
public:
    static constexpr float range = 22.f;
    VehiclePatchRenderer(const std::filesystem::path& shaders, const CollisionWorld& ground);
    ~VehiclePatchRenderer();
    VehiclePatchRenderer(const VehiclePatchRenderer&) = delete;
    VehiclePatchRenderer& operator=(const VehiclePatchRenderer&) = delete;
    void reset() { cache_.clear(); }
    void beginFrame(glm::vec3 eye) { eye_ = eye; instances_.clear(); reflections_ = 0; }
    void add(std::size_t id, std::uint64_t revision, float distance, const VehicleConfig& config,
             const glm::mat4& chassis, const std::array<glm::mat4,4>& wheels, const RollingWheels* rolling);
    void draw(const glm::mat4& projectionView, glm::vec3 sky);
    std::size_t reflections() const { return reflections_; }
    std::size_t contacts() const { return instances_.size() - reflections_; }
private:
    void reflectCabWindows(const glm::mat4& chassis, float fade);
    struct Patch {
        glm::vec4 centerOpacity;
        glm::vec3 across;
        glm::vec4 along; // XYZ half-axis, W sky contribution (zero for a contact).
    };
    struct Fit {
        std::uint64_t revision = 0;
        std::vector<Patch> patches;
    };
    const CollisionWorld& ground_;
    std::unordered_map<std::size_t, Fit> cache_;
    std::vector<Patch> instances_;
    glm::vec3 eye_{0};
    std::size_t reflections_ = 0;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0;
    GLint projectionView_ = -1, sky_ = -1;
};
}
