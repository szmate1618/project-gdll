#include "zombie_wounds.hpp"
#include "zombie_layer.hpp"
#include "skinning_palette.hpp"
#include "zombie_wound_surface.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
glm::vec3 posedVertex(const AnimatedModel& asset, std::size_t p, std::size_t v,
                      const std::vector<glm::mat4>& palette) {
    const auto point = glm::vec4(asset.model.primitives[p].vertices[v].position, 1);
    if (p >= asset.animation.size() || asset.animation[p].skinning.empty()) return glm::vec3(point);
    glm::vec4 result(0);
    const auto& skin = asset.animation[p].skinning[v];
    for (std::size_t i = 0; i < skin.weights.size(); ++i)
        if (skin.weights[i] > 0)
            result += palette[skin.joints[i]] * point * skin.weights[i];
    return glm::vec3(result);
}
std::vector<glm::mat4> referencePalette(const AnimatedModel& asset) {
    std::vector<glm::mat4> pose;
    pose.reserve(asset.skeleton.size());
    for (const auto& bone : asset.skeleton) pose.push_back(bone.referenceWorld);
    applyInverseBinds(asset, pose.data(), pose.data());
    return pose;
}
bool rayTriangle(glm::dvec3 origin, glm::dvec3 direction, glm::dvec3 a, glm::dvec3 b, glm::dvec3 c, float& distance) {
    const auto ab = b-a, ac = c-a, h = glm::cross(direction, ac);
    const double determinant = glm::dot(ab,h);
    if (std::abs(determinant) < 1e-12) return false;
    const auto s = origin-a;
    const double u = glm::dot(s,h)/determinant;
    if (u < 0 || u > 1) return false;
    const auto q = glm::cross(s,ab);
    const double v = glm::dot(direction,q)/determinant;
    if (v < 0 || u+v > 1) return false;
    const double d = glm::dot(ac,q)/determinant;
    if (d < 0) return false;
    distance = static_cast<float>(d);
    return true;
}
}
bool zombieWoundBone(const AnimatedModel& asset, int bone, ZombieWoundRegion region) {
    if (bone < 0 || std::size_t(bone) >= asset.skeleton.size()) return false;
    if (region == ZombieWoundRegion::head) {
        const auto head = asset.ragdollBones[std::size_t(RagdollPart::head)];
        for (std::size_t depth=0; bone>=0 && depth<asset.skeleton.size(); ++depth) {
            if (bone == head) return true;
            bone = asset.skeleton.at(std::size_t(bone)).parent;
        }
        return false;
    }
    auto name = asset.skeleton[std::size_t(bone)].name;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    return name.find("spine") != std::string::npos || name.find("chest") != std::string::npos ||
        name.find("torso") != std::string::npos || name.find("pelvis") != std::string::npos;
}
ZombieWoundGeometry prepareZombieWoundRegion(const AnimatedModel& asset, ZombieWoundRegion region) {
    ZombieWoundGeometry result;
    result.region = region;
    result.bone = asset.ragdollBones[std::size_t(region == ZombieWoundRegion::head ? RagdollPart::head : RagdollPart::torso)];
    if (result.bone < 0) return result;
    const auto palette = referencePalette(asset);
    const auto& frame = asset.skeleton.at(std::size_t(result.bone)).referenceWorld;
    result.referenceFrame = frame;
    for (int i=0; i<3; ++i) result.referenceFrame[i] = glm::vec4(glm::normalize(glm::vec3(frame[i])), 0);
    auto low = glm::vec3(std::numeric_limits<float>::max()), high = -low;
    for (std::size_t p=0; p<asset.model.primitives.size(); ++p) {
        const auto& primitive = asset.model.primitives[p];
        result.triangleOffsets.push_back(result.triangleCount);
        result.referenceVertices.emplace_back();
        result.regionVertices.emplace_back();
        for (std::size_t v=0; v<primitive.vertices.size(); ++v) {
            const auto point = posedVertex(asset, p, v, palette);
            float weight = 0;
            if (p < asset.animation.size() && !asset.animation[p].skinning.empty()) {
                const auto& skin = asset.animation[p].skinning[v];
                for (std::size_t i=0; i<skin.weights.size(); ++i)
                    if (zombieWoundBone(asset, int(skin.joints[i]),region)) weight += skin.weights[i];
            }
            const bool selected = weight >= .5f;
            result.referenceVertices.back().push_back(point);
            result.regionVertices.back().push_back(selected);
            if (selected) { low = glm::min(low,point); high = glm::max(high,point); }
        }
        for (std::size_t t=0; t<primitive.indices.size(); t+=3) {
            const auto& selected = result.regionVertices.back();
            result.regionTriangles.push_back(selected[primitive.indices[t]] && selected[primitive.indices[t+1]] && selected[primitive.indices[t+2]]);
            ++result.triangleCount;
        }
    }
    result.center = low.x <= high.x ? (low+high)*.5f : glm::vec3(frame[3]);
    if (std::none_of(result.regionTriangles.begin(), result.regionTriangles.end(), [](bool value) { return value; })) result.bone = -1;
    closeZombieWoundSurface(asset,result);
    return result;
}
ZombieWoundGeometry prepareZombieWoundSurface(const AnimatedModel& asset) {
    auto result = prepareZombieWoundRegion(asset,ZombieWoundRegion::torso);
    auto head = prepareZombieWoundRegion(asset,ZombieWoundRegion::head);
    // Even a rig without an eligible region needs correspondence points for
    // severed triangles. Capture them while skinning weights are available.
    if (result.bone < 0 && head.referenceVertices.empty()) {
        if (!result.referenceVertices.empty()) return result;
        const auto palette = referencePalette(asset);
        for (std::size_t p = 0; p < asset.model.primitives.size(); ++p) {
            auto& points = result.referenceVertices.emplace_back();
            for (std::size_t v = 0; v < asset.model.primitives[p].vertices.size(); ++v)
                points.push_back(posedVertex(asset, p, v, palette));
        }
        return result;
    }
    if (result.bone < 0) return head;
    if (head.bone < 0) return result;
    for (std::size_t p=0; p<result.regionVertices.size(); ++p)
        for (std::size_t v=0; v<result.regionVertices[p].size(); ++v)
            result.regionVertices[p][v] = result.regionVertices[p][v] || head.regionVertices[p][v];
    for (std::size_t t=0; t<result.regionTriangles.size(); ++t)
        result.regionTriangles[t] = result.regionTriangles[t] || head.regionTriangles[t];
    result.closures.insert(result.closures.end(),head.closures.begin(),head.closures.end());
    return result;
}
const ZombieWound* ZombieWounds::find(std::size_t id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}
std::vector<std::array<glm::vec3, 3>> zombieWoundTriangles(const AnimatedModel& asset,
        const ZombieWoundGeometry& geometry, const ZombieWound* wound, const std::vector<glm::mat4>& pose) {
    if (geometry.bone < 0) return {};
    return zombieWoundTriangles(asset, geometry, wound, SkinningPalette(asset, pose));
}
std::vector<std::array<glm::vec3, 3>> zombieWoundTriangles(const AnimatedModel& asset,
        const ZombieWoundGeometry& geometry, const ZombieWound* wound, const SkinningPalette& skin) {
    const auto& palette = skin.bones;
    std::vector<std::array<glm::vec3, 3>> result;
    if (geometry.bone < 0) return result;
    for (std::size_t p = 0; p < asset.model.primitives.size(); ++p) {
        const auto& primitive = asset.model.primitives[p];
        std::vector<glm::vec3> points(primitive.vertices.size());
        for (std::size_t v = 0; v < points.size(); ++v)
            if (geometry.regionVertices[p][v]) points[v] = posedVertex(asset, p, v, palette);
        for (std::size_t t = 0; t < primitive.indices.size(); t += 3) {
            const auto id = geometry.triangleOffsets[p] + t / 3;
            if (!geometry.regionTriangles[id] || (wound && wound->removedTriangles[id])) continue;
            result.push_back({points[primitive.indices[t]], points[primitive.indices[t + 1]], points[primitive.indices[t + 2]]});
        }
    }
    for (const auto& triangle : geometry.closures) {
        if (wound && zombieWoundClosureRemoved(triangle, *wound)) continue;
        std::array<glm::vec3, 3> points;
        for (int i = 0; i < 3; ++i) points[i] = posedVertex(asset, triangle[i].primitive, triangle[i].vertex, palette);
        result.push_back(points);
    }
    return result;
}

