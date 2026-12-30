#include "dog_ragdoll.hpp"
#include "affine_transform.hpp"
#include "skinning_palette.hpp"
#include "dog_layer.hpp"
#include "physics_world.hpp"
#include "water_forces.hpp"
#include "physics_scene.hpp"
#include "corpse_settling.hpp"
#include "door_layer.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
// The two torso segments, head, four two-link legs and two tail segments.
constexpr std::size_t partCount = 13;
constexpr std::array<const char*, partCount> names{
    "hips", "chest", "head", "f_upper.L", "f_lower.L", "f_upper.R", "f_lower.R",
    "h_upper.L", "h_lower.L", "h_upper.R", "h_lower.R", "tail1", "tail2"};
constexpr std::array<const char*, partCount> ends{
    "chest", "neck", "jaw", "f_lower.L", "f_paw.L", "f_lower.R", "f_paw.R",
    "h_lower.L", "h_paw.L", "h_lower.R", "h_paw.R", "tail2", nullptr};
constexpr std::array<int, partCount> parents{-1, 0, 1, 1, 3, 1, 5, 0, 7, 0, 9, 0, 11};
constexpr std::array<float, partCount> masses{8, 8, 3, 1, .6f, 1, .6f, 1.5f, .8f, 1.5f, .8f, .25f, .15f};
b3Pos position(glm::vec3 p) { return {p.x,p.y,p.z}; }
b3Vec3 vector(glm::vec3 p) { return {p.x,p.y,p.z}; }
b3Quat quaternion(glm::quat q) { return {{q.x,q.y,q.z},q.w}; }
glm::mat4 bodyTransform(b3BodyId body) {
    const auto t = b3Body_GetTransform(body);
    return poseTransform({float(t.p.x), float(t.p.y), float(t.p.z)}, {t.q.s, t.q.v.x, t.q.v.y, t.q.v.z});
}
std::vector<glm::mat4> animationPose(const AnimatedModel& asset, const DogInstance& dog, double seconds) {
    return sampleAnimatedPose(asset, dog.attacking ? dog.attackSeconds : dog.walking ? dog.walkSeconds : seconds,
                              dog.attacking ? 0 : dog.phase, dogAnimationClip(asset,dog));
}
}

struct DogRagdoll::Impl {
    std::shared_ptr<PhysicsWorld> world;
    const AnimatedModel& asset;
    glm::mat4 root;
    std::vector<glm::mat4> captured;
    std::array<int,partCount> bones{};
    std::array<b3BodyId,partCount> bodies{};
    std::array<glm::mat4,partCount> inverseInitial{};
    std::uint64_t revision = 1;
    mutable std::uint64_t published = 0;

