#pragma once
#include "interior_fixture.hpp"
#include <algorithm>
#include <filesystem>
#include <map>
#include <stdexcept>

namespace interior_preview {
// Preserve the published building's geometry and metadata, without uploading
// the rest of the town for a focused interior capture.
inline viewer::Model buildingModel(const std::filesystem::path& path, const std::string& name) {
    auto town = viewer::loadModel(path);
    viewer::Model result;
    result.materials = std::move(town.materials); result.images = std::move(town.images);
    result.textures = std::move(town.textures); result.buildingUses = std::move(town.buildingUses);
    std::map<std::size_t, std::size_t> primitives;
    for (auto draw : town.draws) {
        if (draw.name.rfind(name + "_", 0) != 0) continue;
        auto found = primitives.find(draw.primitive);
        if (found == primitives.end()) {
            const auto index = result.primitives.size();
            result.primitives.push_back(std::move(town.primitives.at(draw.primitive)));
            found = primitives.emplace(draw.primitive, index).first;
        }
        draw.primitive = found->second; result.draws.push_back(std::move(draw));
    }
    if (result.draws.empty()) throw std::runtime_error("Publication capture needs an existing building identity");
    interior_fixture::bounds(result); return result;
}
inline std::vector<viewer::Vertex> clip(std::vector<viewer::Vertex> polygon, float height, bool above) {
    std::vector<viewer::Vertex> result;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const auto& a = polygon[i]; const auto& b = polygon[(i+1)%polygon.size()];
        const bool insideA = above ? a.position.y >= height : a.position.y <= height;
        const bool insideB = above ? b.position.y >= height : b.position.y <= height;
        if (insideA) result.push_back(a);
        if (insideA != insideB) {
            const float t = (height-a.position.y)/(b.position.y-a.position.y);
            auto p = a; p.position = glm::mix(a.position,b.position,t);
            p.normal = glm::normalize(glm::mix(a.normal,b.normal,t));
            p.color = glm::mix(a.color,b.color,t); p.uv = glm::mix(a.uv,b.uv,t);
            result.push_back(p);
        }
    }
    return result;
}
inline viewer::Model floorCutaway(viewer::Model model, float floor) {
    auto draws = std::move(model.draws); auto primitives = std::move(model.primitives);
    for (const auto& draw : draws) {
        if (draw.name=="terrain") continue;
        if (draw.detailDistance > 0 && !draw.lowDetail) continue;
        const auto& mesh = primitives.at(draw.primitive);
        const auto basis = glm::mat3(draw.transform);
        const auto normalTransform = glm::transpose(glm::inverse(basis));
        const bool reflected = glm::determinant(basis) < 0;
        viewer::Primitive clipped; clipped.material = mesh.material;
        for (std::size_t i = 0; i+2 < mesh.indices.size(); i += 3) {
            std::vector<viewer::Vertex> triangle;
            for (int j = 0; j < 3; ++j) {
                auto vertex = mesh.vertices.at(mesh.indices[i+(reflected && j ? 3-j : j)]);
                vertex.position = glm::vec3(draw.transform*glm::vec4(vertex.position,1));
                vertex.normal = glm::normalize(normalTransform*vertex.normal);
                triangle.push_back(vertex);
            }
            const auto face = clip(clip(std::move(triangle),floor-.025f,true),floor+1.35f,false);
            for (std::size_t j = 1; j+1 < face.size(); ++j) {
                const auto start = static_cast<std::uint32_t>(clipped.vertices.size());
                clipped.vertices.insert(clipped.vertices.end(),{face[0],face[j],face[j+1]});
                clipped.indices.insert(clipped.indices.end(),{start,start+1,start+2});
            }
        }
        if (clipped.indices.empty()) continue;
        model.draws.push_back({model.primitives.size(),glm::mat4(1),draw.name});
        model.primitives.push_back(std::move(clipped));
    }
    interior_fixture::bounds(model); return model;
}
} // namespace interior_preview
