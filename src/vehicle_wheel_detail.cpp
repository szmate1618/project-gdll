#include "vehicle_wheel_detail.hpp"
#include "vehicle_config.hpp"

#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>

namespace viewer {
bool isVehicleWheelDraw(const DrawInstance& draw) {
    return draw.name == "vehicle-wheel-photo" || draw.name == "vehicle-wheel-rubber" ||
           draw.name == "vehicle-wheel-capped" || draw.name == "vehicle-wheel-rim";
}

std::optional<VehicleWheelProfile> vehicleWheelProfile(const Model& model) {
    VehicleWheelProfile profile;
    bool capped = false;
    const Primitive* rim = nullptr;
    std::array<std::vector<const Vertex*>,4> corners;
    // The wheel primitives can share vertex arrays with the body. Only
    // indexed vertices belong to the tire, including across material seams.
    for (const auto& draw : model.draws) {
        if (!isVehicleWheelDraw(draw)) continue;
        const auto& mesh = model.primitives.at(draw.primitive);
        if (draw.transform != glm::mat4(1)) return std::nullopt;
        if (draw.name == "vehicle-wheel-rim") {
            if (rim || mesh.material < 0 || mesh.indices.size()%3 ||
                model.materials.at(mesh.material).alphaMode != "OPAQUE") return std::nullopt;
            rim = &mesh;
            continue; // Metal must not influence the measured tire width.
        }
        if (draw.name != "vehicle-wheel-rubber") {
            if (mesh.material < 0 || model.materials.at(mesh.material).baseColorTexture < 0)
                return std::nullopt;
            profile.faceMaterial = mesh.material;
            capped = draw.name == "vehicle-wheel-capped";
        }
        for (auto index : mesh.indices) {
            const auto& v = mesh.vertices.at(index);
            const int corner = (v.position.x < 0 ? 0 : 1) + (v.position.z < 0 ? 0 : 2);
            corners[corner].push_back(&v);
        }
    }
    // Older rubber-only files still have the rims attached to the body.
    // Leave those wheels intact until their near model is regenerated.
    const bool texturedShell = profile.faceMaterial >= 0;
    if (texturedShell == (rim != nullptr)) return std::nullopt;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const auto& points = corners[i];
        if (points.empty()) return std::nullopt;
        auto& wheel = profile.tires[i];
        auto low = points.front()->position, high = low;
        for (const auto* v : points) {
            low = glm::min(low,v->position);
            high = glm::max(high,v->position);
        }
        wheel.center = (low+high)*.5f;
        wheel.halfWidth = (high.x-low.x)*.5f;
        wheel.radius = (high.y-low.y)*.5f;
        if (wheel.radius < .18f || wheel.radius > .5f || wheel.halfWidth < .035f ||
            wheel.halfWidth > .2f || std::abs(high.z-low.z-2*wheel.radius) > .08f)
            return std::nullopt;
        // The photographed wheels have a flat, eight-sided cap. Recover the
        // original orientation (including reflections) from its four extrema.
        const float side = wheel.center.x < 0 ? -1.f : 1.f;
        const Vertex *top = nullptr, *bottom = nullptr, *front = nullptr, *back = nullptr;
        float opening = wheel.radius;
        for (const auto* v : points) {
            const auto d = v->position - wheel.center;
            opening = std::min(opening,std::hypot(d.y,d.z));
            if (d.x*side <= 0 || v->normal.x*side < .8f) continue;
            if (!top || v->position.y > top->position.y) top = v;
            if (!bottom || v->position.y < bottom->position.y) bottom = v;
            if (!front || v->position.z < front->position.z) front = v;
            if (!back || v->position.z > back->position.z) back = v;
        }
        // The Lada has offset hubs. Increasing the radius would intersect
        // its fenders. Seat each complete wheel on the fitted contact plane,
        // carrying the original inset cap with it. Its UVs span the center
        // disk only, so they cannot be projected across the whole sidewall.
        const float gap = low.y + vehiclePivotHeight;
        if (capped) {
            if (points.size()%3 || std::abs(gap) > .06f) return std::nullopt;
            bool found = false;
            for (std::size_t j=0; j<points.size(); j+=3) {
                const auto cap = [&](const Vertex* v) {
                    const auto d = v->position - wheel.center;
                    return d.x*side > 0 && std::hypot(d.y,d.z) < .8f*wheel.radius;
                };
                if (!cap(points[j]) || !cap(points[j+1]) || !cap(points[j+2])) continue;
                found = true;
                if (i==1) for (std::size_t k=j; k<j+3; ++k) {
                    profile.cap.push_back(*points[k]);
                    profile.cap.back().position -= wheel.center;
                }
            }
            if (!found) return std::nullopt;
            wheel.center.y -= gap;
        } else if (gap > 0 && gap < .03f) {
            // Small gaps can be closed by the rubber around the original hub.
            wheel.radius += gap;
        }
        if (texturedShell && !capped) {
            if (!top || !bottom || !front || !back) return std::nullopt;
            wheel.uvCenter = (top->uv+bottom->uv+front->uv+back->uv)*.25f;
            wheel.uvUp = (top->uv-bottom->uv)*.5f;
            wheel.uvBack = (back->uv-front->uv)*.5f;
        } else {
            wheel.rimFraction = std::clamp(opening/wheel.radius,.60f,.71f);
        }
    }
    if (rim) {
        // Bake flat alloy into the vertex colors so it shares the rubber draw.
        // The Swift instead samples the original paint map on the rim.
        const auto& material = model.materials.at(rim->material);
        if (material.baseColorTexture >= 0) profile.faceMaterial = rim->material;
        std::array<bool,4> found{};
        for (std::size_t i=0; i<rim->indices.size(); i+=3) {
            const auto& p = rim->vertices.at(rim->indices[i]).position;
            const int corner = (p.x < 0 ? 0 : 1) + (p.z < 0 ? 0 : 2);
            found[corner] = true;
            for (std::size_t j=i; j<i+3; ++j) {
                const auto& v = rim->vertices.at(rim->indices[j]);
                if ((v.position.x<0)!=(p.x<0) || (v.position.z<0)!=(p.z<0)) return std::nullopt;
                if (corner != 1) continue;
                profile.cap.push_back(v);
                profile.cap.back().position -= profile.tires[1].center;
                if (profile.faceMaterial < 0) profile.cap.back().color *= material.baseColor;
            }
        }
        if (std::find(found.begin(),found.end(),false)!=found.end()) return std::nullopt;
    }
    return profile;
}

