#include "water_world.hpp"
#include "model.hpp"
#include "triangle_height.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
// The mapped heading is in the runtime frame. The companion provides direction,
// not discharge. This speed matches the downstream ripple travel in basic.vert.
constexpr float streamSpeed = .46f;
constexpr float limit = std::numeric_limits<float>::max();
}

WaterWorld::WaterWorld(const Model& model) {
    std::vector<VisibilityBounds> bounds;
    for (const auto& draw : model.draws) {
        if (draw.name.rfind("water_surface_", 0) != 0 || draw.primitive >= model.primitives.size()) continue;
        const auto& mesh = model.primitives[draw.primitive];
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            Face face;
            VisibilityBounds box{glm::vec3(limit), glm::vec3(-limit)};
            for (std::size_t j = 0; j < 3; ++j) {
                const auto& vertex = mesh.vertices.at(mesh.indices[i+j]);
                const glm::vec3 point = draw.transform * glm::vec4(vertex.position, 1);
                face.points[j] = point;
                box.minimum = glm::min(box.minimum, point);
                box.maximum = glm::max(box.maximum, point);
                const float angle = vertex.color.a * 6.2831853f;
                face.flow[j] = vertex.uv.x > 0 ?
                    streamSpeed * glm::vec2(std::cos(angle), std::sin(angle)) : glm::vec2(0);
            }
            faces_.push_back(face);
            bounds.push_back(box);
        }
    }
    if (bounds.empty()) return;
    index_ = VisibilityIndex(bounds);
    if (bounds.size() < 128) return;

    glm::vec2 maximum(-limit);
    origin_ = glm::vec2(limit);
    for (const auto& box : bounds) {
        origin_ = glm::min(origin_,glm::vec2(box.minimum.x,box.minimum.z));
        maximum = glm::max(maximum,glm::vec2(box.maximum.x,box.maximum.z));
    }
    scale_ = float(gridSide) / glm::max(maximum-origin_,glm::vec2(1));
    occupied_.resize(gridSide*gridSide);
    for (const auto& box : bounds) {
        const auto first = cell(box.minimum.x,box.minimum.z);
        const auto last = cell(box.maximum.x,box.maximum.z);
        for (int row = first.y; row <= last.y; ++row)
            std::fill_n(occupied_.begin()+row*gridSide+first.x,last.x-first.x+1,1);
    }
}

glm::ivec2 WaterWorld::cell(float x, float z) const {
    const auto position = (glm::vec2(x,z)-origin_)*scale_;
    return glm::ivec2(glm::clamp(position,0.f,float(gridSide-1)));
}

std::optional<WaterSurface> WaterWorld::surface(float x, float z) const {
    if (empty() || !std::isfinite(x) || !std::isfinite(z)) return {};
    if (!occupied_.empty()) {
        const auto at = cell(x,z);
        if (!occupied_[at.y*gridSide + at.x]) return {};
    }
    thread_local std::vector<std::size_t> candidates;
    index_.query({{x,-limit,z},{x,limit,z}}, candidates);
    std::optional<WaterSurface> result;
    for (auto id : candidates) {
        const auto& face = faces_[id];
        const auto& p = face.points;
        float y;
        glm::vec2 uv;
        if (!triangleHeightAtXZ(p[0],p[1],p[2],x,z,y,&uv) || (result && result->height >= y)) continue;
        const auto& flow = face.flow;
        result = WaterSurface{y,flow[0] + uv.x*(flow[1]-flow[0]) + uv.y*(flow[2]-flow[0])};
    }
    return result;
}

float WaterWorld::immersion(glm::vec3 point) const {
    const auto sample = surface(point.x,point.z);
    return sample ? sample->immersion(point.y) : 0;
}

bool WaterWorld::stopsShot(glm::vec3 from, glm::vec3 to) const {
    constexpr double range = 2;
    if (empty()) return false;
    const auto distance = glm::length(glm::dvec3(to)-glm::dvec3(from));
    if (distance < range) return false;
    // Clip the segment against each candidate triangle extruded downwards.
    // Even a grazing shot can cross a channel with both endpoints on land.
    thread_local std::vector<std::size_t> candidates;
    auto high = glm::max(from,to);
    high.y = limit;
    index_.query({glm::min(from,to),high}, candidates);
    if (candidates.empty()) return false;
    thread_local std::vector<std::pair<double,double>> intervals;
    intervals.clear();
    for (const auto i : candidates) {
        const auto& p = faces_[i].points;
        auto normal = glm::cross(glm::dvec3(p[1]-p[0]),glm::dvec3(p[2]-p[0]));
        if (normal.y == 0) continue;
        const double sign = normal.y > 0 ? 1 : -1;
        double enter = 0, leave = 1;
        const auto clip = [&](glm::dvec3 inward, glm::vec3 point, bool surface = false) {
            const double a = glm::dot(inward,glm::dvec3(from-point));
            const double b = glm::dot(inward,glm::dvec3(to-point));
            if ((a < 0 && b < 0) || (surface && a == 0 && b == 0)) return false;
            if (a < 0) enter = std::max(enter,a/(a-b));
            if (b < 0) leave = std::min(leave,a/(a-b));
            return leave > enter;
        };
        if (!clip(-sign*normal,p[0],true)) continue;
        bool inside = true;
        for (int j=0; j<3; ++j) {
            const auto edge = p[(j+1)%3]-p[j];
            if (!clip(sign*glm::dvec3(edge.z,0,-edge.x),p[j])) { inside=false; break; }
        }
        if (inside) intervals.emplace_back(enter,leave);
    }
    // Shared edges and overlapping mapped surfaces count only once.
    std::sort(intervals.begin(),intervals.end());
    double through = 0, last = 0;
    for (const auto& interval : intervals) {
        through += std::max(0.,interval.second-std::max(last,interval.first));
        last = std::max(last,interval.second);
        if (through*distance >= range) return true;
    }
    return false;
}

bool WaterWorld::obscures(glm::vec3 eyes, glm::vec3 target) const {
    // At four metres the underwater haze has removed about 90% of contrast.
    // Keep near encounters possible and the heads of surface swimmers visible.
    const auto delta = eyes-target;
    return !empty() && glm::dot(delta,delta) > 16 && (immersion(eyes) > .05f || immersion(target) > .05f);
}

bool WaterWorld::overlaps(glm::vec3 minimum, glm::vec3 maximum) const {
    if (empty()) return false;
    thread_local std::vector<std::size_t> candidates;
    maximum.y = limit;
    index_.query({minimum,maximum}, candidates);
    return !candidates.empty();
}
}
