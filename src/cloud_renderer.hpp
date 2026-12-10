#pragma once

#include "sky_renderer.hpp"
#include <filesystem>
#include <glm/glm.hpp>
#include <string_view>

namespace viewer {

// Draw both cloud layers using the sky pass's VAO and clear-depth test.
class CloudRenderer {
public:
    CloudRenderer(const std::filesystem::path& shaders, std::string_view fogSource);
    ~CloudRenderer();
    CloudRenderer(const CloudRenderer&) = delete;
    CloudRenderer& operator=(const CloudRenderer&) = delete;

    void draw(const glm::mat3& rays, glm::vec3 light, const SkyFog& fog, float night,
              float twilight, float overcast, float opacity, double seconds) const;

private:
    GLuint program_ = 0, texture_ = 0;
    SkyFogUniforms fog_;
    GLint rays_, drift_, light_, shade_, highlight_, cover_;
};

} // namespace viewer
