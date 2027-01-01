#include "operator_bodies.hpp"
#include "player_fall_pose.hpp"
#include "floorplan_layer.hpp"
#include <box3d/box3d.h>
#include <algorithm>

namespace multiplayer {
void OperatorBodies::add(const std::shared_ptr<viewer::PhysicsWorld>& world,const OperatorBody& initial,glm::vec3 velocity) {
    auto& body=bodies_.emplace_back(Body{0,initial,{}});
    body.bind.appearanceId=initial.appearance ? nextAppearance_++ : 0;
    spawn(world,body,velocity);
}
void OperatorBodies::spawn(const std::shared_ptr<viewer::PhysicsWorld>& world,Body& body,glm::vec3 velocity) {
    auto& bind=body.bind;
    if (!rigs_) rigs_=std::make_unique<viewer::ZombieRagdollWorld>(world);
    if (glm::length(velocity)>20) velocity=glm::normalize(velocity)*20.f;
    OperatorBody reference;
    reference.parts.fill(glm::mat4(1));
    const auto current=viewer::playerSkeleton(bind.parts);
    const auto feet=glm::vec3(current.bones[0][3])-glm::vec3(0,.89f,0);
    // The player rig permits seated hip flexion and uses the real scene
    // floor, even when the pelvis is close to the ground or upside down.
    const auto id=rigs_->create(feet,0,{},viewer::playerSkeleton(reference.parts),current,true);
    body.handle=id;
    body.building.clear();
    const auto inverse=rigs_->inverseRestBodyTransforms(id);
    for (std::size_t i=0;i<bind.parts.size();++i) {
        bind.parts[i]=inverse[i]*bind.parts[i];
        rigs_->addLinearVelocity(id,static_cast<viewer::RagdollPart>(i),velocity);
    }
}
void OperatorBodies::clear() {
    // Never recycle a bulk transfer ID while clients may have older snapshots.
    bodies_.clear();
    rigs_.reset();
}
void OperatorBodies::restore(const std::shared_ptr<viewer::PhysicsWorld>& world,const std::vector<OperatorBody>& bodies,
                             const viewer::FloorplanLayer& floors) {
    clear();
    for (const auto& saved:bodies) {
        const auto pelvis=glm::vec3(viewer::playerSkeleton(saved.parts).bones[0][3]);
        if (const auto building=floors.unloadedInterior(pelvis)) {
            auto& body=bodies_.emplace_back(Body{0,saved,*building});
            body.bind.appearanceId=saved.appearance ? nextAppearance_++ : 0;
        } else add(world,saved,{});
    }
}
bool OperatorBodies::release(const viewer::HouseFloorplan& plan) {
    std::vector<Body*> inside;
    for (auto& body:bodies_) {
        if (!body.building.empty()) continue;
        const auto points=rigs_->bodyPositions(body.handle);
        if (std::none_of(points.begin(),points.end(),[&](auto p){return plan.containsInterior(p);})) continue;
        if (!plan.containsInterior(rigs_->pelvisPosition(body.handle)) || !rigs_->sleeping(body.handle)) return false;
        // An intact operator rig is a tree. Extra joints belong to live interactions.
        std::size_t joints=0;
        for (std::size_t i=0;i<points.size();++i)
            joints+=b3Body_GetJointCount(rigs_->bodyId(body.handle,static_cast<viewer::RagdollPart>(i)));
        if (joints!=2*(points.size()-1)) return false;
        inside.push_back(&body);
    }
    for (auto* body:inside) {
        body->bind=pose(*body);
        body->building=plan.name;
        rigs_->destroy(body->handle);
    }
    return true;
}
void OperatorBodies::activate(const std::shared_ptr<viewer::PhysicsWorld>& world,const viewer::FloorplanLayer& floors) {
    for (auto& body:bodies_)
        if (!body.building.empty() && !floors.unloaded(body.building)) spawn(world,body,{});
}
void OperatorBodies::prepare(viewer::PhysicsScene& scene) {
    for (const auto& body:bodies_) if (body.building.empty()) rigs_->prepareScenePhysics(body.handle,scene);
}
OperatorBody OperatorBodies::pose(const Body& body) const {
    if (!body.building.empty()) return body.bind;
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
        if (!bodies_[i].building.empty()) continue;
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