    Impl(std::shared_ptr<PhysicsWorld> simulation, const AnimatedModel& model, const DogInstance& dog, double seconds)
        : world(std::move(simulation)), asset(model), root(dog.transform), captured(animationPose(asset,dog,seconds)) {}
    ~Impl() {
        for (auto body : bodies) if (b3Body_IsValid(body)) {
            world->corpseSettling().untrack(body);
            world->untrackBodyMotion(body);
            b3DestroyBody(body); // Also destroys attached joints.
        }
    }
    void create(const DogInstance& dog, double seconds, glm::vec3 impulse) {
        const auto find = [&](const char* name) {
            for (std::size_t b = 0; b < asset.skeleton.size(); ++b)
                if (asset.skeleton[b].name == name) return int(b);
            throw std::runtime_error(std::string("Dog ragdoll requires bone: ")+name);
        };
        std::array<glm::vec3,partCount> begin{}, end{};
        // Validate all anatomy before allocating physics resources.
        for (std::size_t p = 0; p < partCount; ++p) {
            bones[p] = find(names[p]);
            begin[p] = glm::vec3(root*captured[bones[p]][3]);
            if (ends[p]) end[p] = glm::vec3(root*captured[find(ends[p])][3]);
            else {
                const auto parent = find("tail1");
                end[p] = begin[p] + (begin[p]-glm::vec3(root*captured[parent][3]))*.7f;
            }
            if (!std::isfinite(glm::length(end[p]-begin[p])) || glm::length(end[p]-begin[p]) < .001f)
                throw std::runtime_error("Degenerate dog ragdoll segment");
        }
        constexpr float elapsed = 1.f/60;
        auto previousDog = dog;
        previousDog.walkSeconds = std::max(0.,dog.walkSeconds-elapsed);
        previousDog.attackSeconds = std::max(0.,dog.attackSeconds-elapsed);
        const auto previous = animationPose(asset,previousDog,seconds-elapsed);
        std::array<glm::quat, partCount> inverseRotation{};
        const int group = world->allocateCollisionGroup();
        for (std::size_t p = 0; p < partCount; ++p) {
            const auto delta = end[p]-begin[p];
            const float length = glm::length(delta);
            // A leg can point almost straight down. The two-vector constructor
            // normalizes the quaternion even for nearly opposite directions.
            const glm::quat rotation(glm::vec3(0,1,0), delta);
            const auto center = (begin[p]+end[p])*.5f;
            const auto initial = poseTransform(center, rotation);
            inverseInitial[p] = glm::inverse(initial);
            inverseRotation[p] = glm::conjugate(rotation);
            auto def = b3DefaultBodyDef();
            def.type = b3_dynamicBody;
            def.position = position(center);
            def.rotation = quaternion(rotation);
            def.linearDamping = .05f; def.angularDamping = .1f;
            bodies[p] = b3CreateBody(world->id(),&def);
            if (!b3Body_IsValid(bodies[p])) throw std::runtime_error("Cannot create dog ragdoll body");
            float radius = p < 2 ? .13f : p == 2 ? .1f : p >= 11 ? .025f : .045f;
            radius = std::min(radius,length*.45f);
            // Keep low paws inside the captured pose's support plane.
            const float clearance = std::max(.002f,center.y-dog.root[3].y);
            radius = std::min(radius,clearance);
            float half = std::max(0.f,length*.5f-radius);
            const float vertical = std::abs((rotation*glm::vec3(0,1,0)).y);
            if (vertical > 1e-5f) half = std::min(half,std::max(0.f,(clearance-radius)/vertical));
            auto shape = b3DefaultShapeDef();
            shape.filter.categoryBits = ragdollBodyCategory;
            shape.filter.maskBits = ~ragdollFloorCategory; // No other corpse's fallback floor.
            shape.filter.groupIndex = group;
            shape.baseMaterial.friction = .65f;
            shape.baseMaterial.rollingResistance = .2f;
            shape.density = masses[p]/(3.14159265f*radius*radius*(2*half+4.f/3*radius));
            if (half > 1e-5f) {
                const b3Capsule capsule{{0,-half,0},{0,half,0},radius};
                b3CreateCapsuleShape(bodies[p],&shape,&capsule);
            } else {
                const b3Sphere sphere{{0,0,0},radius};
                b3CreateSphereShape(bodies[p],&shape,&sphere);
            }
            auto animatedVelocity = glm::vec3(root*(captured[bones[p]][3]-previous[bones[p]][3]))/elapsed;
            const float speed = glm::length(animatedVelocity);
            if (speed > 6) animatedVelocity *= 6/speed;
            b3Body_SetLinearVelocity(bodies[p],vector(dog.locomotionVelocity+animatedVelocity));
            world->trackBodyMotion(bodies[p],revision);
            world->waterForces().limb(bodies[p],radius,half,p < 2 ? 880.f : 1080.f);
            world->corpseSettling().track(bodies[p]);
        }
        for (std::size_t p = 1; p < partCount; ++p) {
            const auto parent = std::size_t(parents[p]);
            const bool knee = p == 4 || p == 6 || p == 8 || p == 10;
            if (knee) {
                auto joint = b3DefaultRevoluteJointDef();
                joint.base.bodyIdA = bodies[parent]; joint.base.bodyIdB = bodies[p];
                joint.base.localFrameA.p = b3Body_GetLocalPoint(bodies[parent],position(begin[p]));
                joint.base.localFrameB.p = b3Body_GetLocalPoint(bodies[p],position(begin[p]));
                const glm::quat frame(glm::vec3(0,0,1), glm::vec3(dog.root[0]));
                joint.base.localFrameA.q = quaternion(inverseRotation[parent]*frame);
                joint.base.localFrameB.q = quaternion(inverseRotation[p]*frame);
                joint.enableLimit = true;
                joint.lowerAngle = glm::radians(-85.f); joint.upperAngle = glm::radians(85.f);
                joint.enableMotor = true; joint.maxMotorTorque = .08f;
                b3CreateRevoluteJoint(world->id(),&joint);
                continue;
            }
            auto joint = b3DefaultSphericalJointDef();
            joint.base.bodyIdA = bodies[parent]; joint.base.bodyIdB = bodies[p];
            joint.base.localFrameA.p = b3Body_GetLocalPoint(bodies[parent],position(begin[p]));
            joint.base.localFrameB.p = b3Body_GetLocalPoint(bodies[p],position(begin[p]));
            // Match world frames at activation, with twist along the segment.
            const glm::quat frame(glm::vec3(0,0,1), end[p]-begin[p]);
            joint.base.localFrameA.q = quaternion(inverseRotation[parent]*frame);
            joint.base.localFrameB.q = quaternion(inverseRotation[p]*frame);
            joint.enableConeLimit = joint.enableTwistLimit = true;
            joint.coneAngle = glm::radians(p == 1 ? 35.f : 60.f);
            joint.lowerTwistAngle = -glm::radians(35.f);
            joint.upperTwistAngle = -joint.lowerTwistAngle;
            joint.enableMotor = true; joint.maxMotorTorque = p >= 11 ? .02f : .15f;
            b3CreateSphericalJoint(world->id(),&joint);
        }
        b3Body_ApplyLinearImpulseToCenter(bodies[1],vector(impulse),true);
        // Loss of balance starts a collapse even from an exactly symmetric idle.
        b3Body_SetAngularVelocity(bodies[1],vector(glm::vec3(dog.root[2])*.8f));
    }
};

