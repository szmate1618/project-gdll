#include "box_layer.hpp"
#include "affine_transform.hpp"
#include "water_forces.hpp"
#include "collision_world.hpp"
#include "collision_box.hpp"
#include "physics_world.hpp"
#include "physics_impacts.hpp"
#include "simulation_clock.hpp"

#include <box3d/box3d.h>
#include <box3d/constants.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

namespace viewer {
namespace {
b3Vec3 vector(glm::vec3 p) { return {p.x, p.y, p.z}; }
glm::vec3 vector(b3Vec3 p) { return {p.x, p.y, p.z}; }
bool finite(glm::vec3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }

glm::vec3 colliderEnvelope(const std::vector<PropCollider>& parts) {
    if (parts.empty() || parts.size()>64) throw std::invalid_argument("A prop requires 1–64 collider parts");
    glm::vec3 half(0);
    for (const auto& part : parts) {
        if (!finite(part.center) || !finite(part.halfExtents) || !std::isfinite(glm::length(part.rotation)) ||
            std::abs(glm::length(part.rotation)-1)>.001f ||
            glm::any(glm::lessThanEqual(part.halfExtents,glm::vec3(0))) ||
            (part.shape!=PropColliderShape::Box && part.shape!=PropColliderShape::Sphere) ||
            (part.shape==PropColliderShape::Sphere &&
                (std::abs(part.halfExtents.x-part.halfExtents.y)>1e-6f || std::abs(part.halfExtents.x-part.halfExtents.z)>1e-6f)))
            throw std::invalid_argument("Invalid prop collider part");
        const auto axes=glm::mat3_cast(part.rotation);
        const auto extent=glm::abs(axes[0])*part.halfExtents.x+glm::abs(axes[1])*part.halfExtents.y+glm::abs(axes[2])*part.halfExtents.z;
        half=glm::max(half,glm::abs(part.center)+extent);
    }
    if (glm::any(glm::greaterThan(half,glm::vec3(2)))) throw std::invalid_argument("Prop colliders exceed the 4 metre body limit");
    return half;
}
float colliderVolume(const std::vector<PropCollider>& parts) {
    double volume=0;
    for (const auto& part:parts) volume+=colliderVolume(part);
    if (!std::isfinite(volume) || volume<=0 || !std::isfinite(static_cast<float>(volume)) || static_cast<float>(volume)<=0)
        throw std::invalid_argument("Invalid prop collider volume");
    return static_cast<float>(volume);
}
std::vector<PropCollider> massedColliders(const std::vector<PropCollider>& parts,float mass) {
    const bool authored=parts.front().massKg>0;
    double total=0;
    for (const auto& part:parts) {
        if (!std::isfinite(part.massKg) || part.massKg<0 || (part.massKg>0)!=authored)
            throw std::invalid_argument("Prop collider masses must be positive for every part or omitted for all parts");
        total+=authored ? part.massKg : colliderVolume(part);
    }
    std::vector<PropCollider> result=parts;
    for (auto& part:result) {
        const double weight=authored ? part.massKg : colliderVolume(part);
        part.massKg=static_cast<float>(mass*weight/total);
        const float density=static_cast<float>(part.massKg/colliderVolume(part));
        if (!std::isfinite(part.massKg) || part.massKg<=0 || !std::isfinite(density) || density<=0)
            throw std::invalid_argument("Invalid prop collider mass");
    }
    return result;
}
std::vector<b3ShapeId> createColliders(b3BodyId body, const std::vector<PropCollider>& parts,
    b3Filter filter, float friction, void* owner, bool hitEvents=false) {
    auto definition=b3DefaultShapeDef();
    definition.filter=filter; definition.baseMaterial.friction=friction;
    definition.userData=owner; definition.updateBodyMass=false;
    definition.enableCustomFiltering=true;
    definition.enableHitEvents=hitEvents;
    std::vector<b3ShapeId> shapes;
    shapes.reserve(parts.size());
    try {
        for (const auto& part:parts) {
            definition.baseMaterial.userMaterialId=part.materialId;
            b3ShapeId shape{};
            if (part.shape==PropColliderShape::Sphere) {
                const b3Sphere sphere{vector(part.center),part.halfExtents.x};
                definition.density=static_cast<float>(part.massKg/colliderVolume(part));
                shape=b3CreateSphereShape(body,&definition,&sphere);
            } else {
                const auto h=part.halfExtents;
                const auto q=part.rotation;
                const auto hull=b3MakeTransformedBoxHull(h.x,h.y,h.z,{vector(part.center),{{q.x,q.y,q.z},q.w}});
                // Box3D thickens very thin boxes. Use the resulting volume so
                // each shape still contributes exactly its assigned mass.
                definition.density=part.massKg/hull.base.volume;
                shape=b3CreateHullShape(body,&definition,&hull.base);
            }
            if (!b3Shape_IsValid(shape)) throw std::runtime_error("Cannot create prop collider");
            shapes.push_back(shape);
        }
    } catch (...) {
        for (const auto shape:shapes) b3DestroyShape(shape,false);
        throw;
    }
    return shapes;
}
b3CastOutput rayCollider(const BoxPose& pose, PropColliderShape shape, glm::vec3 origin, glm::vec3 translation) {
    const auto inverse=glm::conjugate(pose.rotation);
    b3RayCastInput ray{};
    ray.origin=vector(inverse*(origin-pose.center)); ray.translation=vector(inverse*translation); ray.maxFraction=1.000001f;
    if (shape==PropColliderShape::Sphere) {
        const b3Sphere sphere{b3Vec3_zero,pose.halfExtents.x};
        return b3RayCastSphere(&sphere,&ray);
    }
    const auto h=pose.halfExtents;
    const auto hull=b3MakeBoxHull(h.x,h.y,h.z);
    return b3RayCastHull(&hull.base,&ray);
}
b3Capsule localCapsule(const BoxPose& box, glm::vec3 feet, float radius, float height, float skin) {
    const auto inverse = glm::conjugate(box.rotation);
    return {vector(inverse * (feet + glm::vec3(0, radius, 0) - box.center)),
            vector(inverse * (feet + glm::vec3(0, height - radius, 0) - box.center)), radius + skin};
}

template<class Visit>
bool visitBoxContacts(const BoxPose& box, const b3Capsule& capsule, const Visit& visit) {
    const auto h = box.halfExtents;
    const auto hull = b3MakeBoxHull(h.x, h.y, h.z);
    std::array<b3LocalManifoldPoint, 8> points{};
    b3LocalManifold manifold{};
    manifold.points = points.data();
    b3SimplexCache cache{};
    b3CollideHullAndCapsule(&manifold, static_cast<int>(points.size()), &hull.base, &capsule, b3Transform_identity, &cache);
    for (int i = 0; i < manifold.pointCount; ++i) {
        if (points[i].separation < 0 &&
            !visit(Contact{box.rotation * vector(manifold.normal),
                           box.center + box.rotation * vector(points[i].point), -points[i].separation}))
            return false;
    }
    return true;
}

template<class Visit>
bool visitCapsuleContacts(const BoxPose& pose, PropColliderShape shape,
    glm::vec3 feet, float radius, float height, float skin, const Visit& visit) {
    if (shape == PropColliderShape::Box) {
        const auto capsule = localCapsule(pose, feet, radius, height, skin);
        // A hit on one part admits the whole compound body. In another part's
        // local space the capsule axis lies inside the bounds of its endpoints.
        // The gap between those bounds and the box can only underestimate the
        // true distance. Leave Box3D its full speculative margin at the boundary.
        const auto a = vector(capsule.center1), b = vector(capsule.center2);
        const auto gap = glm::max(glm::max(glm::min(a, b), -glm::max(a, b)) - pose.halfExtents, glm::vec3(0));
        const float reach = capsule.radius + B3_SPECULATIVE_DISTANCE;
        if (glm::dot(gap, gap) > reach * reach) return true;
        return visitBoxContacts(pose, capsule, visit);
    }
    const float a=feet.y+radius,b=feet.y+height-radius;
    const glm::vec3 closest(feet.x,std::clamp(pose.center.y,std::min(a,b),std::max(a,b)),feet.z);
    const auto delta=closest-pose.center;
    const float distance=glm::length(delta), depth=radius+skin+pose.halfExtents.x-distance;
    if (depth<=0) return true;
    const auto normal=distance>1e-6f ? delta/distance : glm::vec3(1,0,0);
    return visit(Contact{normal,pose.center+normal*pose.halfExtents.x,depth});
}
std::optional<Contact> orientedBoxContact(const CollisionBox& box,const BoxPose& pose,PropColliderShape shape,float skin) {
    if (shape==PropColliderShape::Box) return collisionBoxContact(box,{pose.center,pose.halfExtents,pose.rotation},skin);
    const auto inverse=glm::conjugate(box.rotation);
    const auto h=box.halfExtents+glm::vec3(skin);
    const auto hull=b3MakeBoxHull(h.x,h.y,h.z);
    const b3Sphere sphere{vector(inverse*(pose.center-box.center)),pose.halfExtents.x};
    std::array<b3LocalManifoldPoint,8> points{};
    b3LocalManifold manifold{}; manifold.points=points.data(); b3SimplexCache cache{};
    b3CollideHullAndSphere(&manifold,static_cast<int>(points.size()),&hull.base,&sphere,b3Transform_identity,&cache);
    const b3LocalManifoldPoint* deepest=nullptr;
    for (int i=0;i<manifold.pointCount;++i)
        if (points[i].separation<0 && (!deepest || points[i].separation<deepest->separation)) deepest=&points[i];
    if (!deepest) return {};
    return Contact{-(box.rotation*vector(manifold.normal)),box.center+box.rotation*vector(deepest->point),-deepest->separation};
}
void pushContact(PhysicsImpacts& impacts,b3BodyId body,const Contact& contact,glm::vec3 velocity,float dt) {
    if (std::abs(contact.normal.y)>.6f) return;
    const auto normal=glm::normalize(glm::vec3(contact.normal.x,0,contact.normal.z));
    const auto bodyVelocity=vector(b3Body_GetWorldPointVelocity(body,vector(contact.point)));
    const float approach=glm::dot(velocity-bodyVelocity,-normal);
    if (approach<=0) return;
    const float mass=b3Body_GetMass(body);
    const float strength=std::min(approach*mass,std::min(approach*500.f,900.f)*std::min(dt,.05f));
    if (strength>0) impacts.endSettling(body);
    b3Body_ApplyLinearImpulse(body,vector(-normal*strength),vector(contact.point),true);
}

} // namespace

std::vector<Contact> boxContacts(const BoxPose& box, glm::vec3 feet, float radius, float height, float skin) {
    std::vector<Contact> contacts;
    visitBoxContacts(box, localCapsule(box, feet, radius, height, skin), [&](const Contact& contact) {
        contacts.push_back(contact);
        return true;
    });
    return contacts;
}

glm::mat4 BoxPose::transform() const {
    return glm::scale(poseTransform(center, rotation), halfExtents * 2.0f);
}

struct BoxLayer::Impl {
    struct RestPose {
        glm::vec3 center;
        glm::quat rotation;
        double since, last;
    };
    struct Entry {
        Impl* owner;
        b3BodyId body{};
        glm::vec3 halfExtents;
        std::size_t index;
        glm::vec2 damping;
        BoxPose retiredPose{};
        std::string dormantBuilding;
        std::unique_ptr<BoxSpawnMotion> boxMotion;
        std::unique_ptr<RestPose> rest;
        std::vector<PropCollider> parts;
        std::vector<b3ShapeId> shapes;
        float mass = 0, displacement = 0;
    };
    std::shared_ptr<PhysicsWorld> world;
    std::vector<std::unique_ptr<Entry>> entries;
    std::uint64_t revision = 1;
    std::uint64_t categories = 0;
    ~Impl() {
        for (const auto& e : entries) {
            if (B3_IS_NON_NULL(e->body)) {
                world->untrackBodyMotion(e->body);
                world->impacts().untrack(e->body);
                b3DestroyBody(e->body);
            }
        }
    }
};

BoxLayer::BoxLayer(std::shared_ptr<PhysicsWorld> world) : impl_(std::make_unique<Impl>()) {
    if (!world) throw std::invalid_argument("Boxes require a physics world");
    impl_->world = std::move(world);
}
BoxLayer::~BoxLayer() = default;
std::size_t BoxLayer::count() const { return impl_->entries.size(); }
std::uint64_t BoxLayer::revision() const { return impl_->revision; }
void BoxLayer::wake() { for (const auto& entry : impl_->entries) if (B3_IS_NON_NULL(entry->body)) b3Body_SetAwake(entry->body,true); }
std::shared_ptr<PhysicsWorld> BoxLayer::physicsWorld() const { return impl_->world; }
PhysicsProp BoxLayer::prop(std::size_t index) const { return {impl_->world,impl_->entries.at(index)->body}; }
const std::vector<PropCollider>& BoxLayer::colliders(std::size_t index) const { return impl_->entries.at(index)->parts; }
b3ShapeId BoxLayer::colliderShape(std::size_t index,std::size_t part) const {
    return impl_->entries.at(index)->shapes.at(part);
}
std::optional<std::size_t> BoxLayer::colliderIndex(std::size_t index,b3ShapeId shape) const {
    const auto& shapes=impl_->entries.at(index)->shapes;
    for (std::size_t part=0;part<shapes.size();++part)
        if (B3_ID_EQUALS(shapes[part],shape)) return part;
    return {};
}
std::optional<std::size_t> BoxLayer::indexOf(const PhysicsProp& prop) const {
    if (prop.valid())
        for (const auto& entry : impl_->entries)
            if (prop == PhysicsProp(impl_->world,entry->body)) return entry->index;
    return std::nullopt;
}
std::size_t BoxLayer::add(glm::vec3 center, glm::vec3 size, const BoxSpawnMotion& motion) {
    if (!finite(size) || glm::any(glm::lessThan(size,glm::vec3(.01f))))
        throw std::invalid_argument("Invalid box dimensions");
    // Articulated canopy panels are always recreated by their ground item.
    auto settings = motion.filter.categoryBits & canopyBodyCategory ? nullptr : std::make_unique<BoxSpawnMotion>(motion);
    const auto index = addCompound(center,{{PropColliderShape::Box,{},size*.5f,motion.materialId}},motion);
    impl_->entries[index]->boxMotion = std::move(settings);
    return index;
}
std::size_t BoxLayer::addCompound(glm::vec3 center,const std::vector<PropCollider>& parts,const BoxSpawnMotion& motion) {
    const auto half=colliderEnvelope(parts);
    const float volume=colliderVolume(parts);
    if (!finite(center) || !finite(motion.velocity) || !finite(motion.angularVelocity) ||
        !std::isfinite(glm::length(motion.rotation)) || std::abs(glm::length(motion.rotation)-1)>.001f ||
        !std::isfinite(motion.displacement) || motion.displacement<0 ||
        !std::isfinite(motion.mass) || motion.mass<0 || !std::isfinite(motion.friction) || motion.friction<0 ||
        !std::isfinite(motion.linearDamping) || motion.linearDamping<0 ||
        !std::isfinite(motion.angularDamping) || motion.angularDamping<0)
        throw std::invalid_argument("Invalid prop dimensions, position or motion");
    // Drops and assembled items can start ahead of a player facing the edge.
    if (const auto* limits = impl_->world->mapLimits())
        center = limits->constrain(center, limits->projectedHalfExtents(half, motion.rotation));
    const auto index=count();
    if (index==impl_->entries.capacity()) impl_->entries.reserve(std::max(std::size_t(8),index*2));
    auto entry=std::make_unique<Impl::Entry>();
    entry->owner=impl_.get(); entry->halfExtents=half; entry->index=index;
    entry->damping={motion.linearDamping,motion.angularDamping};
    entry->mass=motion.mass>0 ? motion.mass : glm::clamp(volume*70.f,8.f,55.f);
    entry->displacement=motion.displacement;
    entry->parts=massedColliders(parts,entry->mass);
    auto definition=b3DefaultBodyDef();
    definition.type=b3_dynamicBody; definition.position={center.x,center.y,center.z};
    definition.rotation={{motion.rotation.x,motion.rotation.y,motion.rotation.z},motion.rotation.w};
    definition.linearVelocity=vector(motion.velocity); definition.angularVelocity=vector(motion.angularVelocity);
    definition.isBullet=motion.continuous;
    definition.linearDamping=motion.linearDamping; definition.angularDamping=motion.angularDamping;
    const auto body=b3CreateBody(impl_->world->id(),&definition);
    entry->body=body;
    try {
        entry->shapes=createColliders(body,entry->parts,motion.filter,motion.friction,entry.get());
        b3Body_ApplyMassFromShapes(body);
        impl_->world->impacts().track(body,motion.acoustics,motion.acousticScale);
    } catch (...) { b3DestroyBody(body); throw; }
    impl_->entries.push_back(std::move(entry));
    impl_->categories|=motion.filter.categoryBits;
    impl_->world->trackBodyMotion(body,impl_->revision);
    impl_->world->waterForces().prop(body,parts,motion.displacement);
    ++impl_->revision;
    return index;
}
void BoxLayer::markInitialSettling(std::size_t first) {
    for (auto i=first;i<count();++i) impl_->world->impacts().beginSettling(impl_->entries[i]->body);
}
void BoxLayer::replaceColliders(std::size_t index,const std::vector<PropCollider>& parts,std::optional<float> massKg) {
    const auto half=colliderEnvelope(parts);
    (void)colliderVolume(parts);
    auto& entry=*impl_->entries.at(index);
    if (!active(index)) throw std::logic_error("Cannot replace retired prop colliders");
    const float mass=massKg.value_or(entry.mass);
    if (!std::isfinite(mass) || mass<=0) throw std::invalid_argument("Invalid replacement prop mass");
    auto replacement=massedColliders(parts,mass);
    std::vector<b3ShapeId> oldShapes(static_cast<std::size_t>(b3Body_GetShapeCount(entry.body)));
    b3Body_GetShapes(entry.body,oldShapes.data(),static_cast<int>(oldShapes.size()));
    const auto solid=std::find_if(oldShapes.begin(),oldShapes.end(),[](b3ShapeId shape) { return !b3Shape_IsSensor(shape); });
    if (solid==oldShapes.end()) throw std::logic_error("Prop body has no solid collider shapes");
    // Aperture sensors have their own query-only filter. Shell replacements
    // must retain the solid body's collision and interaction category.
    const auto filter=b3Shape_GetFilter(*solid);
    const float friction=b3Shape_GetFriction(*solid);
    // Build replacements first: malformed parts cannot erase the last good shape.
    // Box3D stores the body's hit-event setting on its current shapes. Keep
    // it across fill/mass changes without resetting the body's impact cooldown.
    auto replacementShapes=createColliders(entry.body,replacement,filter,friction,&entry,
                                           b3Shape_AreHitEventsEnabled(*solid));
    for (const auto shape:oldShapes) b3DestroyShape(shape,false);
    b3Body_ApplyMassFromShapes(entry.body);
    entry.parts=std::move(replacement); entry.halfExtents=half; entry.mass=mass;
    entry.shapes=std::move(replacementShapes);
    impl_->world->waterForces().prop(entry.body,entry.parts,entry.displacement);
    b3Body_SetAwake(entry.body,true);
    ++impl_->revision;
}
void BoxLayer::remove(std::size_t index) {
    retire(index);
    if (index+1<count()) {
        impl_->entries[index] = std::move(impl_->entries.back());
        impl_->entries[index]->index = index;
    }
    impl_->entries.pop_back();
    ++impl_->revision;
}
void BoxLayer::retire(std::size_t index) {
    auto& entry = *impl_->entries.at(index);
    entry.dormantBuilding.clear();
    entry.rest.reset();
    if (!active(index)) return;
    entry.retiredPose = pose(index);
    impl_->world->untrackBodyMotion(entry.body);
    impl_->world->impacts().untrack(entry.body);
    b3DestroyBody(entry.body);
    entry.body = b3_nullBodyId;
    ++impl_->revision;
}
void BoxLayer::addInactive(BoxPose pose, std::string building) {
    if (pose.index != count() || !finite(pose.center) || !finite(pose.halfExtents) ||
        glm::any(glm::lessThan(pose.halfExtents,glm::vec3(.005f))) ||
        !std::isfinite(glm::length(pose.rotation)) || std::abs(glm::length(pose.rotation)-1)>.001f)
        throw std::invalid_argument("Invalid inactive box");
    auto entry = std::make_unique<Impl::Entry>();
    entry->owner = impl_.get();
    entry->index = pose.index;
    entry->halfExtents = pose.halfExtents;
    entry->retiredPose = pose;
    entry->dormantBuilding = std::move(building);
    impl_->entries.push_back(std::move(entry));
    ++impl_->revision;
}
const std::string& BoxLayer::dormantBuilding(std::size_t index) const {
    return impl_->entries.at(index)->dormantBuilding;
}
bool BoxLayer::canUnload(std::size_t index) const {
    const auto& entry = *impl_->entries.at(index);
    return entry.boxMotion && active(index) && settledForUnload(index) &&
        !impl_->world->isGrabbed(entry.body) && !impl_->world->isCraftingHeld(entry.body) &&
        b3Body_GetJointCount(entry.body)==0;
}
void BoxLayer::unload(std::size_t index, const std::string& building) {
    auto& entry = *impl_->entries.at(index);
    retire(index);
    entry.dormantBuilding = building;
}
void BoxLayer::reactivate(std::size_t index) {
    const auto& entry = *impl_->entries.at(index);
    if (active(index)) throw std::logic_error("Box slot already active");
    const auto& pose = entry.retiredPose;
    auto motion = entry.boxMotion ? *entry.boxMotion : BoxSpawnMotion{};
    motion.rotation = pose.rotation;
    motion.velocity = motion.angularVelocity = glm::vec3(0);
    add(pose.center, pose.halfExtents*2.f, motion);
    // Shape user data borrows the heap entry, independent of its vector slot.
    impl_->entries[index] = std::move(impl_->entries.back());
    impl_->entries[index]->index = index;
    impl_->entries.pop_back();
}
bool BoxLayer::active(std::size_t index) const {
    return B3_IS_NON_NULL(impl_->entries.at(index)->body);
}
bool BoxLayer::belowHeight(std::size_t index, float cutoffY) const {
    if (!std::isfinite(cutoffY)) throw std::invalid_argument("Box cleanup height must be finite");
    return active(index) && b3Body_ComputeAABB(impl_->entries.at(index)->body).upperBound.y < cutoffY;
}
void BoxLayer::retireBelow(float cutoffY) {
    if (!std::isfinite(cutoffY)) throw std::invalid_argument("Box cleanup height must be finite");
    for (std::size_t i = 0; i < count(); ++i)
        if (belowHeight(i, cutoffY)) retire(i);
}
BoxPose BoxLayer::pose(std::size_t index) const {
    const auto& e = *impl_->entries.at(index);
    if (!active(index)) return {index, e.retiredPose.center, e.halfExtents, e.retiredPose.rotation};
    const auto p = b3Body_GetPosition(e.body);
    const auto q = b3Body_GetRotation(e.body);
    return {index, {p.x, p.y, p.z}, e.halfExtents, {q.s, q.v.x, q.v.y, q.v.z}};
}
void BoxLayer::setPose(std::size_t index, glm::vec3 center, glm::quat q) {
    if (!finite(center) || !std::isfinite(glm::length(q)) || std::abs(glm::length(q) - 1) > .001f)
        throw std::invalid_argument("Invalid replicated box pose");
    if (!active(index)) throw std::logic_error("Cannot move a retired box");
    impl_->world->impacts().endSettling(impl_->entries.at(index)->body);
    b3Body_SetTransform(impl_->entries.at(index)->body, {center.x, center.y, center.z}, {{q.x, q.y, q.z}, q.w});
    b3Body_SetLinearVelocity(impl_->entries.at(index)->body, b3Vec3_zero);
    b3Body_SetAngularVelocity(impl_->entries.at(index)->body, b3Vec3_zero);
    ++impl_->revision;
}
glm::vec3 BoxLayer::velocity(std::size_t index) const {
    return active(index) ? vector(b3Body_GetLinearVelocity(impl_->entries.at(index)->body)) : glm::vec3(0);
}
float BoxLayer::mass(std::size_t index) const { return impl_->entries.at(index)->mass; }
BoxPointState BoxLayer::pointState(std::size_t index, glm::vec3 localPoint) const { return prop(index).pointState(localPoint); }
void BoxLayer::applyImpulse(std::size_t index, glm::vec3 impulse, glm::vec3 point) { prop(index).applyImpulse(impulse,point); }
namespace {
bool hasGroundContact(b3BodyId body, std::vector<b3ContactData>& contacts) {
    contacts.resize(b3Body_GetContactCapacity(body));
    const int count = b3Body_GetContactData(body,contacts.data(),static_cast<int>(contacts.size()));
    for (int i=0; i<count; ++i) {
        const auto& contact = contacts[i];
        const float sign = B3_ID_EQUALS(b3Shape_GetBody(contact.shapeIdB), body) ? 1.f : -1.f;
        for (int j=0; j<contact.manifoldCount; ++j) {
            const auto& manifold = contact.manifolds[j];
            if (sign*manifold.normal.y < .5f) continue;
            for (int k=0; k<manifold.pointCount; ++k)
                if (manifold.points[k].totalNormalImpulse > 0 || manifold.points[k].separation <= .005f)
                    return true;
        }
    }
    return false;
}
}
bool BoxLayer::settledForUnload(std::size_t index) const {
    auto& entry=*impl_->entries.at(index);
    if (!active(index)) return false;
    if (!b3Body_IsAwake(entry.body)) return true;
    // A stack can vibrate indefinitely, keeping its entire contact island
    // awake. Require a stable pose across simulation time and an upward
    // contact, so a pause in mid-air or a slowly rolling prop cannot qualify.
    const double now=SimulationClock::instance().seconds();
    const auto current=pose(index);
    const auto rotationDelta=[&](glm::quat rotation) {
        return std::min(glm::length(rotation-current.rotation),glm::length(rotation+current.rotation));
    };
    auto& rest=entry.rest;
    if (!rest || now<rest->last || now-rest->last>.25 ||
        glm::distance(current.center,rest->center)>.01f || rotationDelta(rest->rotation)>.01f) {
        if (!rest) rest=std::make_unique<Impl::RestPose>();
        *rest={current.center,current.rotation,now,now};
        return false;
    }
    rest->last=now;
    if (now-rest->since<.75 || glm::length(velocity(index))>.1f ||
        b3Length(b3Body_GetAngularVelocity(entry.body))>.25f) return false;
    std::vector<b3ContactData> contacts;
    return hasGroundContact(entry.body,contacts);
}
void BoxLayer::dampOnGroundContact(float linearDamping, float angularDamping) {
    std::vector<b3ContactData> contacts;
    for (const auto& entry : impl_->entries) {
        const auto body = entry->body;
        if (B3_IS_NULL(body) || !b3Body_IsAwake(body)) continue;
        const bool held = impl_->world->isGrabbed(body);
        const bool supported = !held && hasGroundContact(body,contacts);
        b3Body_SetLinearDamping(body,supported ? linearDamping : entry->damping.x);
        b3Body_SetAngularDamping(body,supported ? angularDamping : entry->damping.y);
    }
}
std::optional<BoxRayHit> BoxLayer::raycast(glm::vec3 origin,glm::vec3 direction,float reach) const {
    const float length=glm::length(direction);
    if (!finite(origin) || !finite(direction) || length<1e-6f || !std::isfinite(length) ||
        !std::isfinite(reach) || reach<=0 || reach>1024) return {};
    const auto translation=direction/length*reach, end=origin+translation;
    std::optional<BoxRayHit> closest;
    for (const auto& collider:queryColliders(glm::min(origin,end),glm::max(origin,end),false)) {
        const auto hit=rayCollider(collider.pose,collider.shape,origin,translation);
        if (!hit.hit || (closest && closest->distance<=hit.fraction*reach)) continue;
        const auto point=origin+translation*hit.fraction;
        const auto body=pose(collider.pose.index);
        closest=BoxRayHit{body.index,point,glm::conjugate(body.rotation)*(point-body.center),hit.fraction*reach,
            collider.pose.rotation*vector(hit.normal),collider.materialId};
    }
    return closest;
}
std::vector<BoxPose> BoxLayer::query(glm::vec3 minimum,glm::vec3 maximum) const {
    std::vector<BoxPose> result;
    if (impl_->entries.empty() || !finite(minimum) || !finite(maximum) || glm::any(glm::greaterThan(minimum,maximum))) return result;
    struct Query { const BoxLayer* layer; std::vector<BoxPose>* result; std::set<std::size_t> seen; } query{this,&result,{}};
    auto filter=b3DefaultQueryFilter(); filter.maskBits=impl_->categories;
    b3World_OverlapAABB(impl_->world->id(),{{minimum.x,minimum.y,minimum.z},{maximum.x,maximum.y,maximum.z}},filter,
        [](b3ShapeId shape,void* context) {
            auto& q=*static_cast<Query*>(context);
            const auto* entry=static_cast<Impl::Entry*>(b3Shape_GetUserData(shape));
            if (entry && entry->owner==q.layer->impl_.get() && q.seen.insert(entry->index).second)
                q.result->push_back(q.layer->pose(entry->index));
            return true;
        },&query);
    return result;
}
template<class Visit>
bool BoxLayer::visitColliders(glm::vec3 minimum, glm::vec3 maximum, bool physicalOnly, const Visit& visit) const {
    for (const auto& body:query(minimum,maximum)) {
        const auto& entry=*impl_->entries[body.index];
        if (physicalOnly && impl_->world->isCraftingHeld(entry.body)) continue;
        for (const auto& part:entry.parts) {
            const BoxPose box{body.index,body.center+body.rotation*part.center,part.halfExtents,body.rotation*part.rotation};
            // Box3D already selected conservative broadphase candidates. Let
            // each part's narrow query decide contact: a second exact AABB
            // test can round a reach-boundary ray endpoint outside its face.
            if (!visit(ColliderPose{box,part.shape,part.materialId})) return false;
        }
    }
    return true;
}
std::vector<BoxLayer::ColliderPose> BoxLayer::queryColliders(glm::vec3 minimum,glm::vec3 maximum,bool physicalOnly) const {
    std::vector<ColliderPose> result;
    visitColliders(minimum, maximum, physicalOnly, [&](const ColliderPose& collider) {
        result.push_back(collider);
        return true;
    });
    return result;
}
bool BoxLayer::visitContacts(glm::vec3 feet, float radius, float height, float skin, ContactVisitor visitor) const {
    const float reach = radius + skin;
    return visitColliders(feet - glm::vec3(reach, skin, reach), feet + glm::vec3(reach, height + skin, reach), true,
        [&](const ColliderPose& collider) {
            return visitCapsuleContacts(collider.pose, collider.shape, feet, radius, height, skin, visitor);
        });
}
void BoxLayer::appendContacts(glm::vec3 feet,float radius,float height,float skin,std::vector<Contact>& contacts) const {
    visitContacts(feet, radius, height, skin, {&contacts, [](void* context, const Contact& contact) {
        static_cast<std::vector<Contact>*>(context)->push_back(contact);
        return true;
    }});
}
void BoxLayer::appendContacts(const CollisionBox& box,float skin,std::vector<Contact>& contacts) const {
    if (!validCollisionBox(box) || !std::isfinite(skin) || skin<0) return;
    const auto bounds=collisionBoxBounds(box,skin);
    for (const auto& collider:queryColliders(bounds.first,bounds.second,true)) {
        const auto contact=orientedBoxContact(box,collider.pose,collider.shape,skin);
        if (contact) contacts.push_back(*contact);
    }
}
std::optional<GroundHit> BoxLayer::groundAt(float x,float z,float minY,float maxY) const {
    std::optional<GroundHit> result;
    const glm::vec3 origin(x,maxY+.001f,z), translation(0,minY-maxY-.002f,0);
    for (const auto& collider:queryColliders({x,minY,z},{x,maxY,z},true)) {
        const auto hit=rayCollider(collider.pose,collider.shape,origin,translation);
        if (!hit.hit) continue;
        const float y=origin.y+translation.y*hit.fraction;
        const auto normal=collider.pose.rotation*vector(hit.normal);
        if (normal.y>.0001f && y>=minY-.0001f && y<=maxY+.0001f && (!result || y>result->height))
            result=GroundHit{y,normal};
    }
    return result;
}
bool BoxLayer::blocksSight(glm::vec3 origin,glm::vec3 target) const {
    for (const auto& collider:queryColliders(glm::min(origin,target),glm::max(origin,target),false)) {
        const auto& box=collider.pose;
        const auto inverse=glm::conjugate(box.rotation);
        const auto start=inverse*(origin-box.center), end=inverse*(target-box.center);
        const auto inside=[&](glm::vec3 point) {
            return collider.shape==PropColliderShape::Sphere ? glm::length(point)<=box.halfExtents.x :
                glm::all(glm::lessThanEqual(glm::abs(point),box.halfExtents));
        };
        if (inside(start) || inside(end) || rayCollider(box,collider.shape,origin,target-origin).hit) return true;
    }
    return false;
}
void BoxLayer::push(glm::vec3 feet,float radius,float height,glm::vec3 velocity,float dt) {
    if (!finite(feet) || !finite(velocity) || !std::isfinite(dt) || dt<=0) return;
    const float reach=radius+.003f;
    std::map<std::size_t,Contact> deepest;
    for (const auto& collider:queryColliders(feet-glm::vec3(reach,0,reach),feet+glm::vec3(reach,height,reach),true)) {
        visitCapsuleContacts(collider.pose,collider.shape,feet,radius,height,.003f,[&](const Contact& contact) {
            const auto found=deepest.find(collider.pose.index);
            if (found==deepest.end() || found->second.depth<contact.depth) deepest.insert_or_assign(collider.pose.index,contact);
            return true;
        });
    }
    for (const auto& [index,contact]:deepest) pushContact(impl_->world->impacts(),impl_->entries[index]->body,contact,velocity,dt);
}
void BoxLayer::push(const CollisionBox& box,glm::vec3 velocity,float dt) {
    if (!validCollisionBox(box) || !finite(velocity) || !std::isfinite(dt) || dt<=0) return;
    const auto bounds=collisionBoxBounds(box,.003f);
    std::map<std::size_t,Contact> deepest;
    for (const auto& collider:queryColliders(bounds.first,bounds.second,true)) {
        const auto contact=orientedBoxContact(box,collider.pose,collider.shape,.003f);
        if (!contact) continue;
        const auto found=deepest.find(collider.pose.index);
        if (found==deepest.end() || found->second.depth<contact->depth) deepest.insert_or_assign(collider.pose.index,*contact);
    }
    for (const auto& [index,contact]:deepest) pushContact(impl_->world->impacts(),impl_->entries[index]->body,contact,velocity,dt);
}
std::vector<glm::vec3> BoxLayer::debugLines(glm::vec3 minimum,glm::vec3 maximum) const {
    std::vector<glm::vec3> result;
    for (const auto& collider:queryColliders(minimum,maximum,false)) {
        const auto& box=collider.pose;
        if (collider.shape==PropColliderShape::Sphere) {
            constexpr int segments=24;
            for (int axis=0;axis<3;++axis) for (int segment=0;segment<segments;++segment) {
                for (int endpoint=0;endpoint<2;++endpoint) {
                    const float angle=(segment+endpoint)*6.28318530718f/segments;
                    glm::vec3 point(0); point[(axis+1)%3]=std::cos(angle)*box.halfExtents.x;
                    point[(axis+2)%3]=std::sin(angle)*box.halfExtents.x;
                    result.push_back(box.center+box.rotation*point);
                }
            }
            continue;
        }
        const auto corners=collisionBoxCorners({box.center,box.halfExtents,box.rotation});
        for (unsigned i=0;i<corners.size();++i) for (unsigned bit:{1u,2u,4u})
            if (!(i&bit)) result.insert(result.end(),{corners[i],corners[i|bit]});
    }
    return result;
}
Model BoxLayer::unitCube() {
    Model model;
    Material material;
    material.baseColor = {.48f, .34f, .22f, 1};
    model.materials.push_back(material);
    Primitive cube;
    cube.material = 0;
    for (const auto normal : std::array<glm::vec3, 6>{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}}) {
        const auto u = std::abs(normal.y) > .5f ? glm::vec3(1, 0, 0) : glm::normalize(glm::cross(glm::vec3(0, 1, 0), normal));
        const auto v = glm::cross(normal, u);
        const auto first = static_cast<std::uint32_t>(cube.vertices.size());
        for (const auto corner : std::array<glm::vec2, 4>{{{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}}) {
            Vertex vertex;
            vertex.position = (normal + u * corner.x + v * corner.y) * .5f;
            vertex.normal = normal;
            cube.vertices.push_back(vertex);
        }
        for (const auto i : {0u, 1u, 2u, 0u, 2u, 3u}) cube.indices.push_back(first + i);
    }
    model.primitives.push_back(std::move(cube));
    model.boundsMin = glm::vec3(-.5f); model.boundsMax = glm::vec3(.5f);
    return model;
}
} // namespace viewer
