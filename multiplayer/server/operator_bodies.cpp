#include "operator_bodies.hpp"
#include "player_fall_pose.hpp"
#include <algorithm>

namespace multiplayer {
void OperatorBodies::add(const std::shared_ptr<viewer::PhysicsWorld>& world,const OperatorBody& initial,glm::vec3 velocity) {
    if (!rigs_) rigs_=std::make_unique<viewer::ZombieRagdollWorld>(world);
    if (glm::length(velocity)>20) velocity=glm::normalize(velocity)*20.f;
    OperatorBody reference;
    reference.parts.fill(glm::mat4(1));
    const auto current=viewer::playerSkeleton(initial.parts);
    const auto feet=glm::vec3(current.bones[0][3])-glm::vec3(0,.89f,0);
    // The player rig permits seated hip flexion and uses the real scene
    // floor, even when the pelvis is close to the ground or upside down.
    const auto id=rigs_->create(feet,0,{},viewer::playerSkeleton(reference.parts),current,true);
    auto& bind=bodies_.emplace_back(Body{id,initial}).bind;
    bind.appearanceId=bind.appearance ? nextAppearance_++ : 0;
    const auto inverse=rigs_->inverseRestBodyTransforms(id);
    for (std::size_t i=0;i<bind.parts.size();++i) {
        bind.parts[i]=inverse[i]*initial.parts[i];
        rigs_->addLinearVelocity(id,static_cast<viewer::RagdollPart>(i),velocity);
    }
}
void OperatorBodies::clear() {
    // Never recycle a bulk transfer ID while clients may have older snapshots.
    bodies_.clear();
    rigs_.reset();
}
void OperatorBodies::restore(const std::shared_ptr<viewer::PhysicsWorld>& world,const std::vector<OperatorBody>& bodies) {
    clear();
    for (const auto& saved:bodies) add(world,saved,{});
}
void OperatorBodies::prepare(viewer::PhysicsScene& scene) {
    for (const auto& body:bodies_) rigs_->prepareScenePhysics(body.handle,scene);
}
OperatorBody OperatorBodies::pose(const Body& body) const {
    OperatorBody result{rigs_->bodyTransforms(body.handle),body.bind.appearanceId,body.bind.appearance};
    for (std::size_t i=0;i<result.parts.size();++i) result.parts[i]*=body.bind.parts[i];
    return result;
}
std::vector<OperatorBody> OperatorBodies::capture() const {
    std::vector<OperatorBody> result;
    for (const auto& body:bodies_) result.push_back(pose(body));
    return result;
}
std::vector<OperatorBody> OperatorBodies::nearby(glm::vec3 feet) const {
    std::vector<std::pair<float,std::size_t>> visible;
    for (std::size_t i=0;i<bodies_.size();++i) {
        const auto center=glm::vec3(rigs_->rootTransform(bodies_[i].handle)[3]);
        const float distance=glm::distance(center,feet);
        if (distance<100) visible.emplace_back(distance,i);
    }
    std::sort(visible.begin(),visible.end());
    std::vector<OperatorBody> result;
    for (const auto& entry:visible) {
        if (result.size()==maxNearbyBodies) break;
        result.push_back(pose(bodies_[entry.second]));
    }
    return result;
}
} // namespace multiplayer