DogRagdoll::DogRagdoll(std::shared_ptr<PhysicsWorld> world, const AnimatedModel& asset,
        const DogInstance& dog, double seconds, glm::vec3 impulse)
    : impl_(std::make_unique<Impl>(std::move(world),asset,dog,seconds)) {
    impl_->create(dog,seconds,impulse);
}
DogRagdoll::~DogRagdoll() = default;
void DogRagdoll::prepare(PhysicsScene& scene, DoorLayer* doors) {
    for (const auto body : impl_->bodies) {
        if (!b3Body_IsAwake(body) && impl_->published) continue;
        const auto bounds = b3Body_ComputeAABB(body);
        const auto v = b3Body_GetLinearVelocity(body);
        const glm::vec3 travel = .2f*glm::vec3(v.x,v.y,v.z);
        const glm::vec3 low(bounds.lowerBound.x,bounds.lowerBound.y,bounds.lowerBound.z);
        const glm::vec3 high(bounds.upperBound.x,bounds.upperBound.y,bounds.upperBound.z);
        scene.ensureNear(low+glm::min(travel,glm::vec3(0))-glm::vec3(1),
                         high+glm::max(travel,glm::vec3(0))+glm::vec3(1));
        if (doors) doors->activateNear((low+high)*.5f,3);
    }
}
bool DogRagdoll::publish(DogInstance& dog) const {
    auto& rig = *impl_;
    if (rig.published == rig.revision && !dog.ragdollBones.empty()) return false;
    const auto count = rig.asset.skeleton.size();
    dog.ragdollBones.resize(count);
    auto& current = dog.ragdollBones;
    const auto inverseRoot = glm::inverse(dog.transform);
    std::vector<bool> ready(count,false);
    for (std::size_t p = 0; p < partCount; ++p) {
        const auto bone = std::size_t(rig.bones[p]);
        current[bone] = inverseRoot*bodyTransform(rig.bodies[p])*rig.inverseInitial[p]*
            rig.root*rig.captured[bone];
        ready[bone] = true;
    }
    std::function<void(std::size_t)> resolve = [&](std::size_t b) {
        if (ready[b]) return;
        const int parent = rig.asset.skeleton[b].parent;
        if (parent >= 0) {
            resolve(std::size_t(parent));
            current[b] = current[parent]*glm::inverse(rig.captured[parent])*rig.captured[b];
        } else current[b] = rig.captured[b];
        ready[b] = true;
    };
    for (std::size_t b = 0; b < count; ++b) resolve(b);
    applyInverseBinds(rig.asset, current.data(), current.data());
    updateDogCorpseBounds(dog,rig.asset);
    rig.published = rig.revision;
    // Feet/yaw remain a rigid root for skinning; interest follows the corpse.
    dog.root[3] = glm::vec4((dog.ragdollBounds->minimum+dog.ragdollBounds->maximum)*.5f,1);
    return true;
}
void updateDogCorpseBounds(DogInstance& dog, const AnimatedModel& asset) {
    if (dog.ragdollBones.size() != asset.skeleton.size()) throw std::runtime_error("Dog corpse pose does not match rig");
    VisibilityBounds bounds{glm::vec3(std::numeric_limits<float>::max()),glm::vec3(std::numeric_limits<float>::lowest())};
    for (std::size_t p = 0; p < asset.model.primitives.size(); ++p) {
        const auto& primitive = asset.model.primitives[p];
        const auto& skin = asset.animation[p].skinning;
        for (std::size_t v = 0; v < primitive.vertices.size(); ++v) {
            glm::vec4 point(primitive.vertices[v].position,1);
            if (!skin.empty()) {
                glm::mat4 palette(0);
                for (std::size_t i = 0; i < 8; ++i) if (skin[v].weights[i] > 0)
                    palette += dog.ragdollBones[skin[v].joints[i]]*skin[v].weights[i];
                point = palette*point;
            }
            const auto world = glm::vec3(dog.transform*point);
            bounds.minimum = glm::min(bounds.minimum,world); bounds.maximum = glm::max(bounds.maximum,world);
        }
    }
    dog.ragdollBounds = bounds;
}
} // namespace viewer
