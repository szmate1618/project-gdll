#pragma once

#include "atmosphere.hpp"
#include "camera.hpp"
#include "opengl.hpp"
#include "visibility.hpp"
#include <filesystem>

namespace viewer {

// Deferred until dusk. One immutable vertex buffer holds the billboard and
// terrain patch for each working lamp. Flicker uses the scene animation clock.
class StreetlightRenderer {
public:
    explicit StreetlightRenderer(const std::filesystem::path& poles) : pending_(poles) {}
    ~StreetlightRenderer();
    StreetlightRenderer(const StreetlightRenderer&) = delete;
    StreetlightRenderer& operator=(const StreetlightRenderer&) = delete;

    void draw(const std::filesystem::path& shaders, const Camera& camera, const glm::mat4& view,
              const glm::mat4& projection, const glm::mat4& projectionView, const Atmosphere& atmosphere,
              float brightness, double seconds);

private:
    void initialize(const std::filesystem::path& shaders);
    std::filesystem::path pending_;
    struct Range { GLint first; GLsizei count; };
    VisibilityIndex index_;
    std::vector<Range> ranges_;
    std::vector<std::size_t> visible_;
    std::vector<GLint> first_;
    std::vector<GLsizei> counts_;
    GLuint vao_ = 0, buffer_ = 0, program_ = 0;
    GLint view_, projection_, time_, brightness_, haze_, fog_;
};

} // namespace viewer
