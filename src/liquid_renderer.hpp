#pragma once

#include "camera.hpp"
#include "basic_shader_uniforms.hpp"
#include "opengl.hpp"
#include "liquid_geometry.hpp"
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace viewer {
struct GroundItemPose;
struct LiquidDropPose;
struct LiquidStain;

// Clipped contents establish opaque depth before sorted transparent container
// walls, droplets and floor splats. Geometry uses world metres.
class LiquidRenderer {
public:
    explicit LiquidRenderer(const std::filesystem::path& shaders);
    ~LiquidRenderer();
    LiquidRenderer(const LiquidRenderer&) = delete;
    LiquidRenderer& operator=(const LiquidRenderer&) = delete;
    // The scene renderer prepares its lighting on this linked basic program.
    GLuint program() const { return program_; }
    const BasicShaderUniforms& uniforms() const { return uniforms_; }
    void draw(const Camera& camera, float aspect, const std::vector<GroundItemPose>& items,
              const std::vector<LiquidDropPose>& drops, const std::vector<LiquidStain>& stains);
private:
    struct Vertex {
        glm::vec3 position, normal;
        glm::vec4 color;
    };
    struct Triangle {
        Vertex a, b, c;
        float distance = 0;
    };
    struct Contents {
        std::string shape;
        glm::quat rotation{1,0,0,0};
        float fillLitres = -1;
        LiquidGeometry geometry;
    };
    void release() noexcept;
    GLuint program_ = 0, vao_ = 0, vertices_ = 0;
    BasicShaderUniforms uniforms_;
    std::map<std::string,std::vector<Triangle>> shellCache_;
    std::map<std::uint64_t,Contents> contentsCache_;
    std::vector<Triangle> triangles_;
    std::vector<Vertex> scratch_, opaque_;
};
} // namespace viewer
