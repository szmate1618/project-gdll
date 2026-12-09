#include "binding_placement.hpp"
#include "box_layer.hpp"
#include "camera.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "ground_items.hpp"
#include "inventory/item_config.hpp"
#include "physics_grab.hpp"
#include "physics_world.hpp"
#include "player_interaction.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const std::string& message) { if (!value) throw std::runtime_error(message); }
const std::filesystem::path root(VIEWER_ITEM_ROOT);
b3BodyId bodyOf(const std::shared_ptr<viewer::PhysicsWorld>& world,const viewer::PhysicsProp& prop) {
    struct Query { const viewer::PhysicsProp& prop; std::shared_ptr<viewer::PhysicsWorld> world; b3BodyId body{}; } query{prop,world,{}};
    const auto center=prop.center();
    b3World_OverlapAABB(world->id(),{{center.x-1,center.y-1,center.z-1},{center.x+1,center.y+1,center.z+1}},
        b3DefaultQueryFilter(),[](b3ShapeId shape,void* context) {
            auto& query=*static_cast<Query*>(context);
            const auto body=b3Shape_GetBody(shape);
            if (viewer::PhysicsProp(query.world,body)==query.prop) { query.body=body; return false; }
            return true;
        },&query);
    require(b3Body_IsValid(query.body),"Could not resolve binding fixture body");
    return query.body;
}
struct Fixture {
    std::shared_ptr<viewer::PhysicsWorld> world=std::make_shared<viewer::PhysicsWorld>(root/"storage");
    viewer::BoxLayer boxes{world};
    viewer::GroundItems items{world};
    viewer::Camera camera;
    Fixture() { camera.setPosition({0,1,.7f}); camera.setOrientation(-90,0); }
    viewer::PhysicsProp tool(const char* name="duct_tape") {
        const auto item=viewer::loadItem(root/"storage/items",name);
        const int quantity=item.inventory().quantityUnit=="m" ? 1000 : item.inventory().stackable ? 1 : 0;
        const auto prop=*items.prop(items.add(item,quantity,{}, {0,1,0}));
        world->parkCraftingProp(bodyOf(world,prop));
        return prop;
    }
    std::size_t box(glm::vec3 center,glm::vec3 size=glm::vec3(.1f)) {
        viewer::BoxSpawnMotion motion; motion.mass=1; motion.friction=.7f;
        const auto index=boxes.addCompound(center,{{viewer::PropColliderShape::Box,{},size*.5f,0}},motion);
        b3Body_SetGravityScale(bodyOf(world,boxes.prop(index)),0);
        return index;
    }
    void step(int count=1) { for (int frame=0;frame<count;++frame) world->step(1.f/60); }
};
void pullsRespectContactsAndTieOnRelease() {
    Fixture f;
    const auto a=f.box({-.09f,1,0}), b=f.box({.09f,1,0});
    const auto tool=f.tool(); auto& binding=f.items.bindings();
    require(binding.isBinding(tool),"Inline bind tags must enable the tool");
    binding.update(tool,f.camera);
    require(!f.items.bindingLines().empty() && binding.jointCount()==0,
        "Dragging must show intersection lines and defer completed ties until release");
    f.step(90);
    const float distance=glm::distance(f.boxes.pose(a).center,f.boxes.pose(b).center);
    require(distance<.14f && distance>.095f,
        "Binding springs must tighten without overlap; reached separation "+std::to_string(distance));
    require(binding.finish(tool) && f.items.bindingLines().empty() && binding.jointCount()==5,
        "Release must replace temporary pulling forces with five persistent rope constraints and clear preview lines");
    const auto bodyA=bodyOf(f.world,f.boxes.prop(a));
    std::array<b3JointId,8> joints{};
    const int count=b3Body_GetJoints(bodyA,joints.data(),static_cast<int>(joints.size()));
    int ties=0,markers=0;
    for (int i=0;i<count;++i) {
        const auto joint=joints[static_cast<std::size_t>(i)];
        if (b3Joint_GetType(joint)==b3_weldJoint) { ++markers; continue; }
        require(b3Joint_GetType(joint)==b3_distanceJoint && b3Joint_GetCollideConnected(joint),
            "Completed ties must retain physical contacts between connected objects");
        ++ties;
    }
    require(ties==5 && markers==1,"Binding must retain five ties and attach a small visible marker to each item");
    f.boxes.applyImpulse(a,{-1,0,0},f.boxes.pose(a).center);
    f.boxes.applyImpulse(b,{1,0,0},f.boxes.pose(b).center);
    f.step(30);
    require(glm::distance(f.boxes.pose(a).center,f.boxes.pose(b).center)<distance+.025f,
        "Released tied objects must resist separation");
    f.items.erase(*f.items.idOf(tool));
    require(binding.jointCount()==5,"Storing/removing the binding tool must preserve completed ties");
    f.boxes.remove(b); f.step();
    require(binding.jointCount()==0,"Deleting a bound body must clean invalid tie handles");
    require(f.items.count()==1 && f.items.poses().front().entry.item.hasTag("binding_marker"),
        "Deleting a bound body must remove its marker and leave markers on surviving bodies");
}
void fixedGeometryBlocksPullsAndCancellationClears() {
    Fixture f;
    const auto left=f.box({-.1f,1,0}), right=f.box({.1f,1,0});
    const auto wall=f.box({0,1,0},{.04f,.24f,.12f});
    b3Body_SetType(bodyOf(f.world,f.boxes.prop(wall)),b3_staticBody);
    const auto tool=f.tool("wire_spool"); auto& binding=f.items.bindings();
    binding.update(tool,f.camera); f.step(60);
    require(f.boxes.pose(left).center.x<-.064f && f.boxes.pose(right).center.x>.064f,
        "A static obstacle must stop tightening without teleporting objects through it");
    binding.cancel(tool);
    require(binding.jointCount()==0 && f.items.bindingLines().empty() && b3World_GetCounters(f.world->id()).jointCount==0,
        "Cancelling must clear temporary pulls and lines without committing a tie");
    const auto plain=*f.items.prop(f.items.add(viewer::loadItem(root/"storage/items","broom"),0,{}, {0,1,0}));
    require(!binding.isBinding(plain),"Crafting without a bind tag must not activate binding");
}
void parkedTargetsAndSharedHand() {
    Fixture f;
    const auto a=f.box({-.09f,1,0}), b=f.box({.09f,1,0});
    const auto bodyA=bodyOf(f.world,f.boxes.prop(a)), bodyB=bodyOf(f.world,f.boxes.prop(b));
    b3Body_SetGravityScale(bodyA,1); b3Body_SetGravityScale(bodyB,1);
    f.world->parkCraftingProp(bodyA); f.world->parkCraftingProp(bodyB);
    const auto tool=f.tool();
    viewer::PlayerInteraction hand;
    viewer::CollisionWorld collision(viewer::Model{});
    viewer::DoorLayer doors({},f.world);
    hand.setCraftingMode(true,&f.items);
    require(hand.grip(f.camera,f.boxes,tool),"Could not begin shared binding grip");
    hand.update(f.camera,1.f/60,doors,f.boxes,collision,1);
    f.step(30);
    require(!f.items.bindingLines().empty() && !f.world->isCraftingHeld(bodyA) &&
            std::abs(f.boxes.pose(a).center.y-1)<.005f,
        "Suspended targets must regain collision response during tightening without falling");
    hand.endCraftingDrag(f.camera);
    require(f.items.bindings().jointCount()==5 && f.world->isCraftingHeld(bodyA) && f.world->isCraftingHeld(bodyB),
        "A shared hand release must commit the tie and preserve existing suspended placement");
    hand.cancel();
    {
        viewer::PhysicsGrab ordinary(f.boxes.prop(a),{},180);
        require(!f.world->isCraftingHeld(bodyA) && !f.world->isCraftingHeld(bodyB),
            "An ordinary regrab must release suspended poses throughout the tied bundle");
    }
}
void regrabDuringPullPreservesGravity() {
    Fixture f;
    const auto a=f.box({-.09f,1,0}); f.box({.09f,1,0});
    const auto body=bodyOf(f.world,f.boxes.prop(a));
    b3Body_SetGravityScale(body,1); f.world->parkCraftingProp(body);
    const auto tool=f.tool(); auto& binding=f.items.bindings();
    binding.update(tool,f.camera);
    require(b3Body_GetGravityScale(body)==0 && b3Body_GetType(body)==b3_dynamicBody,
        "The live preview must temporarily suspend gravity while allowing contacts");
    {
        viewer::PhysicsGrab grab(f.boxes.prop(a),{},180);
        grab.setCraftingMode(true);
        binding.update(tool,f.camera);
    }
    require(b3Body_GetType(body)==b3_dynamicBody && b3Body_GetGravityScale(body)==1,
        "A hand acquired during binding must restore the original gravity on drop");
}
void separatePlanesBindTheirOwnTargets() {
    Fixture f;
    f.box({0,1,.02f},{.06f,.06f,.004f});
    f.box({-.07f,1,-.02f},{.06f,.06f,.004f});
    f.box({.07f,1,-.02f},{.06f,.06f,.004f});
    const auto tool=f.tool(); auto& binding=f.items.bindings();
    binding.update(tool,f.camera);
    require(binding.finish(tool) && binding.jointCount()==1,
        "Targets sharing the fifth plane must bind even when the first target intersects only the first plane");
}
void singleRagMarkerFollowsItsTarget() {
    Fixture f;
    const auto parent=f.box({0,1,0});
    const auto parentBody=bodyOf(f.world,f.boxes.prop(parent));
    const auto tool=f.tool("rag"); auto& binding=f.items.bindings();
    binding.update(tool,f.camera);
    require(binding.finish(tool) && binding.jointCount()==0,
        "A rag must bind to one item without requiring a second target");
    std::optional<viewer::GroundItemPose> marker;
    for (const auto& pose:f.items.poses()) if (pose.entry.item.hasTag("binding_marker")) marker=pose;
    require(marker && marker->entry.item.inventory().model.parts.size()==1 &&
        marker->entry.item.hasTag("rag") && !binding.isBinding(*f.items.prop(marker->entry.id)),
        "The visible binding must retain rag identity without becoming another binding tool");
    const auto& part=marker->entry.item.inventory().model.parts.front();
    require(std::find(part.tags.begin(),part.tags.end(),"absorbent")!=part.tags.end() &&
        std::find(part.tags.begin(),part.tags.end(),"rag")!=part.tags.end() &&
        std::abs(part.size.x-.045f)<1e-6f && std::abs(part.size.y-.012f)<1e-6f,
        "The attached box must remain a small absorbent rag part");
    const auto markerBody=bodyOf(f.world,*f.items.prop(marker->entry.id));
    const auto local=b3Body_GetLocalPoint(parentBody,{marker->body.center.x,marker->body.center.y,marker->body.center.z});
    const auto q=glm::angleAxis(.45f,glm::vec3(0,1,0));
    b3Body_SetTransform(parentBody,{.2f,1.1f,0},{{q.x,q.y,q.z},q.w});
    f.step(30);
    const auto expected=b3Body_GetWorldPoint(parentBody,local);
    const auto actual=b3Body_GetPosition(markerBody);
    require(glm::distance(glm::vec3(expected.x,expected.y,expected.z),glm::vec3(actual.x,actual.y,actual.z))<.005f,
        "A binding marker must remain attached when its target moves and rotates");
    f.boxes.remove(parent); f.step();
    require(!f.items.prop(marker->entry.id),"Removing a single bound target must remove its attached marker");
}
void rotatedAssemblyPreservesBindingFrames() {
    Fixture f;
    const glm::vec3 origin(3,2,-4);
    const auto initial=glm::angleAxis(.63f,glm::normalize(glm::vec3(1,2,-1)));
    const auto a=f.box(origin+glm::vec3(-.07f,0,0));
    const auto b=f.box(origin+glm::vec3(.07f,0,0));
    const auto bodyA=bodyOf(f.world,f.boxes.prop(a)), bodyB=bodyOf(f.world,f.boxes.prop(b));
    const auto setRotation=[](b3BodyId body,glm::quat q) {
        b3Body_SetTransform(body,b3Body_GetPosition(body),{{q.x,q.y,q.z},q.w});
    };
    setRotation(bodyA,initial);
    setRotation(bodyB,glm::angleAxis(-.48f,glm::normalize(glm::vec3(2,-1,3))));
    const auto tool=f.tool();
    b3Body_SetTransform(bodyOf(f.world,tool),{origin.x,origin.y,origin.z},b3Quat_identity);
    f.camera.setPosition(origin+glm::vec3(0,0,.7f));
    auto& binding=f.items.bindings();
    binding.update(tool,f.camera);
    require(binding.finish(tool) && binding.jointCount()==5,
        "Rotated assembly fixture must bind both translated, independently rotated parts");

    // Capture the actual attachment geometry in the initial root frame. This
    // includes both visible markers, not just the two large bound bodies.
    struct BodyFrame { b3BodyId body; b3Vec3 origin, x, y; };
    std::vector<BodyFrame> bodies;
    const auto capture=[&](b3BodyId body) {
        bodies.push_back({body,b3Body_GetLocalPoint(bodyA,b3Body_GetPosition(body)),
            b3Body_GetLocalVector(bodyA,b3Body_GetWorldVector(body,{1,0,0})),
            b3Body_GetLocalVector(bodyA,b3Body_GetWorldVector(body,{0,1,0}))});
    };
    capture(bodyA); capture(bodyB);
    for (const auto& pose:f.items.poses()) if (pose.entry.item.hasTag("binding_marker"))
        capture(bodyOf(f.world,*f.items.prop(pose.entry.id)));
    require(bodies.size()==4,"Each bound part must have its own visible marker");
    struct Anchor { b3JointId joint; b3Vec3 a,b; };
    std::vector<Anchor> anchors;
    for (const auto& body:bodies) {
        std::vector<b3JointId> joints(static_cast<std::size_t>(b3Body_GetJointCount(body.body)));
        b3Body_GetJoints(body.body,joints.data(),static_cast<int>(joints.size()));
        for (const auto joint:joints) {
            if (std::any_of(anchors.begin(),anchors.end(),[&](const Anchor& value) { return B3_ID_EQUALS(value.joint,joint); })) continue;
            anchors.push_back({joint,
                b3Body_GetLocalPoint(bodyA,b3Body_GetWorldPoint(b3Joint_GetBodyA(joint),b3Joint_GetLocalFrameA(joint).p)),
                b3Body_GetLocalPoint(bodyA,b3Body_GetWorldPoint(b3Joint_GetBodyB(joint),b3Joint_GetLocalFrameB(joint).p))});
        }
    }
    require(anchors.size()==7,"The fixture must retain five ties and two marker welds");
    const auto point=[](b3Vec3 value) { return glm::vec3(value.x,value.y,value.z); };
    const glm::vec3 localGrip(.02f,-.03f,.01f);
    viewer::PhysicsGrab grab(f.boxes.prop(a),localGrip,180);
    grab.setCraftingMode(true);
    for (const auto desired : {glm::angleAxis(.91f,glm::normalize(glm::vec3(-2,1,3))),
            glm::angleAxis(-1.17f,glm::normalize(glm::vec3(3,2,1)))}) {
        const glm::vec3 target(-2,3,5);
        grab.setRotationTarget(desired); grab.setTarget(target); f.step(5);
        const auto expected=[&](b3Vec3 local) { return target+desired*(point(local)-localGrip); };
        require(glm::distance(f.boxes.prop(a).pointState(localGrip).point,target)<2e-5f,
            "Rotating a binding assembly must keep the off-centre grab point at the requested world target");
        for (const auto& body:bodies) {
            require(glm::distance(point(b3Body_GetPosition(body.body)),expected(body.origin))<2e-5f &&
                glm::distance(point(b3Body_GetWorldVector(body.body,{1,0,0})),desired*point(body.x))<2e-5f &&
                glm::distance(point(b3Body_GetWorldVector(body.body,{0,1,0})),desired*point(body.y))<2e-5f,
                "Both bound parts and their markers must preserve their complete relative frames through successive rotations");
        }
        for (const auto& anchor:anchors) {
            require(glm::distance(point(b3Body_GetWorldPoint(b3Joint_GetBodyA(anchor.joint),b3Joint_GetLocalFrameA(anchor.joint).p)),expected(anchor.a))<2e-5f &&
                glm::distance(point(b3Body_GetWorldPoint(b3Joint_GetBodyB(anchor.joint),b3Joint_GetLocalFrameB(anchor.joint).p)),expected(anchor.b))<2e-5f,
                "Binding anchors must follow the same assembly transform without a second local/world conversion");
        }
    }
}
void ownedBindingControllerReleasesMarkersBeforeItemStorage() {
    const auto world=std::make_shared<viewer::PhysicsWorld>(root/"storage");
    const auto baseline=b3World_GetCounters(world->id()).bodyCount;
    {
        viewer::BoxLayer boxes(world);
        const auto parent=boxes.add({0,1,0},glm::vec3(.1f));
        {
            viewer::GroundItems items(world);
            const auto toolId=items.add(viewer::loadItem(root/"storage/items","rag"),1,{}, {0,1,0});
            // Keep a real aperture-map entry alive as well: marker removal
            // accesses this storage during the owner's controller teardown.
            items.add(viewer::loadItem(root/"storage/items","gasoline_can"),0,{}, {3,1,0});
            const auto tool=*items.prop(toolId);
            viewer::Camera camera; camera.setPosition({0,1,.7f}); camera.setOrientation(-90,0);
            auto& owned=items.bindings();
            owned.update(tool,camera);
            require(owned.finish(tool) && items.count()==3,
                "The owned-controller fixture must retain its applied rag marker until owner destruction");
            require(b3World_GetCounters(world->id()).bodyCount==baseline+4,
                "The fixture must contain the external parent, rag, can and attached marker");
        }
        require(boxes.prop(parent).valid() && b3World_GetCounters(world->id()).bodyCount==baseline+1 &&
                b3World_GetCounters(world->id()).jointCount==0,
            "Destroying GroundItems must remove its markers and joints while leaving the borrowed parent alive");
        world->step(viewer::PhysicsWorld::fixedStepSeconds);
    }
    require(b3World_GetCounters(world->id()).bodyCount==baseline,
        "Destroying item and external prop owners must return the shared world to its original body count");
    world->step(viewer::PhysicsWorld::fixedStepSeconds);
    require(b3World_GetCounters(world->id()).bodyCount==baseline,
        "Stepping a retained world must not invoke callbacks or recreate bodies from destroyed binding owners");
}
}
int main() {
    try {
        pullsRespectContactsAndTieOnRelease();
        fixedGeometryBlocksPullsAndCancellationClears();
        parkedTargetsAndSharedHand();
        regrabDuringPullPreservesGravity();
        separatePlanesBindTheirOwnTargets();
        singleRagMarkerFollowsItsTarget();
        rotatedAssemblyPreservesBindingFrames();
        ownedBindingControllerReleasesMarkersBeforeItemStorage();
        std::cout<<"Binding placement checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
