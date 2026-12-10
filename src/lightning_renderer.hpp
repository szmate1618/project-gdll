#pragma once

#include "camera.hpp"
#include "day_night.hpp"
#include "opengl.hpp"
#include <filesystem>

namespace viewer {

// The background pass pins depth to the clear value and disables culling.
// One instanced draw covers the channel, its forks and their glow.
class LightningRenderer {
public:
    explicit LightningRenderer(const std::filesystem::path& shaders);
    ~LightningRenderer();
    LightningRenderer(const LightningRenderer&) = delete;
    LightningRenderer& operator=(const LightningRenderer&) = delete;

    void draw(const Camera& camera, const glm::mat4& projectionView,
              LightningStrike strike, const Atmosphere& atmosphere);

private:
    void prepare(const Camera& camera, LightningStrike strike);

    GLuint program_ = 0, vao_ = 0, buffer_ = 0;
    GLint transform_, intensity_, fog_;
    GLsizei segments_ = 0;
    std::uint32_t seed_ = 0;
    glm::mat4 plane_{1.f};
};

} // namespace viewer
