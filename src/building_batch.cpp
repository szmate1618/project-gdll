#include "building_batch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>

#include <glm/gtc/matrix_inverse.hpp>

namespace viewer {

const Primitive& WallUploadMesh::prepare(std::size_t primitive) {
    const auto& source = model_.primitives.at(primitive);
    if (source.material < 0 || !model_.materials.at(source.material).flatWallNormals) return source;
    if (source.indices.size() % 3 != 0) throw std::invalid_argument("Wall indices must describe triangles");

    // The closed shell shares foundation vertices with its underside. Keep it
    // intact for collision and floorplans. Only the GPU copy splits corners.
    constexpr auto none = std::numeric_limits<std::uint32_t>::max();
    first_.assign(source.vertices.size(), none);
    next_.clear();
    mesh_.material = source.material;
    mesh_.vertices.clear();
    mesh_.indices.clear();
    mesh_.indices.reserve(source.indices.size());
    for (std::size_t i = 0; i < source.indices.size(); i += 3) {
        const auto point = [&](std::size_t j) {
            return glm::dvec3(source.vertices.at(source.indices[i + j]).position);
        };
        const auto a = point(0), b = point(1), c = point(2);
        const auto face = glm::cross(b - a, c - a);
        const double length = glm::length(face);
        auto normal = length > 0 ? glm::vec3(face / length) : glm::vec3(0);
        // Let adjacent buried triangles share a corner. Keep the entire
        // underside in the draw for depth and shadow coverage.
        if (normal.z < 0 && cover_.buried(primitive, a, b, c)) normal = {0,0,-1};
        for (std::size_t j = i; j < i + 3; ++j) {
            const auto index = source.indices[j];
            const auto& vertex = source.vertices[index];
            const auto n = length > 0 ? normal : vertex.normal;
            // Reuse a corner along coplanar triangles without joining UV or
            // paint seams. Each list covers just one source vertex.
            auto copy = first_[index];
            while (copy != none && mesh_.vertices[copy].normal != n) copy = next_[copy];
            if (copy == none) {
                if (mesh_.vertices.size() >= none) throw std::length_error("Too many wall vertices");
                copy = static_cast<std::uint32_t>(mesh_.vertices.size());
                mesh_.vertices.push_back(vertex);
                mesh_.vertices.back().normal = n;
                next_.push_back(first_[index]);
                first_[index] = copy;
            }
            mesh_.indices.push_back(copy);
        }
    }
    return mesh_;
}

namespace {
bool endsWith(std::string_view name, std::string_view suffix) {
    return name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix;
}

bool fixedExterior(const DrawInstance& draw, const Primitive& mesh, const Model& model) {
    if (draw.name.rfind("building_", 0) != 0 || draw.horizontalMotionRadius != 0 ||
        draw.detailDistance != 0 || !draw.detailGroup.empty() || draw.lowDetail || draw.fence) return false;
    const bool railing = endsWith(draw.name, "_balcony_railings");
    if (!railing && !endsWith(draw.name, "_roof") && !endsWith(draw.name, "_entrances")) return false;
    if (mesh.material < 0) return true;
    const auto& alpha = model.materials.at(static_cast<std::size_t>(mesh.material)).alphaMode;
    return alpha == "OPAQUE" || (railing && alpha == "MASK");
}

bool staticRoof(const DrawInstance& draw, const Primitive& mesh, const Model& model) {
    return endsWith(draw.name, "_roof") && fixedExterior(draw, mesh, model);
}
bool staticWall(const DrawInstance& draw, const Primitive& mesh, const Model& model) {
    const auto& name = draw.name;
    return name.rfind("building_", 0) == 0 && endsWith(name, "_walls") && !endsWith(name, "_detailed_walls") &&
        draw.horizontalMotionRadius == 0 && !draw.fence &&
        (draw.detailDistance == 0 || draw.lowDetail) &&
        (mesh.material < 0 || model.materials.at(static_cast<std::size_t>(mesh.material)).alphaMode == "OPAQUE");
}

template<class Eligible>
BuildingBatches buildBatches(const Model& model, Eligible eligible, const ModelVisibility* visibility = nullptr) {
    BuildingBatches result;
    result.batchForDraw.assign(model.draws.size(), noBuildingBatch);
    // floor retains separate cells on either side of the geographic origin.
    using Key = std::tuple<int, double, double>;
    std::map<Key, std::size_t> groups;
    constexpr double cellSize = 128.0;
    std::optional<WallUploadMesh> wall;
    if (visibility) wall.emplace(model);
    for (std::size_t drawIndex = 0; drawIndex < model.draws.size(); ++drawIndex) {
        const auto& draw = model.draws[drawIndex];
        const auto& mesh = model.primitives.at(draw.primitive);
        if (!eligible(draw, mesh, model) || mesh.vertices.empty() || mesh.indices.empty()) continue;
        const auto& source = wall ? wall->prepare(draw.primitive) : mesh;
        const float determinant = glm::determinant(glm::mat3(draw.transform));
        // Degenerate transforms cannot be baked with a usable normal matrix.
        if (!std::isfinite(determinant) || determinant == 0) continue;
        const auto normalMatrix = glm::inverseTranspose(glm::mat3(draw.transform));
        Primitive baked;
        baked.material = source.material;
        baked.vertices.reserve(source.vertices.size());
        glm::vec3 minimum(std::numeric_limits<float>::max()), maximum(std::numeric_limits<float>::lowest());
        for (auto vertex : source.vertices) {
            vertex.position = glm::vec3(draw.transform * glm::vec4(vertex.position, 1));
            // Preserve normal magnitudes: the shader normalizes after interpolation.
            vertex.normal = normalMatrix * vertex.normal;
            for (int axis = 0; axis < 3; ++axis)
                if (!std::isfinite(vertex.position[axis]) || !std::isfinite(vertex.normal[axis]))
                    throw std::invalid_argument("Non-finite baked building vertex");
            minimum = glm::min(minimum, vertex.position);
            maximum = glm::max(maximum, vertex.position);
            baked.vertices.push_back(vertex);
        }
        const auto center = glm::dvec3(minimum) * .5 + glm::dvec3(maximum) * .5;
        const Key key{source.material, std::floor(center.x / cellSize), std::floor(center.z / cellSize)};
        const auto inserted = groups.emplace(key, result.meshes.size());
        if (inserted.second) {
            result.meshes.emplace_back();
            result.meshes.back().material = source.material;
            result.details.emplace_back();
        }
        auto& batch = result.meshes[inserted.first->second];
        if (batch.vertices.size() + baked.vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
            batch.indices.size() + source.indices.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::length_error("Building batch exceeds OpenGL index limits");
        if (source.indices.size() % 3 != 0) throw std::invalid_argument("Building indices must describe triangles");
        const auto base = static_cast<std::uint32_t>(batch.vertices.size());
        batch.vertices.insert(batch.vertices.end(), baked.vertices.begin(), baked.vertices.end());
        for (std::size_t triangle = 0; triangle < source.indices.size(); triangle += 3) {
            auto a = source.indices[triangle], b = source.indices[triangle + 1], c = source.indices[triangle + 2];
            if (a >= source.vertices.size() || b >= source.vertices.size() || c >= source.vertices.size())
                throw std::invalid_argument("Building index outside vertex buffer");
            // Original reflected draws use GL_CW; merged meshes all use GL_CCW.
            if (determinant < 0) std::swap(b, c);
            batch.indices.insert(batch.indices.end(), {base + a, base + b, base + c});
        }
        result.batchForDraw[drawIndex] = inserted.first->second;
        if (visibility) {
            auto& detail = result.details[inserted.first->second];
            const auto& bounds = visibility->detailBounds(drawIndex);
            detail.bounds.minimum = glm::min(detail.bounds.minimum, bounds.minimum);
            detail.bounds.maximum = glm::max(detail.bounds.maximum, bounds.maximum);
            detail.distance = std::max(detail.distance, draw.detailDistance);
        }
    }
    return result;
}
} // namespace

BuildingBatches buildRoofBatches(const Model& model) { return buildBatches(model, staticRoof); }
BuildingBatches buildFixedExteriorBatches(const Model& model) { return buildBatches(model, fixedExterior); }
BuildingBatches buildWallBatches(const Model& model, const ModelVisibility& visibility) {
    return buildBatches(model, staticWall, &visibility);
}
} // namespace viewer
