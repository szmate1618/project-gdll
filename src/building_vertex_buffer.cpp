#include "building_vertex_buffer.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace viewer {
namespace {
struct IndexedVertex {
    glm::vec3 position;
    std::uint32_t normal;
    glm::u8vec4 color;
};
static_assert(sizeof(IndexedVertex) == 20);
static_assert(sizeof(glm::vec3) == 12);

using NormalBits = std::array<std::uint32_t, 3>;
struct NormalHash {
    std::size_t operator()(const NormalBits& bits) const noexcept {
        std::size_t h = 0;
        for (auto v : bits) h ^= v + 0x9e3779b9u + (h << 6) + (h >> 2);
        return h;
    }
};

template<class T>
void uploadPage(std::vector<T>& vertices) {
    constexpr bool indexed = std::is_same_v<T, IndexedVertex>;
    // These draws have one instance. A single zero attribute per page supplies
    // all UVs, even for base-vertex draws. A vec2 input defaults W to 1, while
    // four zero bytes give W=0 for the indexed layout (see basic.vert).
    const auto zero = vertices.size() * sizeof(T) + offsetof(T, color);
    vertices.push_back({});
    vertices.back().color = glm::u8vec4(0);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(T)), vertices.data(), GL_STATIC_DRAW);
    vertices.pop_back();
    for (GLuint i = 0; i < 4; ++i) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(T), nullptr);
    glVertexAttribPointer(1, indexed ? 1 : 3, indexed ? GL_UNSIGNED_INT : GL_FLOAT, GL_FALSE,
                          sizeof(T), reinterpret_cast<void*>(offsetof(T, normal)));
    glVertexAttribPointer(2, indexed ? 4 : 2, GL_UNSIGNED_BYTE, GL_FALSE, 4, reinterpret_cast<void*>(zero));
    glVertexAttribDivisor(2, 1);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(T), reinterpret_cast<void*>(offsetof(T, color)));
}
} // namespace

struct BuildingNormalTable::Builder {
    std::size_t capacity = 0;
    std::vector<glm::vec3> normals;
    std::unordered_map<NormalBits, std::uint32_t, NormalHash> indices;
    std::vector<IndexedVertex> page;

    bool encode(const std::vector<SolidBuildingVertex>& vertices) {
        if (!capacity) return false;
        const auto start = normals.size();
        page.clear();
        page.reserve(vertices.size() + 1);
        for (const auto& v : vertices) {
            const auto bits = glm::floatBitsToUint(v.normal);
            const auto [it, added] = indices.try_emplace({bits.x, bits.y, bits.z}, std::uint32_t(normals.size()));
            if (added) {
                if (normals.size() == capacity) {
                    // Preserve earlier pages. Store this and all later pages with
                    // inline float normals, without any partial indices.
                    normals.resize(start);
                    indices.clear();
                    capacity = 0;
                    return false;
                }
                normals.push_back(v.normal);
            }
            page.push_back({v.position, it->second, v.color});
        }
        return true;
    }
};

std::size_t BuildingNormalTable::supportedEntries() {
    GLint major = 0, limit = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    // RGB32F buffer textures became core after the viewer's 3.3 minimum.
    if (major < 4 && !glfwExtensionSupported("GL_ARB_texture_buffer_object_rgb32")) return 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &limit);
    // Attribute 1 is converted to float so it can also carry regular normals.
    return std::size_t(std::clamp(limit, 0, 1 << 24));
}

BuildingNormalTable::BuildingNormalTable(std::size_t maxEntries) : builder_(std::make_unique<Builder>()) {
    builder_->capacity = std::min(maxEntries, supportedEntries());
}

BuildingNormalTable::~BuildingNormalTable() {
    if (texture_) glDeleteTextures(1, &texture_);
    if (buffer_) glDeleteBuffers(1, &buffer_);
}

void BuildingNormalTable::upload(std::vector<SolidBuildingVertex>& vertices) {
    if (builder_ && builder_->encode(vertices)) uploadPage(builder_->page);
    else uploadPage(vertices);
}

void BuildingNormalTable::finish() {
    auto data = std::move(builder_);
    if (!data || data->normals.empty()) return;
    glGenBuffers(1, &buffer_);
    glBindBuffer(GL_TEXTURE_BUFFER, buffer_);
    glBufferData(GL_TEXTURE_BUFFER, GLsizeiptr(data->normals.size() * sizeof(glm::vec3)),
                 data->normals.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    glGenTextures(1, &texture_);
    bind();
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGB32F, buffer_);
    glActiveTexture(GL_TEXTURE0);
}

void BuildingNormalTable::bind() const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_BUFFER, texture_);
}

} // namespace viewer
