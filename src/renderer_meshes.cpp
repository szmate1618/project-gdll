#include "renderer.hpp"
#include "building_batch.hpp"
#include "building_vertex_buffer.hpp"
#include "window_quads.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace viewer {
namespace {
// Town meshes often contain hundreds of thousands of vertices with white
// or palette colors. Keep positions, normals and UVs at source precision.
struct TownVertex {
    glm::vec3 position, normal;
    glm::vec2 uv;
    glm::u8vec4 color;
};

template<class T>
bool packTownVertices(const std::vector<Vertex>& vertices, std::vector<T>& packed) {
    packed.clear();
    packed.reserve(vertices.size());
    for (const auto& v : vertices) {
        const auto bytes = glm::round(v.color * 255.f);
        // Keep authored gradients, HDR colors and mask alpha lossless.
        if (glm::vec4(glm::clamp(bytes, 0.f, 255.f)) / 255.f != v.color) return false;
        if constexpr (std::is_same_v<T, SolidBuildingVertex>) {
            if (v.uv != glm::vec2(0)) return false;
            packed.push_back({v.position, v.normal, glm::u8vec4(bytes)});
        } else {
            packed.push_back({v.position, v.normal, v.uv, glm::u8vec4(bytes)});
        }
    }
    return true;
}

template<class T>
void uploadStatic(GLenum target, const std::vector<T>& data) {
    glBufferData(target, static_cast<GLsizeiptr>(data.size() * sizeof(T)), data.data(), GL_STATIC_DRAW);
}
} // namespace

// Keep one staging page per vertex layout. Only the local indices are
// narrowed. A page may contain more than 65,536 vertices across its meshes.
template<class T>
struct Renderer::BuildingUploadPage {
    static constexpr std::size_t maxBytes = 4 * 1024 * 1024;
    explicit BuildingUploadPage(BuildingNormalTable& normals) : normals(normals) {}
    BuildingNormalTable& normals;
    std::vector<T> vertices;
    std::vector<std::uint16_t> indices;
    MeshGPU* owner = nullptr; // The destination mesh array is sized before the first append.

    bool append(MeshGPU& mesh, const std::vector<T>& points, const std::vector<std::uint32_t>& local) {
        const auto bytes = points.size() * sizeof(T) + local.size() * sizeof(std::uint16_t);
        if (local.empty() || bytes > maxBytes) return false;
        for (auto index : local)
            if (index > std::numeric_limits<std::uint16_t>::max()) return false;
        // Never split a draw. Oversized primitives use the standalone path.
        if (vertices.size() * sizeof(T) + indices.size() * sizeof(std::uint16_t) + bytes > maxBytes) flush();
        if (!owner) {
            mesh.createBuffers();
            mesh.storage = MeshGPU::Storage::PageOwner;
            owner = &mesh;
        } else {
            mesh.storage = MeshGPU::Storage::PageMember;
            mesh.vao = owner->vao;
        }
        mesh.baseVertex = static_cast<GLint>(vertices.size());
        mesh.firstIndex = static_cast<GLuint>(indices.size());
        vertices.insert(vertices.end(), points.begin(), points.end());
        for (auto index : local) indices.push_back(static_cast<std::uint16_t>(index));
        return true;
    }

    void flush() {
        if (!owner) return;
        glBindVertexArray(owner->vao);
        glBindBuffer(GL_ARRAY_BUFFER, owner->vbo);
        if constexpr (std::is_same_v<T, SolidBuildingVertex>) {
            normals.upload(vertices);
        } else {
            uploadStatic(GL_ARRAY_BUFFER, vertices);
            bindMeshAttributes(std::is_same_v<T, TownVertex>);
        }
        uploadStatic(GL_ELEMENT_ARRAY_BUFFER, indices);
        vertices.clear();
        indices.clear();
        owner = nullptr;
    }
};

void Renderer::MeshGPU::createBuffers() {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
}