bool zombieWoundRay(const AnimatedModel& asset, const ZombieWoundGeometry& geometry,
                    const ZombieWound* wound, const ZombieInstance& instance,
                    const std::vector<glm::mat4>& pose, glm::vec3 origin, glm::vec3 direction, float& distance) {
    return geometry.bone >= 0 && zombieWoundRay(asset, geometry, wound, instance, SkinningPalette(asset, pose),
                                                origin, direction, distance);
}
bool zombieWoundRay(const AnimatedModel& asset, const ZombieWoundGeometry& geometry,
                    const ZombieWound* wound, const ZombieInstance& instance,
                    const SkinningPalette& skin, glm::vec3 origin, glm::vec3 direction, float& distance) {
    const auto& palette = skin.bones;
    if (geometry.bone < 0) return false;
    // Work close to the actor to avoid precision loss at large map coordinates.
    const auto inverse = glm::inverse(glm::dmat4(instance.transform));
    const auto o = glm::dvec3(inverse * glm::dvec4(origin,1));
    const auto d = glm::dvec3(inverse * glm::dvec4(direction,0));
    bool found = false;
    distance = std::numeric_limits<float>::max();
    for (std::size_t p=0; p<asset.model.primitives.size(); ++p) {
        const auto& primitive = asset.model.primitives[p];
        std::vector<glm::vec3> points(primitive.vertices.size());
        for (std::size_t v=0; v<points.size(); ++v)
            if (geometry.regionVertices[p][v]) points[v] = posedVertex(asset, p, v, palette);
        for (std::size_t t=0; t<primitive.indices.size(); t+=3) {
            const auto id = geometry.triangleOffsets[p]+t/3;
            if (!geometry.regionTriangles[id] || (wound && wound->removedTriangles[id])) continue;
            float hit = 0;
            if (rayTriangle(o,d,points[primitive.indices[t]],points[primitive.indices[t+1]],points[primitive.indices[t+2]],hit) && hit < distance) {
                distance = hit; found = true;
            }
        }
    }
    for (const auto& triangle : geometry.closures) {
        if (wound && zombieWoundClosureRemoved(triangle,*wound)) continue;
        std::array<glm::vec3,3> points;
        for (int i=0; i<3; ++i) points[i] = posedVertex(asset,triangle[i].primitive,triangle[i].vertex,palette);
        float hit = 0;
        if (rayTriangle(o,d,points[0],points[1],points[2],hit) && hit < distance) {
            distance = hit; found = true;
        }
    }
    return found;
}
bool ZombieWounds::hit(std::size_t id, const AnimatedModel& asset, const ZombieWoundGeometry& geometry,
                       const ZombieInstance& instance, const std::vector<glm::mat4>& pose, glm::vec3 point) {
    if (geometry.bone < 0) return false;
    const SkinningPalette skin(asset, pose);
    const auto& palette = skin.bones;
    auto& wound = entries_[id];
    if (wound.removedTriangles.empty()) wound.removedTriangles.resize(geometry.triangleCount);
    bool changed = false;
    const auto inverse = glm::inverse(glm::dmat4(instance.transform));
    const auto localHit = glm::dvec3(inverse * glm::dvec4(point,1));
    const auto metric = glm::dmat3(instance.transform);
    std::size_t vertices = 0;
    for (const auto& primitive : asset.model.primitives) vertices += primitive.vertices.size();
    if (wound.vertexMask.empty()) wound.vertexMask.resize((vertices+7)/8);
    std::size_t vertexOffset = 0;
    for (std::size_t p=0; p<asset.model.primitives.size(); ++p) {
        const auto& primitive = asset.model.primitives[p];
        std::vector<bool> close(primitive.vertices.size());
        for (std::size_t v=0; v<close.size(); ++v) {
            if (!geometry.regionVertices[p][v]) continue;
            const auto delta = metric * (glm::dvec3(posedVertex(asset, p, v, palette))-localHit);
            close[v] = glm::dot(delta,delta) <= .1*.1 + 1e-9;
            const auto bit = vertexOffset + v;
            if (close[v] && !(wound.vertexMask[bit/8] & (1u << (bit%8)))) {
                wound.vertexMask[bit/8] |= std::uint8_t(1u << (bit%8));
                wound.removedVertices.push_back(geometry.referenceVertices[p][v]);
                changed = true; // This vertex may open a cap even if its outer faces are already gone.
            }
        }
        for (std::size_t t=0; t<primitive.indices.size(); t+=3) {
            const auto triangle = geometry.triangleOffsets[p]+t/3;
            if (!wound.removedTriangles[triangle] &&
                (close[primitive.indices[t]] || close[primitive.indices[t+1]] || close[primitive.indices[t+2]])) {
                wound.removedTriangles[triangle] = 1; changed = true;
            }
        }
        vertexOffset += primitive.vertices.size();
    }
    if (changed) ++wound.revision;
    if (!wound.revision) entries_.erase(id);
    return changed;
}
bool ZombieWounds::applyMask(std::size_t id, const AnimatedModel& asset, const ZombieWoundGeometry& geometry,
                            const std::vector<std::uint8_t>& mask) {
    if (mask.empty()) {
        return entries_.erase(id) != 0;
    }
    std::size_t vertices = 0;
    for (const auto& primitive : asset.model.primitives) vertices += primitive.vertices.size();
    if (mask.size() != (vertices+7)/8 || (vertices%8 && (mask.back() >> (vertices%8))))
        throw std::runtime_error("Replicated zombie wound does not match its asset");
    const auto* previous = find(id);
    if (previous && previous->vertexMask == mask) return false;
    ZombieWound wound;
    wound.revision = previous ? previous->revision+1 : 1;
    wound.vertexMask = mask;
    std::size_t offset = 0;
    for (std::size_t p=0; p<asset.model.primitives.size(); ++p) {
        const auto removed = [&](std::size_t v) { return (mask[(offset+v)/8] & (1u << ((offset+v)%8))) != 0; };
        const auto& primitive = asset.model.primitives[p];
        for (std::size_t v=0; v<primitive.vertices.size(); ++v)
            if (removed(v)) wound.removedVertices.push_back(geometry.referenceVertices[p][v]);
        for (std::size_t t=0; t<primitive.indices.size(); t+=3)
            wound.removedTriangles.push_back(removed(primitive.indices[t]) || removed(primitive.indices[t+1]) || removed(primitive.indices[t+2]));
        offset += primitive.vertices.size();
    }
    entries_[id] = std::move(wound);
    return true;
}
namespace {
bool removedPoint(const ZombieWound& wound, glm::vec3 point) {
    for (const auto hit : wound.removedVertices)
        if (glm::dot(point-hit,point-hit) < 1e-8f) return true;
    return false;
}
std::vector<std::uint8_t> severedMask(const AnimatedModel& asset,
        const ZombieWoundGeometry& geometry, const ZombieWound& wound) {
    std::vector<std::uint8_t> mask;
    for (std::size_t p=0; p<asset.model.primitives.size(); ++p) {
        const auto& primitive = asset.model.primitives[p];
        const auto& points = geometry.referenceVertices.at(p);
        std::vector<bool> removed(points.size());
        for (std::size_t v=0; v<points.size(); ++v) removed[v] = removedPoint(wound, points[v]);
        for (std::size_t t=0; t<primitive.indices.size(); t+=3)
            mask.push_back(removed[primitive.indices[t]] || removed[primitive.indices[t+1]] || removed[primitive.indices[t+2]]);
    }
    return mask;
}
}
std::vector<std::uint8_t> ZombieWounds::surfaceMask(const AnimatedModel& asset,
        const ZombieWoundGeometry& geometry, const ZombieWound& wound, bool original) {
    auto result = original ? wound.removedTriangles : severedMask(asset,geometry,wound);
    for (std::size_t i=0; i<std::min(result.size(),geometry.regionTriangles.size()); ++i)
        if (geometry.regionTriangles[i]) result[i] |= 2;
    for (const auto& triangle : geometry.closures) {
        bool removed = original && zombieWoundClosureRemoved(triangle,wound);
        if (!original)
            for (const auto& source : triangle) {
                const auto point = geometry.referenceVertices[source.primitive][source.vertex];
                if (removedPoint(wound, point)) { removed = true; break; }
            }
        result.push_back(removed ? 3 : 2);
    }
    return result;
}
} // namespace viewer
