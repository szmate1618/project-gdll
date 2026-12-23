#pragma once

#include "basic_shader_uniforms.hpp"
#include "model.hpp"

namespace viewer {

// Each pair of source triangles keeps its six corners in submission order.
// The two vec4s contain the local position extrema and two normal components.
struct WindowQuad {
    glm::vec4 low, high;
    std::uint32_t corners;
};

// A single unsupported corner leaves the entire draw on its original mesh.
bool appendWindowQuads(const Primitive& mesh, std::vector<WindowQuad>& records);

// Static glass only. Modified buildings continue to use their streamed meshes.
class WindowQuadBuffer {
public:
    WindowQuadBuffer() = default;
    WindowQuadBuffer(const WindowQuadBuffer&) = delete;
    WindowQuadBuffer& operator=(const WindowQuadBuffer&) = delete;
    ~WindowQuadBuffer();
    void upload(const std::vector<WindowQuad>& records, const std::filesystem::path& shaders);
    void draw(GLuint first, GLsizei count) const;

    GLuint program = 0, buffer = 0;
    BasicShaderUniforms uniforms;
private:
    GLuint vao_ = 0;
};

} // namespace viewer
