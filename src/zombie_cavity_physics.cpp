#include "zombie_cavity_physics.hpp"
#include "box_layer.hpp"
#include "house_floorplan.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "zombie_wound_surface.hpp"
#include "zombie_gore_geometry.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <algorithm>
#include <cmath>
#include <array>
#include <stdexcept>

namespace viewer {
namespace {
using Pose = ZombieContentPose;
constexpr auto contentsAcoustics = "zombie_contents";
constexpr float contentsDensity = 700; // kg/m³
b3Vec3 vec(glm::vec3 p) { return {p.x,p.y,p.z}; }
glm::quat frameRotation(const glm::mat4& matrix) {
    auto x = glm::normalize(glm::vec3(matrix[0]));
    auto y = glm::normalize(glm::vec3(matrix[1])-x*glm::dot(x,glm::vec3(matrix[1])));
    return glm::normalize(glm::quat_cast(glm::mat3(x,y,glm::cross(x,y))));
}
b3WorldTransform transform(const glm::mat4& matrix) {
    const auto q = frameRotation(matrix);
    return {{matrix[3].x,matrix[3].y,matrix[3].z}, {{q.x,q.y,q.z},q.w}};
}
// Fold the chain across the lower abdomen in the actor's reference axes.
// Each joint belongs to its two bodies and is destroyed with them.
void spawnRope(BoxLayer& segments, glm::vec3 center, glm::quat orientation, BoxSpawnMotion motion,
               const ZombieCavityPhysics::Saved* saved) {
    constexpr glm::vec3 size(Pose::segmentLength,Pose::diameter,Pose::diameter);
    motion.mass=contentsDensity*size.x*size.y*size.z;
    constexpr float step=.024f;
    const float width=std::sqrt(size.x*size.x-step*step);
    const auto point=[&](std::size_t i) {
        return glm::vec3((float(i%2)-.5f)*width,-.16f,(float(i)-Pose::segments*.5f)*step);
    };
    for (std::size_t i=0; i<Pose::segments; ++i) {
        if (saved) {
            motion.rotation=saved->rope[i].rotation;
            segments.add(saved->rope[i].center,size,motion);
        } else {
            const auto start=point(i), end=point(i+1);
            motion.rotation=orientation*glm::angleAxis(-std::atan2(step,end.x-start.x),glm::vec3(0,1,0));
            segments.add(center+orientation*((start+end)*.5f),size,motion);
        }
        if (!i) continue;
        auto joint=b3DefaultSphericalJointDef();
        joint.base.bodyIdA=b3Shape_GetBody(segments.colliderShape(i-1,0));
        joint.base.bodyIdB=b3Shape_GetBody(segments.colliderShape(i,0));
        joint.base.localFrameA.p={size.x*.5f,0,0};
        joint.base.localFrameB.p={-size.x*.5f,0,0};
        joint.base.collideConnected=false;
        b3CreateSphericalJoint(segments.physicsWorld()->id(),&joint);
    }
}
Pose ropePose(const BoxLayer& segments, std::size_t owner) {
    Pose pose;
    pose.id=Pose::key(owner,Pose::ropeSlot);
    for (std::size_t i=0; i<Pose::segments; ++i) {
        const auto box=segments.pose(i);
        const auto axis=box.rotation*glm::vec3(box.halfExtents.x,0,0);
        const auto start=box.center-axis;
        // Average the two anchors so solver tolerances never open a visible gap.
        pose.points[i]=i ? (pose.points[i]+start)*.5f : start;
        pose.points[i+1]=box.center+axis;
    }
    return pose;
}
struct Shell {
    std::vector<b3Vec3> vertices;
    std::vector<int32_t> indices;
};
Shell makeShell(const AnimatedModel& asset, const ZombieWoundGeometry& geometry, const ZombieWound& wound) {
    Shell shell;
    std::map<std::array<long,3>,int> welded;
    const auto inverse = glm::inverse(geometry.referenceFrame);
    const auto vertex = [&](glm::vec3 point) {
        const auto local = glm::vec3(inverse * glm::vec4(geometry.center+(point-geometry.center)*.8f,1));
        const std::array<long,3> key{std::lround(local.x*100000),std::lround(local.y*100000),std::lround(local.z*100000)};
        const auto inserted = welded.emplace(key, int(shell.vertices.size()));
        if (inserted.second) shell.vertices.push_back(vec(local));
        return inserted.first->second;
    };
    for (std::size_t p=0; p<asset.model.primitives.size(); ++p) {
        const auto& primitive = asset.model.primitives[p];
        for (std::size_t t=0; t<primitive.indices.size(); t+=3) {
            const auto source = geometry.triangleOffsets[p]+t/3;
            if (!geometry.regionTriangles[source]) continue;
            std::array<int,3> ids{};
            for (int i=0; i<3; ++i) ids[i] = vertex(geometry.referenceVertices[p][primitive.indices[t+i]]);
            if (ids[0]==ids[1] || ids[1]==ids[2] || ids[2]==ids[0]) continue;
            if (!wound.removedTriangles[source])
                shell.indices.insert(shell.indices.end(), {ids[0],ids[2],ids[1]}); // Inward-facing contacts.
        }
    }
    // The camera and cavity use the same closures, prepared before damage.
    for (const auto& triangle : geometry.closures) {
        if (zombieWoundClosureRemoved(triangle,wound)) continue;
        std::array<int,3> ids{};
        for (int i=0; i<3; ++i)
            ids[i] = vertex(geometry.referenceVertices[triangle[i].primitive][triangle[i].vertex]);
        shell.indices.insert(shell.indices.end(), {ids[0],ids[2],ids[1]});
    }
    return shell;
}
}
struct ZombieCavityPhysics::Impl {
    struct Entry {
        explicit Entry(std::shared_ptr<PhysicsWorld> world) : objects(std::move(world)) {}
        b3BodyId cavity{};
        std::vector<b3ShapeId> shapes;
        struct DeleteMesh { void operator()(b3MeshData* mesh) const { b3DestroyMesh(mesh); } };
        std::vector<std::unique_ptr<b3MeshData, DeleteMesh>> meshes;
        int ownerGroup = 0;
        BoxLayer objects;
        std::array<std::uint32_t,Pose::torsoPieces> keys{};
        std::unique_ptr<BoxLayer> rope;
        void append(std::vector<Pose>& result, std::size_t owner) const {
            for (std::size_t i=0; i<objects.count(); ++i) {
                const auto box=objects.pose(i);
                result.push_back({keys[i],box.center,box.rotation});
            }
            if (rope) result.push_back(ropePose(*rope,owner));
        }
        void remove(std::size_t index) {
            keys[index] = keys[objects.count()-1];
            objects.remove(index);
        }
        glm::vec3 scale{1};
        std::uint64_t revision = 0;
        ~Entry() {
            if (b3Body_IsValid(cavity)) b3DestroyBody(cavity);
        }
    };
    std::shared_ptr<PhysicsWorld> world;
    std::unordered_map<std::size_t,std::array<std::unique_ptr<Entry>,2>> entries;
};
ZombieCavityPhysics::ZombieCavityPhysics(std::shared_ptr<PhysicsWorld> world) : impl_(std::make_unique<Impl>()) {
    impl_->world=std::move(world);
}
ZombieCavityPhysics::~ZombieCavityPhysics() = default;
bool ZombieCavityPhysics::canUnload(std::size_t id, const HouseFloorplan& plan, bool ownerInside) const {
    const auto found=impl_->entries.find(id);
    if (found==impl_->entries.end()) return true;
    const auto ready=[&](const BoxLayer& layer,bool rope) {
        for (std::size_t i=0;i<layer.count();++i) {
            const auto center=layer.pose(i).center;
            if (!ownerInside) {
                if (plan.containsInterior(center)) return false;
                continue;
            }
            if (!plan.containsInterior(center) || !layer.settledForUnload(i)) return false;
            const auto body=b3Shape_GetBody(layer.colliderShape(i,0));
            const int joints=rope ? int(i>0)+int(i+1<layer.count()) : 0;
            if (impl_->world->isGrabbed(body) || impl_->world->isCraftingHeld(body) ||
                b3Body_GetJointCount(body)!=joints) return false;
        }
        return true;
    };
    for (const auto& entry:found->second)
        if (entry && (!ready(entry->objects,false) || (entry->rope && !ready(*entry->rope,true)))) return false;
    return true;
}

std::vector<ZombieCavityPhysics::Saved> ZombieCavityPhysics::capture(std::size_t id) const {
    std::vector<Saved> saved;
    const auto found=impl_->entries.find(id);
    if (found==impl_->entries.end()) return saved;
    for (std::size_t r=0;r<found->second.size();++r) {
        const auto& entry=found->second[r];
        if (!entry) continue;
        auto& region=saved.emplace_back(Saved{ZombieWoundRegion(r),{},{}});
        for (std::size_t i=0;i<entry->objects.count();++i) {
            const auto pose=entry->objects.pose(i);
            region.objects.push_back({entry->keys[i],pose.center,pose.rotation});
        }
        if (entry->rope) for (std::size_t i=0;i<entry->rope->count();++i) {
            const auto pose=entry->rope->pose(i);
            region.rope.push_back({Pose::key(id,Pose::ropeSlot),pose.center,pose.rotation});
        }
    }
    return saved;
}

void ZombieCavityPhysics::wound(std::size_t id, const AnimatedModel& asset, const ZombieWoundGeometry& geometry,
                               const ZombieWound& wound, const glm::mat4& frame, glm::vec3 velocity, const Saved* saved) {
    auto& owned=impl_->entries[id][std::size_t(geometry.region)];
    const bool fresh=!owned;
    if (fresh) owned=std::make_unique<Impl::Entry>(impl_->world);
    auto& entry=*owned;
    if (entry.revision==wound.revision) return;
    auto shell=makeShell(asset,geometry,wound);
    // Keep cavity queries small even when Box3D's contact padding covers
    // the complete shell.
    std::vector<std::unique_ptr<b3MeshData, Impl::Entry::DeleteMesh>> meshes;
    constexpr std::size_t trianglesPerShape = 192;
    for (std::size_t begin = 0; begin < shell.indices.size(); begin += trianglesPerShape*3) {
        b3MeshDef def{};
        def.vertices=shell.vertices.data(); def.vertexCount=int(shell.vertices.size());
        def.indices=shell.indices.data()+begin;
        def.triangleCount=int(std::min(trianglesPerShape*3,shell.indices.size()-begin)/3);
        def.weldVertices=true; def.weldTolerance=.00001f; def.identifyEdges=true;
        auto* mesh=b3CreateMesh(&def,nullptr,0);
        if (!mesh) throw std::runtime_error("Cannot create hollow zombie cavity collider");
        meshes.emplace_back(mesh);
    }
    if (fresh) {
        const auto target=transform(frame);
        auto body=b3DefaultBodyDef(); body.type=b3_kinematicBody;
        body.position=target.p; body.rotation=target.q;
        entry.cavity=b3CreateBody(impl_->world->id(),&body);
        entry.scale={glm::length(glm::vec3(frame[0])),glm::length(glm::vec3(frame[1])),glm::length(glm::vec3(frame[2]))};
    }
    for (const auto shape : entry.shapes) b3DestroyShape(shape,true);
    entry.shapes.clear();
    entry.meshes = std::move(meshes);
    // Opposite signed groups identify the owning cavity/contents. Positive
    // prop groups retain collisions between objects belonging to this zombie.
    if (fresh) entry.ownerGroup=-impl_->world->allocateCollisionGroup();
    for (const auto& mesh : entry.meshes) {
        auto shape=b3DefaultShapeDef(); shape.density=0;
        shape.filter.categoryBits=zombieCavityCategory; shape.filter.maskBits=zombieContentsCategory;
        shape.filter.groupIndex=-entry.ownerGroup; shape.enableCustomFiltering=true;
        shape.baseMaterial.friction=.5f;
        entry.shapes.push_back(b3CreateMeshShape(entry.cavity,&shape,mesh.get(),vec(entry.scale)));
    }
    if (fresh) {
        const auto localCenter=glm::vec3(glm::inverse(geometry.referenceFrame)*glm::vec4(geometry.center,1));
        BoxSpawnMotion motion;
        motion.acoustics=contentsAcoustics;
        motion.velocity=velocity; motion.continuous=true;
        motion.mass=contentsDensity*Pose::pieceSize.x*Pose::pieceSize.y*Pose::pieceSize.z;
        motion.friction=.6f; motion.linearDamping=.2f; motion.angularDamping=.4f;
        motion.filter={zombieContentsCategory,
            ordinaryBodyCategory|interiorBoxCategory|doorBodyCategory|zombieCavityCategory|zombieContentsCategory,entry.ownerGroup};
        const bool head = geometry.region == ZombieWoundRegion::head;
        const auto count=saved ? saved->objects.size() : (head ? 1 : Pose::torsoPieces);
        for (std::size_t i=0; i<count; ++i) {
            if (saved) {
                const auto& piece=saved->objects[i];
                motion.rotation=piece.rotation;
                entry.keys[i]=piece.key;
                entry.objects.add(piece.center,Pose::pieceSize,motion);
                continue;
            }
            // Two columns and three rows leave gaps between the larger contents.
            const auto local=localCenter+(head ? glm::vec3(0) : glm::vec3((float(i%2)-.5f)*.09f,(float(i/2)-1)*.10f,0));
            const auto center=frame*glm::vec4(local,1);
            entry.keys[i]=Pose::key(id,head ? Pose::brainSlot : i);
            entry.objects.add(glm::vec3(center),Pose::pieceSize,motion);
        }
        if (!head && (!saved || !saved->rope.empty())) {
            entry.rope=std::make_unique<BoxLayer>(impl_->world);
            const auto rotation=frameRotation(frame*glm::inverse(geometry.referenceFrame));
            spawnRope(*entry.rope,glm::vec3(frame*glm::vec4(localCenter,1)),rotation,motion,saved);
        }
    }
    if (saved) {
        const auto sleep=[](const BoxLayer& layer) {
            for (std::size_t i=0;i<layer.count();++i)
                b3Body_SetAwake(b3Shape_GetBody(layer.colliderShape(i,0)),false);
        };
        sleep(entry.objects);
        if (entry.rope) sleep(*entry.rope);
    } else {
        entry.objects.wake();
        if (entry.rope) entry.rope->wake();
    }
    entry.revision=wound.revision;
}
void ZombieCavityPhysics::move(std::size_t id, ZombieWoundRegion region, const glm::mat4& frame, float seconds) {
    auto& entry=*impl_->entries.at(id)[std::size_t(region)];
    if (seconds>0) b3Body_SetTargetTransform(entry.cavity,transform(frame),seconds,true);
}
bool ZombieCavityPhysics::has(std::size_t id, ZombieWoundRegion region) const {
    const auto found = impl_->entries.find(id);
    return found != impl_->entries.end() && bool(found->second[std::size_t(region)]);
}
void ZombieCavityPhysics::prepare(PhysicsScene* scene) {
    if (!scene) return;
    for (const auto& item : impl_->entries)
        for (const auto& entry : item.second) if (entry) {
            scene->prepare(entry->objects,1);
            if (entry->rope) scene->prepare(*entry->rope,1);
        }
}
void ZombieCavityPhysics::removeContentsBelow(float cutoffY) {
    for (const auto& item : impl_->entries)
        for (const auto& entry : item.second) if (entry) {
            for (std::size_t i = 0; i < entry->objects.count();) {
                if (entry->objects.belowHeight(i, cutoffY)) entry->remove(i);
                else ++i;
            }
            if (entry->rope) for (std::size_t i=0; i<entry->rope->count(); ++i) {
                if (entry->rope->belowHeight(i,cutoffY)) {
                    entry->rope.reset();
                    break;
                }
            }
        }
}
void ZombieCavityPhysics::remove(std::size_t id) { impl_->entries.erase(id); }
std::vector<std::pair<std::size_t,ZombieWoundRegion>> ZombieCavityPhysics::ids() const {
    std::vector<std::pair<std::size_t,ZombieWoundRegion>> result;
    for (const auto& item : impl_->entries)
        for (std::size_t region=0; region<item.second.size(); ++region)
            if (item.second[region]) result.emplace_back(item.first,ZombieWoundRegion(region));
    return result;
}
std::vector<ZombieContentPose> ZombieCavityPhysics::contents() const {
    std::vector<ZombieContentPose> result;
    for (const auto& [id,regions] : impl_->entries)
        for (const auto& entry : regions) if (entry) entry->append(result,id);
    return result;
}
std::optional<PropItemGeometry> ZombieCavityPhysics::captureItem(const PhysicsProp& prop) const {
    for (const auto& owner : impl_->entries) {
        const auto& regions=owner.second;
        for (std::size_t i=0; i<regions.size(); ++i) {
            const auto& entry=regions[i];
            if (!entry) continue;
            // Inventory stores a rigid mesh. A live link can be grabbed, but
            // acquiring a single segment would break its neighbours' joints.
            const bool brain=i==std::size_t(ZombieWoundRegion::head);
            const auto color=brain ? glm::vec3(.55f,.34f,.37f) : glm::vec3(.5f,.025f,.035f);
            auto result=captureBoxPropItem(entry->objects,prop,"Zombie contents",color);
            if (!result) continue;
            result->acoustics=contentsAcoustics;
            const Pose pose{entry->keys[result->pose.index]};
            result->model.mesh=propItemVisual(zombieCavityContents(brain),pose.pieceTransform());
            return result;
        }
    }
    return {};
}
bool ZombieCavityPhysics::eraseItem(const PhysicsProp& prop) {
    for (const auto& [id,regions]:impl_->entries) {
        (void)id;
        for (const auto& entry:regions) if (entry) if (const auto index=entry->objects.indexOf(prop)) {
            entry->remove(*index); return true;
        }
    }
    return false;
}

std::vector<ZombieContentPose> ZombieCavityPhysics::contentsForIds(const std::vector<std::size_t>& ids,
        std::size_t maxCount) const {
    std::vector<ZombieContentPose> result;
    if (!maxCount || impl_->entries.empty()) return result;
    result.reserve(std::min(maxCount,impl_->entries.size()*Pose::slots));
    for (const auto id : ids) {
        const auto found = impl_->entries.find(id);
        if (found == impl_->entries.end()) continue;
        std::size_t count=0;
        for (const auto& entry : found->second) if (entry)
            count+=entry->objects.count()+bool(entry->rope);
        if (count>maxCount-result.size()) break;
        for (const auto& entry : found->second) if (entry) entry->append(result,id);
        if (result.size()==maxCount) break;
    }
    return result;
}
} // namespace viewer
