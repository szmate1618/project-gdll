#pragma once

#include "opengl.hpp"
#include <filesystem>
#include <glm/glm.hpp>

namespace viewer {

// Draw both cloud layers using the sky pass's VAO and clear-depth test.
class CloudRenderer {
public:
    explicit CloudRenderer(const std::filesystem::path& shaders);
    ~CloudRenderer();
    CloudRenderer(const CloudRenderer&) = delete;
    CloudRenderer& operator=(const CloudRenderer&) = delete;

    void draw(const glm::mat3& rays, glm::vec3 light, glm::vec3 horizon, float night,
              float twilight, bool raining, double seconds) const;

private:
    GLuint program_ = 0, texture_ = 0;
    GLint rays_, drift_, light_, shade_, highlight_, raining_;
};

} // namespace viewer
