#include "server/wound_replication.hpp"
#include "wound_codec.hpp"
#include "zombie_cavity_physics.hpp"
#include "physics_world.hpp"
#include "physics_prop.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
using Pose=viewer::ZombieContentPose;
using Contents=std::vector<Pose>;
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class F> void rejects(F run) {
    try { run(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Invalid wound contents accepted");
}
Snapshot roundTrip(const Snapshot& snapshot) {
    const auto bytes=encode(snapshot);
    return std::get<Snapshot>(decode(bytes.data(),bytes.size()));
}
Snapshot offer(WoundReplication& peer,std::uint64_t tick,const Contents& poses,std::size_t budget=16384) {
    Snapshot out; out.tick=tick;
    peer.append(poses,budget,out);
    return out;
}
Contents sample() {
    Pose piece{Pose::key(maxZombies-1,2),{3150.1f,2,-1400.3f},glm::angleAxis(1.7f,glm::normalize(glm::vec3(1,-2,3)))};
    Pose brain{Pose::key(maxZombies-1,Pose::brainSlot),{1,2,3},{0,-1,0,0}};
    Pose rope{Pose::key(maxZombies-1,Pose::ropeSlot)};
    for (std::size_t i=0;i<rope.points.size();++i)
        rope.points[i]=piece.center+float(i)*glm::vec3(-.0873f,.0115f,.0181f);
    return {piece,brain,rope};
}
void codec() {
    Snapshot snapshot;
    const auto base=encode(snapshot).size();
    snapshot.woundContents=sample();
    auto& poses=snapshot.woundContents;
    require(encode(snapshot).size()==base+2*20+36,"Piece, brain or rope exceeded its byte budget");
    const auto copy=roundTrip(snapshot).woundContents;
    require(copy.size()==3 && copy[1].brain() && copy[2].rope(),"Lost content type");
    for (int i=0;i<2;++i) {
        require(copy[i].id==poses[i].id && copy[i].center==poses[i].center &&
                std::abs(glm::dot(copy[i].rotation,poses[i].rotation))>.999995f,
                "Rigid content lost position, orientation or stable identity");
        for (int axis=0;axis<3;++axis)
            require(glm::length(copy[i].pieceTransform()[axis]-poses[i].pieceTransform()[axis])<.0007f,
                    "Replicated content changed shape");
    }
    for (std::size_t i=0;i<copy[2].points.size();++i)
        require(glm::distance(copy[2].points[i],poses[2].points[i])<.0011f,"Rope lost millimetre precision");
    poses.back().points.back().x-=1;
    require(woundPoseBytes(poses.back())==76 && encode(snapshot).size()==base+40+76 &&
            roundTrip(snapshot).woundContents.back()==poses.back(),"Overstretched rope wrapped its offsets");
    snapshot.removedWoundContents.push_back(Pose::key(10,0));
    require(encode(snapshot).size()==base+40+76+4,"Removal should cost only its key");
    snapshot.removedWoundContents.push_back(poses[0].id);
    rejects([&] { encode(snapshot); });
    snapshot.removedWoundContents.clear();
    poses[0].id=Pose::key(maxZombies,0);
    rejects([&] { encode(snapshot); });
    rejects([] { unpackRopeOffset(1u<<30); });
    rejects([] { unpackWoundRotation(0); });
}
void independentReceipts() {
    WoundReplication peer,late;
    auto poses=sample();
    require(offer(peer,0,poses).woundContents==poses,"Missing initial contents");
    peer.acknowledge(0);
    const auto first=offer(peer,3,poses);
    require(first.woundContents==poses && offer(peer,6,poses).woundContents==poses,
            "Unacknowledged initial poses must retry");
    peer.acknowledge(3);
    require(offer(peer,9,poses).woundContents.empty() && offer(late,9,poses).woundContents==poses,
            "Receipt did not silence settled parts or incorrectly silenced a late join");
    poses[2].points[3].y+=.02f;
    require(offer(peer,12,poses).woundContents==Contents{poses[2]},"Moving one joint resent other parts");
    poses[2]=first.woundContents[2];
    offer(peer,15,poses);
    peer.acknowledge(12);
    require(offer(peer,18,poses).woundContents==Contents{poses[2]},
            "Receipt for an older pose swallowed a return to the original position");
    peer.acknowledge(18);
    poses[1].center.x+=1;
    require(offer(peer,21,poses).woundContents==Contents{poses[1]},"A moving brain resent torso parts");
    peer.acknowledge(21);
    const auto acquired=poses[0].id;
    poses.erase(poses.begin());
    const auto pickup=offer(peer,24,poses);
    require(pickup.woundContents.empty() && pickup.removedWoundContents==std::vector<std::uint32_t>{acquired} &&
            roundTrip(offer(peer,27,poses)).removedWoundContents==pickup.removedWoundContents,
            "Lost pickup must retry without disturbing the rope or brain");
    peer.acknowledge(27);
    require(offer(peer,30,poses).removedWoundContents.empty(),"Confirmed pickup repeated");
    require(offer(peer,33,{}).removedWoundContents.size()==2,"Leaving interest retained contents");
    offer(peer,36,poses);
    peer.acknowledge(33);
    require(offer(peer,39,poses).woundContents==poses,"Stale removal acknowledgement hid re-entry");
}
void budgetAndLoss() {
    WoundReplication peer;
    const auto poses=sample();
    require(offer(peer,3,poses,20).woundContents==Contents{poses[0]},"Incorrect partial snapshot");
    require(offer(peer,6,poses,20).woundContents==Contents{poses[1]},"Budget starved later ID");
    peer.acknowledge(6);
    require(offer(peer,9,poses,35).woundContents==Contents{poses[0]},"Lost pose or split a rope");
    peer.acknowledge(9);
    require(offer(peer,12,poses,36).woundContents==Contents{poses[2]},"Deferred rope lost");
    require(offer(peer,15,poses,0).woundContents.empty(),"Exceeded empty budget");
    peer.acknowledge(15);
    require(offer(peer,18,poses).woundContents==Contents{poses[2]},"Omitted pose was confirmed");
    peer.acknowledge(18);
    auto changed=poses;
    changed[0].center.z-=1;
    offer(peer,18,changed);
    peer.acknowledge(18);
    require(offer(peer,21,changed).woundContents==Contents{changed[0]},"Same-tick replacement lost");
}
void physicalSleepAndWake() {
    auto world=std::make_shared<viewer::PhysicsWorld>();
    auto body=b3DefaultBodyDef(); body.position={0,-.1f,0};
    const auto floor=b3CreateBody(world->id(),&body);
    auto shape=b3DefaultShapeDef(); shape.filter.categoryBits=viewer::ordinaryBodyCategory;
    auto hull=b3MakeBoxHull(5,.1f,5);
    b3CreateHullShape(floor,&shape,&hull.base);
    viewer::ZombieCavityPhysics cavities(world);
    viewer::ZombieWound wound; wound.revision=1;
    viewer::ZombieWoundGeometry region;
    cavities.wound(1,{},region,wound,glm::translate(glm::mat4(1),{0,1,0}),{});
    region.region=viewer::ZombieWoundRegion::head;
    cavities.wound(1,{},region,wound,glm::translate(glm::mat4(1),{2,1,0}),{});
    const auto brain=viewer::raycastPhysicsProp(world,{2,1,1},{0,0,-1},2);
    const auto rope=viewer::raycastPhysicsProp(world,{0,.84f,1},{0,0,-1},2);
    require(brain && rope,"Missing physical brain or rope");
    WoundReplication peer;
    int still=0;
    for (int tick=1;tick<=480;++tick) {
        world->step(1.f/60);
        if (tick%3) continue;
        const auto snapshot=offer(peer,tick,cavities.contents());
        peer.acknowledge(tick);
        still=snapshot.woundContents.empty() ? still+1 : 0;
    }
    require(!brain->prop.awake() && !rope->prop.awake() && still>=20,
            "Grounded contents did not sleep and stop transmitting for a full second");
    brain->prop.applyImpulse({.2f,.3f,0},brain->prop.center());
    world->step(1.f/60);
    const auto wake=offer(peer,483,cavities.contents());
    require(wake.woundContents.size()==1 && wake.woundContents.front().brain(),
            "Waking a distant brain should update only that brain");
    rope->prop.applyImpulse({0,.1f,0},rope->prop.center());
    world->step(1.f/60);
    const auto moved=offer(peer,486,cavities.contents());
    require(std::any_of(moved.woundContents.begin(),moved.woundContents.end(),[](const auto& p){return p.rope();}),
            "Waking one segment must update the entire rope");
    cavities.remove(1);
    require(!rope->prop.valid() && b3World_GetCounters(world->id()).jointCount==0 &&
            offer(peer,489,{}).removedWoundContents.size()==8,"Retiring owner left stale physics or content IDs");
}
}
int main() {
    try {
        codec(); independentReceipts(); budgetAndLoss(); physicalSleepAndWake();
        std::cout<<"Wound contents codec, receipts, budgets, sleep and wake passed\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
