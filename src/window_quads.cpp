#include "window_quads.hpp"
#include "shader_program.hpp"

#include <limits>

namespace viewer {
namespace {
static_assert(sizeof(WindowQuad) == 36);

bool encode(const Primitive& mesh, const std::uint32_t* indices, WindowQuad& result) {
    for (unsigned i = 0; i < 6; ++i)
        if (indices[i] >= mesh.vertices.size()) return false;
    const auto& first = mesh.vertices[indices[0]];
    const auto normal = first.normal;
    // Exported ENU and runtime Y-up meshes have different vertical axes.
    // Keep the source components exactly, before applying the node transform.
    if (normal.z != 0 && normal.y != 0) return false;
    auto low = first.position, high = low;
    for (unsigned i = 1; i < 6; ++i) {
        const auto p = mesh.vertices[indices[i]].position;
        low = glm::min(low, p);
        high = glm::max(high, p);
    }
    result.low = {low, normal.x};
    result.high = {high, normal.z == 0 ? normal.y : normal.z};
    result.corners = normal.z == 0 ? 0u : (1u << 30);
    for (unsigned i = 0; i < 6; ++i) {
        const auto& v = mesh.vertices[indices[i]];
        if (v.normal != normal || v.color != glm::vec4(1)) return false;
        // Five bits choose XYZ endpoints and the original frame UV. Preserve
        // both diagonals, opposite winding and the untextured (0,0) case.
        unsigned bits = 0;
        for (int axis = 0; axis < 3; ++axis) {
            if (v.position[axis] == high[axis]) bits |= 1u << axis;
            else if (v.position[axis] != low[axis]) return false;
        }
        for (int axis = 0; axis < 2; ++axis) {
            if (v.uv[axis] == 1) bits |= 8u << axis;
            else if (v.uv[axis] != 0) return false;
        }
        result.corners |= bits << (5 * i);
    }
    return true;
}
} // namespace

bool appendWindowQuads(const Primitive& mesh, std::vector<WindowQuad>& records) {
    const auto first = records.size();
    if (mesh.indices.empty() || mesh.indices.size() % 6 ||
        first > std::numeric_limits<GLuint>::max()) return false;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 6) {
        WindowQuad record;
        if (!encode(mesh, mesh.indices.data() + i, record)) {
            records.resize(first);
            return false;
        }
        records.push_back(record);
    }
    return true;
}

void WindowQuadBuffer::upload(const std::vector<WindowQuad>& records, const std::filesystem::path& shaders) {
    program = createShaderProgram(shaders / "window.vert", shaders / "basic.frag",
                                  "#define TOWN_GEOMETRY 1\n#define TOWN_BUILDINGS 1\n#define ZOMBIE_WOUNDS 0");
    uniforms = BasicShaderUniforms(program);
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, records.size() * sizeof(WindowQuad), records.data(), GL_STATIC_DRAW);
    for (GLuint i = 0; i < 3; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribDivisor(i, 1);
    }
}

void WindowQuadBuffer::draw(GLuint first, GLsizei count) const {
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    // OpenGL 3.3 lacks baseInstance. Move the start of the three attributes
    // together, without per-building buffers or per-frame instance uploads.
    const auto offset = std::uintptr_t(first) * sizeof(WindowQuad);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(WindowQuad), reinterpret_cast<const void*>(offset));
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(WindowQuad),
                          reinterpret_cast<const void*>(offset + offsetof(WindowQuad, high)));
    glVertexAttribIPointer(2, 1, GL_UNSIGNED_INT, sizeof(WindowQuad),
                           reinterpret_cast<const void*>(offset + offsetof(WindowQuad, corners)));
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, count);
}

WindowQuadBuffer::~WindowQuadBuffer() {
    if (program) glDeleteProgram(program);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (buffer) glDeleteBuffers(1, &buffer);
}

} // namespace viewer