namespace {
// A single right-facing wheel in hub space. The instance transform turns
// it around for the left side, preserving its winding and outward normals.
constexpr unsigned segments = 24;
struct WheelSurface {
    Primitive& mesh;
    const VehicleWheelFit& wheel;
    unsigned previous = 0;
    bool started = false, previousCenter = false;

    void ring(float radius, float lateral, float axialNormal, float radialNormal,
              glm::vec3 color, float uvRadius = 0) {
        const auto start = static_cast<unsigned>(mesh.vertices.size());
        const bool center = radius == 0;
        for (unsigned i = 0; i < (center ? 1u : segments); ++i) {
            const float angle = glm::two_pi<float>()*i/segments;
            const float y = std::cos(angle), z = std::sin(angle);
            Vertex v;
            v.position = glm::vec3(lateral*wheel.halfWidth, y*radius*wheel.radius, z*radius*wheel.radius);
            v.normal = glm::normalize(glm::vec3(axialNormal,y*radialNormal,z*radialNormal));
            v.uv = wheel.uvCenter + uvRadius*(y*wheel.uvUp + z*wheel.uvBack);
            // Keep occlusion radial. A baked arch shadow would revolve with the tire.
            v.color = glm::vec4(color,1);
            mesh.vertices.push_back(v);
        }
        if (started) {
            const auto triangle = [&](unsigned a, unsigned b, unsigned c) {
                mesh.indices.insert(mesh.indices.end(),{a,b,c});
            };
            for (unsigned i = 0; i < segments; ++i) {
                const auto next = (i+1)%segments;
                if (!center) triangle(previous+(previousCenter ? 0 : i),start+i,start+next);
                if (!previousCenter) triangle(previous+i,start+(center ? 0 : next),previous+next);
            }
        }
        previous = start;
        previousCenter = center;
        started = true;
    }
};
}

std::vector<Primitive> roundedVehicleWheel(const VehicleWheelProfile& profile) {
    const bool photo = profile.faceMaterial >= 0 && profile.cap.empty();
    std::vector<Primitive> result(profile.faceMaterial >= 0 ? 2 : 1);
    auto& faceMesh = result.back();
    faceMesh.material = profile.faceMaterial;
    faceMesh.vertices = profile.cap;
    // Warm dust softens the alloy. Keep the shading radial so it can turn
    // with the hub without a rotating shadow from the car body.
    for (auto& vertex : faceMesh.vertices)
        vertex.color *= glm::vec4(.91f,.86f,.79f,1);
    for (std::size_t i=0; i<profile.cap.size(); ++i) {
        faceMesh.indices.push_back(static_cast<unsigned>(i));
    }
    const glm::vec3 rubber(.018f,.019f,.021f);
    const glm::vec3 dust(.053f,.043f,.033f);
    const auto& wheel = profile.tires[1];
    WheelSurface tire{result[0],wheel};
    if (photo) {
        WheelSurface face{result[1],wheel};
        // Some photographic shells have just 8 mm of clearance between
        // the wheel face and the painted side panel behind it.
        face.ring(0, .99f, 1, 0, glm::vec3(.96f,.92f,.86f));
        face.ring(.70f, .99f, 1, 0, glm::vec3(.91f,.86f,.79f), .74f);
        face.ring(.81f, 1, 1, -.06f, glm::vec3(1.09f,.95f,.77f), .85f);
        face.ring(.87f, 1, 1, 0, glm::vec3(1.38f,1.14f,.85f), .91f);
    } else {
        // Keep the original spokes. A dark disk behind them closes the
        // gaps and a narrow lip seats the rim in the new sidewall.
        const float rim = wheel.rimFraction;
        tire.ring(0, -.34f, 1, 0, rubber*.38f);
        tire.ring(rim-.04f, -.34f, 1, 0, rubber*.38f);
        tire.ring(rim, .92f, .2f, -1, rubber*.56f);
        tire.ring(rim+.025f, .97f, 1, -.15f, glm::vec3(.15f,.14f,.12f));
        tire.ring(rim+.048f, .97f, 1, 0, rubber*.64f);
    }
    tire.ring(.87f, 1, 1, 0, glm::mix(rubber,dust,.56f));
    tire.ring(.89f, 1, 1, .10f, dust*1.23f);
    tire.ring(.95f, .97f, .80f, .60f, glm::mix(rubber,dust,.42f));
    tire.ring(1, .76f, .23f, 1, rubber*.87f);
    tire.ring(1, -.76f, -.23f, 1, rubber*.87f);
    tire.ring(.93f, -1, -1, .38f, rubber*.70f);
    tire.ring(0, -1, -1, 0, rubber*.44f);
    return result;
}
} // namespace viewer
