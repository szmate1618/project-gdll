#include "vehicle_rolling_wheels.hpp"

#include <glm/gtc/constants.hpp>
#include <cmath>

namespace viewer {
namespace {
// The OI-25 has a flat contact patch baked into the parked model. Revolving
// that shape would bounce once per turn. Build an unloaded tire around the
// moving hub. The loaded axle height lets the road hide the bottom 47 mm.
void addTruckTire(Primitive& mesh) {
    constexpr unsigned segments = 20;
    const auto vertex = [&](float x, float r, float y, float z, float nx, float nr,
                            glm::vec2 pixel, float light) {
        mesh.vertices.push_back({{x,r*y,r*z}, glm::normalize(glm::vec3(nx,nr*y,nr*z)),
                                 pixel/1024.f, {light*1.22f,light*1.06f,light*.87f,1}});
    };
    const auto strip = [&](unsigned a, unsigned b) {
        mesh.indices.insert(mesh.indices.end(), {a,b,b+1, a,b+1,a+1});
    };
    // Same atlas patches as the static truck. The tire face surrounds the
    // original projecting hub and inflation hose. Keep the tread UV seams
    // independent of the sidewalls so the chevrons repeat four times.
    const auto face = static_cast<unsigned>(mesh.vertices.size());
    const glm::vec2 center(917.5f,915.8f);
    vertex(.195f,0,0,0,1,0,center,1);
    vertex(-.16f,0,0,0,-1,0,center,.45f);
    const auto ring = [&](float x, float r, float nx, float nr, float light) {
        const auto first = static_cast<unsigned>(mesh.vertices.size());
        for (unsigned i=0; i<=segments; ++i) {
            const float a = glm::two_pi<float>()*float(i%segments)/segments;
            const float y = std::cos(a), z = std::sin(a);
            vertex(x,r,y,z,nx,nr,center+glm::vec2(y,-z)*(r*168.f),light);
        }
        return first;
    };
    const auto rim = ring(.134f,.265f,1,0,1);
    const auto wall = ring(.173f,.451f,1,0,1);
    const auto outside = ring(.145f,.592f,.76f,.64f,1);
    const auto inside = ring(-.164f,.592f,-.76f,.64f,.52f);
    const auto back = ring(-.195f,.451f,-1,0,.48f);
    for (unsigned i=0; i<segments; ++i) {
        mesh.indices.insert(mesh.indices.end(), {face,rim+i,rim+i+1, back+i,face+1,back+i+1});
        strip(rim+i,wall+i);
        strip(wall+i,outside+i);
        strip(inside+i,back+i);
    }
    constexpr unsigned repeat = segments/4;
    for (unsigned base=0; base<segments; base+=repeat) {
        const auto first = static_cast<unsigned>(mesh.vertices.size());
        for (unsigned i=0; i<=repeat; ++i) {
            const float a = glm::two_pi<float>()*float((base+i)%segments)/segments;
            const float y = std::cos(a), z = std::sin(a), u = 801.f+221.f*i/repeat;
            vertex(.145f,.592f,y,z,.76f,.64f,{u,711},1);
            vertex(-.01f,.630f,y,z,0,1,{u,762},.87f);
            vertex(-.164f,.592f,y,z,-.76f,.64f,{u,813},.52f);
            if (i == repeat) continue;
            const auto v = first+3*i;
            mesh.indices.insert(mesh.indices.end(), {v,v+1,v+4, v,v+4,v+3, v+1,v+2,v+5, v+1,v+5,v+4});
        }
    }
}
}

std::optional<RollingWheels> prepareRollingWheels(Model& model, const VehicleConfig& config) {
    if (model.draws.size()<2 || model.primitives.size()!=model.draws.size()) return std::nullopt;
    RollingWheels result;
    const auto& draw = model.draws.back();
    const bool truck = draw.name=="vehicle-wheel-oi25";
    if (!truck && draw.name!="vehicle-wheel-rolling") {
        result.rounded = vehicleWheelProfile(model);
        if (!result.rounded) return std::nullopt;
        const auto& tires = result.rounded->tires;
        for (std::size_t i=0; i<tires.size(); ++i) {
            const auto& tire = tires[i];
            result.mounts.push_back({tire.center-config.wheels[i],
                                     tire.halfWidth/tires[1].halfWidth, tire.radius/tires[1].radius});
        }
        // The five photographic car bodies and the Swift run a flat panel
        // through the front hubs. Mask the panel only inside the wheel well.
        // The kei truck already has open arches.
        if ((result.rounded->cap.empty() && config.id!="japanese_kei_truck_1990s") ||
            config.id=="suzuki_swift_2024") {
            const auto& front = tires[1];
            result.frontWheelWell = {front.center.x-front.halfWidth,front.center.y,front.center.z,
                                     front.radius*front.radius};
        }
        return result;
    }
    auto& body = model.primitives[0];
    const auto& tires = model.primitives.back();
    // Removing the final primitive is safe only when each draw owns its slot.
    for (std::size_t i=0; i<model.draws.size(); ++i)
        if (model.draws[i].primitive!=i) return std::nullopt;
    if (draw.transform!=glm::mat4(1) ||
        model.draws[0].transform!=glm::mat4(1) || body.material<0 || body.material!=tires.material ||
        body.vertices.size()!=tires.vertices.size() || tires.indices.size()%3 ||
        model.materials.at(body.material).alphaMode!="OPAQUE") return std::nullopt;

    // Both draws reference the same vertex accessors. Use the actual indexed
    // tire bounds, not the physics track or the bounds of the whole buffer.
    const auto corner = [&](glm::vec3 p) {
        const int axle = p.z < 0 ? 0 : (truck && p.z > config.wheels[2].z ? 2 : 1);
        return axle*2 + (p.x > 0);
    };
    struct Bounds { glm::vec3 low{10}, high{-10}; };
    std::vector<Bounds> bounds(truck ? 6 : 4);
    for (auto index : tires.indices) {
        const auto& v = tires.vertices.at(index);
        const auto& original = body.vertices.at(index);
        if (v.position!=original.position || v.normal!=original.normal ||
            v.uv!=original.uv || v.color!=original.color) return std::nullopt;
        auto& b = bounds[corner(v.position)];
        b.low = glm::min(b.low,v.position);
        b.high = glm::max(b.high,v.position);
    }
    for (const auto& b : bounds) {
        const auto size = b.high-b.low;
        if (size.x<.1f || size.x>.5f || size.y<.4f || size.y>1.3f ||
            std::abs(size.y-size.z)>.06f || std::abs(b.low.y+vehiclePivotHeight)>.01f)
            return std::nullopt;
    }
    result.bodyIndices = body.indices.size();
    result.prototype.material = body.material;
    const auto sourceSize = bounds[1].high-bounds[1].low;
    const auto center = (bounds[1].high+bounds[1].low)*.5f;
    for (std::size_t i=0; i<bounds.size(); ++i) {
        const auto& b = bounds[i];
        const auto anchor = config.wheels[i<4 ? i : i-2];
        auto offset = (b.low+b.high)*.5f-anchor;
        // The OI-25 hub projects beyond the tire and its center is below
        // mid-height. The lateral and vertical anchors are already fitted.
        if (truck) {
            offset.x = offset.y = 0;
            result.mounts.push_back({offset});
        } else {
            const auto size = b.high-b.low;
            offset.y -= b.low.y+vehiclePivotHeight;
            result.mounts.push_back({offset,size.x/sourceSize.x,size.y/sourceSize.y});
        }
    }

    // Keep the original front-right texture and rim. For the truck retain
    // the separate hub details and replace only the loaded shell.
    const auto hubCenter = truck ? config.wheels[1]+result.mounts[1].offset : center;
    auto& mesh = result.prototype;
    std::vector<int> remap(tires.vertices.size(),-1);
    for (std::size_t i=0; i<tires.indices.size(); i+=3) {
        const auto* face = tires.indices.data()+i;
        if (corner(tires.vertices[face[0]].position)!=1) continue;
        bool hub = true;
        for (int j=0; j<3; ++j) {
            const auto p = tires.vertices[face[j]].position;
            if (corner(p)!=1) return std::nullopt;
            const auto d = p-hubCenter;
            if (d.y*d.y+d.z*d.z > .25f*.25f) hub = false;
        }
        if (truck && !hub) continue;
        for (int j=0; j<3; ++j) {
            auto& index = remap[face[j]];
            if (index<0) {
                index = static_cast<int>(mesh.vertices.size());
                mesh.vertices.push_back(tires.vertices[face[j]]);
                auto& v = mesh.vertices.back();
                v.position -= hubCenter;
                // Some scanned tires are oval. Seat just the outer tread on
                // a circle so the contact height stays steady as it turns.
                const float r = std::hypot(v.position.y,v.position.z);
                if (!truck && r > .45f*sourceSize.y) {
                    v.position.y *= .5f*sourceSize.y/r;
                    v.position.z *= .5f*sourceSize.y/r;
                }
            }
            mesh.indices.push_back(static_cast<unsigned>(index));
        }
    }
    if (mesh.indices.empty()) return std::nullopt;
    // Tint only after validation. The parked wheels and the rolling prototype
    // share a dusty shoulder. Always start with the source colour since an
    // index can occur in many triangles.
    for (auto index : tires.indices) {
        const auto& v = tires.vertices[index];
        const auto& b = bounds[corner(v.position)];
        const auto d = v.position - (b.low+b.high)*.5f;
        const float radial = (d.y*d.y+d.z*d.z)/(config.tireRadius*config.tireRadius);
        const auto tint = glm::mix(glm::vec4(.94f,.90f,.83f,1),glm::vec4(1.38f,1.14f,.85f,1),
                                   glm::smoothstep(.41f,.84f,radial));
        const auto color = v.color*tint;
        body.vertices[index].color = color;
        if (remap[index]>=0) mesh.vertices[remap[index]].color = color;
    }
    body.indices.insert(body.indices.end(),tires.indices.begin(),tires.indices.end());
    // The Octavia has a second body material between the two shared draws.
    model.primitives.pop_back();
    model.draws.pop_back();
    return result;
}

Primitive rollingWheelMesh(const RollingWheels& wheels) {
    auto mesh = wheels.prototype;
    if (wheels.mounts.size()==6) addTruckTire(mesh);
    return mesh;
}

bool wheelsAtRestPose(const glm::mat4& chassis, const std::array<glm::mat4,4>& poses,
                      const VehicleConfig& config) {
    for (std::size_t i=0; i<poses.size(); ++i) {
        const auto& pose = poses[i];
        const auto moved = [](glm::vec4 d) { return glm::dot(d,d)>1e-6f; };
        if (moved(pose[3]-chassis*glm::vec4(config.wheels[i],1)) ||
            moved(pose[1]-chassis[0]) || moved(pose[2]-chassis[2])) return false;
    }
    return true;
}

void appendRollingWheels(const RollingWheels& wheels, const glm::mat4& chassis,
                         const std::array<glm::mat4,4>& poses, std::vector<glm::mat4>& instances) {
    for (std::size_t i=0; i<wheels.mounts.size(); ++i) {
        // Box3D's cylinder axle is +Y. Undo its neutral -90 degree Z turn,
        // then turn the left wheels 180 degrees about local up (no reflection).
        // Both tandem hubs follow the same carrier. Offset them in the
        // chassis frame so spinning the wheel cannot orbit the axle center.
        const auto& w = poses[i<4 ? i : i-2];
        const auto& mount = wheels.mounts[i];
        const float side = i%2 ? 1.f : -1.f;
        instances.emplace_back((side*mount.widthScale)*w[1],-mount.radiusScale*w[0],
                               (side*mount.radiusScale)*w[2],w[3]+chassis*glm::vec4(mount.offset,0));
    }
}
}
