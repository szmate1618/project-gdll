#include "building_batch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string_view>
#include <tuple>

#include <glm/gtc/matrix_inverse.hpp>

namespace viewer {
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
    for (std::size_t drawIndex = 0; drawIndex < model.draws.size(); ++drawIndex) {
        const auto& draw = model.draws[drawIndex];
        const auto& source = model.primitives.at(draw.primitive);
        if (!eligible(draw, source, model) || source.vertices.empty() || source.indices.empty()) continue;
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
