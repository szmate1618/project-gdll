#include "water_barriers.hpp"
#include "water_bank_profile.hpp"
#include "collision_world.hpp"

#include <array>
#include <limits>
#include <optional>
#include <utility>

namespace viewer {
namespace {
Vertex interpolate(const Vertex& a, const Vertex& b, double t) {
    const float f = static_cast<float>(t);
    const auto position = glm::mix(glm::dvec3(a.position), glm::dvec3(b.position), t);
    return {glm::vec3(position), glm::mix(a.normal, b.normal, f),
            glm::mix(a.uv, b.uv, f), glm::mix(a.color, b.color, f)};
}

std::optional<Primitive> fitBarrier(const Primitive& source, const glm::mat4& frame,
                                    const CollisionWorld& reference, const CollisionWorld& banks) {
    // Work in world XZ for support. Apply the resulting world Y displacement
    // in the draw's local frame (the published town uses local Z for up).
    const glm::vec3 localUp(glm::inverse(frame) * glm::vec4(0, 1, 0, 0));
    std::vector<glm::vec2> footprint;
    footprint.reserve(source.vertices.size());
    for (const auto& v : source.vertices) {
        const auto p = frame * glm::vec4(v.position, 1);
        footprint.emplace_back(p.x, p.z);
    }
    const glm::mat3 linear(frame);
    const auto vertical = [&](std::uint32_t a, std::uint32_t b) {
        const auto delta = linear * (source.vertices[b].position - source.vertices[a].position);
        // A Y-up rotation stored as a glTF quaternion can have a small residual tilt.
        const float tolerance = 1e-6f * delta.y;
        return delta.x * delta.x + delta.z * delta.z <= tolerance * tolerance;
    };

    Primitive result;
    result.material = source.material;
    result.indices.reserve(source.indices.size());
    result.vertices.reserve(source.vertices.size());
    constexpr auto unused = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> remap(source.vertices.size(), unused);
    const auto add = [&](Vertex vertex, double shift) {
        vertex.position += localUp * static_cast<float>(shift);
        result.vertices.push_back(vertex);
        return static_cast<std::uint32_t>(result.vertices.size() - 1);
    };
    const auto original = [&](std::uint32_t index) {
        if (remap[index] == unused) remap[index] = add(source.vertices[index], 0);
        return remap[index];
    };
    const auto triangle = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        // Two close cuts can quantize to the same column at town-scale float precision.
        const auto world = [&](std::uint32_t i) { return glm::dvec3(frame * glm::vec4(result.vertices[i].position, 1)); };
        const auto p = world(a), normal = glm::cross(world(b) - p, world(c) - p);
        if (glm::dot(normal, normal) >= 1e-20) result.indices.insert(result.indices.end(), {a, b, c});
    };

    bool changed = false;
    for (std::size_t i = 0; i + 2 < source.indices.size(); i += 3) {
        const std::array<std::uint32_t, 3> face{source.indices[i], source.indices[i + 1], source.indices[i + 2]};
        // A strip triangle has one corner opposite its vertical edge.
        int tip = 0;
        while (tip < 3 && !vertical(face[(tip + 1) % 3], face[(tip + 2) % 3])) ++tip;
        if (tip == 3) {
            // Legacy solid posts have caps as well as vertical faces.
            for (auto index : face) {
                const auto p = footprint[index];
                const auto shift = waterBankProfile(p, p, reference, banks);
                result.indices.push_back(shift.empty() ? original(index) : add(source.vertices[index], shift.front().startY));
                changed |= !shift.empty();
            }
            continue;
        }
        const auto a = face[tip], b = face[(tip + 1) % 3], c = face[(tip + 2) % 3];
        const auto profile = waterBankProfile(footprint[a], footprint[b], reference, banks);
        if (profile.empty()) {
            for (auto index : face) result.indices.push_back(original(index));
            continue;
        }
        changed = true;
        // Cut the vertical triangle into strips. At a slab edge each side gets
        // its own height so no face stretches from the deck down into the passage.
        const auto edge = [&](std::uint32_t end, double t, double shift) {
            return add(interpolate(source.vertices[a], source.vertices[end], t), shift);
        };
        for (const auto& s : profile) {
            const auto left = edge(b, s.start, s.startY);
            const auto nextLeft = edge(b, s.end, s.endY);
            const auto nextRight = edge(c, s.end, s.endY);
            triangle(left, nextLeft, nextRight);
            if (s.start > 0) triangle(left, nextRight, edge(c, s.start, s.startY));
        }
    }
    if (!changed) return {};
    return result;
}
}

bool isMappedBarrier(const DrawInstance& draw) {
    return draw.fence || draw.name.rfind("guardrails_", 0) == 0;
}

void fitWaterBarriers(Model& town, const CollisionWorld& banks, const Model& water,
                      Primitive removedGround, const glm::mat4& frame) {
    Model surfaces;
    surfaces.primitives.push_back(std::move(removedGround));
    surfaces.draws.push_back({0, frame, "terrain"});
    for (auto draw : water.draws) {
        if (draw.name.rfind("bridge_slab_", 0) != 0) continue;
        surfaces.primitives.push_back(water.primitives.at(draw.primitive));
        draw.primitive = surfaces.primitives.size() - 1;
        surfaces.draws.push_back(std::move(draw));
    }
    const CollisionWorld reference(surfaces);

    std::vector<std::size_t> uses(town.primitives.size());
    for (const auto& draw : town.draws) ++uses.at(draw.primitive);
    for (auto& draw : town.draws) {
        if (!isMappedBarrier(draw)) continue;
        auto fitted = fitBarrier(town.primitives.at(draw.primitive), draw.transform, reference, banks);
        if (!fitted) continue;
        for (const auto& v : fitted->vertices) {
            const glm::vec3 p(draw.transform * glm::vec4(v.position, 1));
            town.boundsMin = glm::min(town.boundsMin, p);
            town.boundsMax = glm::max(town.boundsMax, p);
        }
        if (uses[draw.primitive] == 1) {
            town.primitives[draw.primitive] = std::move(*fitted);
        } else {
            --uses[draw.primitive];
            draw.primitive = town.primitives.size();
            town.primitives.push_back(std::move(*fitted));
        }
    }
}
}
