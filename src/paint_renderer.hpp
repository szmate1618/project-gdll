#pragma once

#include "basic_shader_uniforms.hpp"
#include "paint_geometry.hpp"
#include <filesystem>
#include <unordered_map>

namespace viewer {
class Camera;
class PaintRenderer {
public:
    explicit PaintRenderer(const std::filesystem::path& shaders);
    ~PaintRenderer();
    PaintRenderer(const PaintRenderer&)=delete;
    PaintRenderer& operator=(const PaintRenderer&)=delete;
    GLuint program() const { return program_; }
    const BasicShaderUniforms& uniforms() const { return uniforms_; }
    void warmDraw();
    void draw(const Camera& camera,float aspect,const CollisionWorld& world,const PaintLayer& paint,
              const std::vector<PaintStroke>* preview);
private:
    void submit(const Camera& camera, float aspect, const PaintVertex* vertices, std::size_t count);
    // Preserve deposition order even where two colors overlap. Consecutive
    // nearby strokes share a culling bound and a lazily clipped triangle list.
    struct Batch {
        glm::vec3 low, high;
        std::size_t first, end, built;
        std::uint64_t revision;
        std::vector<PaintVertex> mesh;
    };
    std::vector<Batch> batches_;
    std::vector<PaintVertex> visible_;
    std::unordered_map<std::uint32_t,std::vector<PaintVertex>> bulletMeshes_;
    std::uint64_t bulletRevision_=0;
    const PaintLayer* layer_=nullptr;
    std::uint64_t generation_=0;
    GLuint program_=0,vao_=0,buffer_=0;
    BasicShaderUniforms uniforms_;
};
} // namespace viewer