void Renderer::uploadMeshes(const std::vector<Primitive>& source, ModelGPU& destination,
                            const Model* scene) {
    // A primitive can have multiple instances. If any uses another render
    // path (including spatial chunks with their own EBO), keep it standalone.
    enum class Use { Unused, Building, Window, Standalone };
    std::vector<Use> usage;
    std::optional<WallUploadMesh> wall;
    if (scene) {
        wall.emplace(*scene);
        usage.resize(source.size(), Use::Unused);
        for (std::size_t i = 0; i < scene->draws.size(); ++i) {
            const auto& draw = scene->draws[i];
            auto& use = usage.at(draw.primitive);
            if (draw.name.rfind("building_", 0) != 0 || largeSceneDraw(sceneVisibility_.drawBounds(i)))
                use = Use::Standalone;
            else if (use == Use::Unused && windowQuads_ && draw.name.size() >= 8 &&
                     draw.name.compare(draw.name.size() - 8, 8, "_windows") == 0)
                use = Use::Window;
            else if (use != Use::Standalone)
                use = Use::Building;
        }
    }

    BuildingUploadPage<Vertex> full(*buildingNormals_);
    BuildingUploadPage<TownVertex> packed(*buildingNormals_);
    BuildingUploadPage<SolidBuildingVertex> solid(*buildingNormals_);
    std::vector<SolidBuildingVertex> solidVertices;
    std::vector<TownVertex> packedVertices;
    std::vector<WindowQuad> windows;
    destination.meshes.resize(source.size());
    for (std::size_t i = 0; i < source.size(); ++i) {
        auto& mesh = destination.meshes[i];
        const auto& input = wall ? wall->prepare(i) : source[i];
        if (input.indices.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
            throw std::runtime_error("Primitive has too many triangle indices for an OpenGL draw call");
        mesh.count = static_cast<GLsizei>(input.indices.size());
        mesh.material = input.material;
        glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
        for (const auto& vertex : input.vertices) { lo = glm::min(lo, vertex.position); hi = glm::max(hi, vertex.position); }
        mesh.center = (lo + hi) * 0.5f;
        if (scene && usage[i] == Use::Window) {
            const auto& surface = material(destination, input.material);
            const auto first = windows.size();
            if (surface.alphaMode == "BLEND" && surface.wallFinish == WallFinish::None &&
                appendWindowQuads(input, windows)) {
                mesh.storage = MeshGPU::Storage::WindowQuads;
                mesh.firstIndex = static_cast<GLuint>(first);
                continue;
            }
        }
        const bool shell = scene && input.material >= 0 && destination.materials.at(input.material).flatWallNormals;
        const bool solidPage = &destination == &buildingModel_ && input.material >= 0;
        if ((shell || solidPage) && packTownVertices(input.vertices, solidVertices)) {
            if (shell && usage[i] == Use::Building && solid.append(mesh, solidVertices, input.indices)) continue;
            mesh.createBuffers();
            buildingNormals_->upload(solidVertices);
            uploadStatic(GL_ELEMENT_ARRAY_BUFFER, input.indices);
            continue;
        }
        const bool byteColors = input.vertices.size() >= 128 && (&destination == &model_ || &destination == &buildingModel_) &&
                                packTownVertices(input.vertices, packedVertices);
        if (scene && (usage[i] == Use::Building || usage[i] == Use::Window)) {
            const bool shared = byteColors ? packed.append(mesh, packedVertices, input.indices)
                                           : full.append(mesh, input.vertices, input.indices);
            if (shared) continue;
        }
        mesh.createBuffers();
        if (byteColors) uploadStatic(GL_ARRAY_BUFFER, packedVertices);
        else uploadStatic(GL_ARRAY_BUFFER, input.vertices);
        uploadStatic(GL_ELEMENT_ARRAY_BUFFER, input.indices);
        bindMeshAttributes(byteColors);
    }
    full.flush();
    packed.flush();
    solid.flush();
    if (!windows.empty()) windowQuads_->upload(windows, shaderDirectory_);
}

Renderer::SceneBufferSizes Renderer::sceneBufferSizes() const {
    GLint previous = 0;
    glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &previous);
    const auto bytes = [](GLuint buffer) {
        if (!buffer) return std::size_t(0);
        glBindBuffer(GL_COPY_READ_BUFFER, buffer);
        GLint64 size = 0;
        glGetBufferParameteri64v(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &size);
        return static_cast<std::size_t>(size);
    };
    SceneBufferSizes result;
    // Only the owning mesh has buffer names, even on a shared page.
    for (const auto& mesh : model_.meshes) result.meshBytes += bytes(mesh.vbo) + bytes(mesh.ebo);
    for (const auto& mesh : buildingModel_.meshes) result.buildingBatchBytes += bytes(mesh.vbo) + bytes(mesh.ebo);
    result.buildingNormalBytes = bytes(buildingNormals_->buffer());
    if (windowQuads_) result.windowQuadBytes = bytes(windowQuads_->buffer);
    glBindBuffer(GL_COPY_READ_BUFFER, previous);
    return result;
}

void Renderer::bindMeshAttributes(bool byteColors) {
    static_assert(offsetof(TownVertex, color) == offsetof(Vertex, color));
    const std::size_t offsets[] = {offsetof(Vertex, position), offsetof(Vertex, normal), offsetof(Vertex, uv), offsetof(Vertex, color)};
    const GLint sizes[] = {3, 3, 2, 4};
    for (GLuint attribute = 0; attribute < 4; ++attribute) {
        const bool normalized = byteColors && attribute == 3;
        glEnableVertexAttribArray(attribute);
        glVertexAttribPointer(attribute, sizes[attribute], normalized ? GL_UNSIGNED_BYTE : GL_FLOAT, normalized,
                              byteColors ? sizeof(TownVertex) : sizeof(Vertex), reinterpret_cast<const void*>(offsets[attribute]));
    }
}

void Renderer::MeshGPU::drawBound() const {
    if (storage == Storage::Standalone)
        glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr);
    else
        glDrawElementsBaseVertex(GL_TRIANGLES, count, GL_UNSIGNED_SHORT,
                                 reinterpret_cast<const void*>(firstIndex * sizeof(std::uint16_t)), baseVertex);
}

void Renderer::releaseMeshes(const ModelGPU& model) noexcept {
    for (const auto& mesh : model.meshes) {
        if (mesh.storage == MeshGPU::Storage::PageMember || mesh.storage == MeshGPU::Storage::WindowQuads) continue;
        glDeleteVertexArrays(1, &mesh.vao);
        glDeleteBuffers(1, &mesh.vbo);
        glDeleteBuffers(1, &mesh.ebo);
    }
}

} // namespace viewer
