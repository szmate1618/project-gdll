#include "box_layer.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "door_layer.hpp"
#include "interior_fixture.hpp"
#include "window_fixture.hpp"
#include "window_layer.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using interior_fixture::quad;
using glm::vec3;
constexpr FPSInput jump{1,0,-90,false,true};
constexpr FPSInput walk{1,0,-90};
constexpr float tick = 1.f/120;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
Model ground() {
    Model model;
    model.materials.emplace_back();
    quad(model,{-8,0,-8},{-8,0,8},{8,0,8},{8,0,-8},"terrain");
    interior_fixture::bounds(model);
    return model;
}
FPSController start(const CollisionWorld& scene, vec3 feet = {0,.002f,.6f}) {
    FPSController player;
    player.teleport(feet);
    player.update(.05f,{},scene);
    require(player.grounded(),"Missing fixture support");
    return player;
}
void completeTraversal(FPSController& player, const CollisionWorld& scene, FPSInput input = {}) {
    FPSController replay;
    replay.restoreMovement(player.movementState());
    for (int i=0; i<360 && player.movementState().vault; ++i) {
        player.update(tick,input,scene);
        replay.update(tick,input,scene);
        require(glm::distance(player.feet(),replay.feet()) < .0001f,"Traversal diverged after replay");
        const auto box = player.collisionBox();
        const auto hits = box ? scene.contacts(*box,0,ContactPolicy::player) :
            scene.contacts(player.feet(),player.bodyRadius(),player.bodyHeight(),0,0,ContactPolicy::player);
        for (const auto& hit : hits) require(hit.depth < .0002f,"Body entered obstacle");
    }
    require(!player.movementState().vault,"Traversal did not finish");
}
void finish(FPSController& player, const CollisionWorld& scene, FPSInput input = {}) {
    completeTraversal(player,scene,input);
    require(player.grounded(),"Traversal did not land");
}
void timing() {
    auto platform = ground();
    quad(platform,{-3,1,0},{-3,1,4},{3,1,4},{3,1,0},"floor");
    CollisionWorld world(platform);
    auto player = start(world,{0,1.002f,.6f});
    for (int i=0; i<90 && player.grounded(); ++i) player.update(tick,walk,world);
    require(!player.grounded(),"Did not leave platform");
    const auto departure = player.movementState();
    player.update(.075f,walk,world);
    player.update(tick,jump,world);
    require(player.verticalVelocity() > 3,"Lost late jump");
    player.update(.033f,walk,world);
    const auto before = player.verticalVelocity();
    player.update(tick,jump,world);
    require(player.verticalVelocity() < before,"Late jump permitted a double jump");
    player.update(tick,walk,world);
    auto prone = jump;
    prone.toggleProne = true;
    const auto rising = player.verticalVelocity();
    player.update(tick,prone,world);
    require(player.verticalVelocity() < rising,"Queuing prone allowed a second air jump");
    player.restoreMovement(departure);
    player.update(.16f,walk,world);
    player.update(tick,jump,world);
    require(player.verticalVelocity() < 0,"Expired grace permitted an air jump");
    for (int i=0; i<90 && player.feet().y>.22f; ++i) player.update(tick,walk,world);
    player.update(tick,jump,world);
    FPSController restored;
    restored.restoreMovement(player.movementState());
    for (auto* p : {&restored,&player}) {
        p->update(.11f,walk,world);
        require(p->verticalVelocity()>2 && p->feet().y>.03f,"Buffered landing jump lost");
    }
    require(restored.feet()==player.feet(),"Jump timing lost on correction");
}

void cornerAndJump() {
    auto model = ground();
    quad(model,{-4,0,0},{0,0,0},{0,1.3f,0},{-4,1.3f,0},"fences_wood");
    quad(model,{0,0,0},{0,0,4},{0,1.3f,4},{0,1.3f,0},"fences_wood");
    CollisionWorld world(model);
    for (float distance : {.31f,.6f}) {
        auto player = start(world,{-distance,.002f,distance});
        player.update(tick,{1,0,-45,false,true},world);
        const auto path = player.movementState().vault;
        require(path && path->fence() && path->style()==PlayerVault::Style::straddle,"Missed inside corner");
        finish(player,world);
    }
    for (float distance : {1.4f,2.7f}) {
        auto player = start(world,{-2,.002f,5});
        FPSInput run{1,0,-90,true};
        for (int i=0; i<180 && player.feet().z>distance; ++i) player.update(tick,run,world);
        player.update(tick,{1,0,-90,true,true},world);
        require(!player.grounded() && !player.movementState().vault,"Expected free jump first");
        for (int i=0; i<90 && !player.movementState().vault; ++i) player.update(tick,run,world);
        const auto path = player.movementState().vault;
        require(path && path->caught && path->fence(),"Missed airborne fence");
        finish(player,world);
        require(player.feet().z<-.5f,"Air vault landed on near side");
    }
}
void panels() {
    for (float height : {.62f,.70f,.85f,1.45f,1.9f}) {
        auto model = ground();
        const char* name = height < 1 ? "guardrails_0_1" : height > 1.6f ? "fences_chain_link" : "fences_wood";
        quad(model,{-2,0,0},{2,0,0},{2,height+.12f,0},{-2,height-.12f,0},name);
        CollisionWorld world(model);
        auto player = start(world,{0,.002f,1.10f});
        auto input = jump;
        input.yawDegrees += 23;
        player.update(tick,input,world);
        const auto path = player.movementState().vault;
        require(path && path->fence() && std::abs(path->ledge.y-height)<.001f &&
            std::abs(path->landing.x)<.001f,"Could not align with sloped panel");
        require((path->style()==PlayerVault::Style::straddle) == (height>1),"Wrong fence technique");
        finish(player,world);
        require(player.feet().z<-.5f,"Panel crossing landed on approach side");
        player = start(world);
        input.yawDegrees += 5;
        player.update(tick,input,world);
        require(!player.movementState().vault,"Pulled player sideways from outside alignment cone");
        player = start(world,{1.9f,.002f,.6f});
        player.update(tick,jump,world);
        require(!player.movementState().vault,"Missing support at fence end");
    }
}

void catches() {
    auto model = ground();
    quad(model,{-1,0,0},{1,0,0},{1,2,0},{-1,2,0},"wall");
    quad(model,{-1,2,-2},{-1,2,0},{1,2,0},{1,2,-2},"roof");
    CollisionWorld world(model);
    for (float speed : {1.8f,-2.f}) {
        FPSController player;
        player.teleport({0,.6f,.46f});
        auto state = player.movementState();
        state.verticalVelocity = speed;
        player.restoreMovement(state);
        player.update(.6f,walk,world);
        const auto held = player.movementState();
        require(held.vault && held.vault->hanging() && held.vault->caught,"Missed in-flight catch");
        player.update(1.f,{0,1,-90},world);
        require(player.feet().x>.7f && player.feet().x<.8f && player.movementState().vault->hanging(),
            "Shimmy did not stop at the edge");
        player.update(tick,{-1,0,-90,false,true},world);
        require(!player.movementState().vault && player.verticalVelocity()>2 &&
            player.feet().z>held.feet.z,"Jump away failed");
        player.update(.1f,walk,world);
        require(!player.movementState().vault,"Re-grabbed immediately after leaving");
        player.restoreMovement(held);
        player.update(.2f,{0,-1,-90},world);
        player.update(tick,jump,world);
        finish(player,world);
        require(player.feet().x<-.17f && player.feet().y>1.99f,"Pull-up lost translated landing");

        auto hurt = held;
        hurt.injuryMovement.leftArm = .9f;
        player.restoreMovement(hurt);
        player.update(tick,{},world);
        hurt = player.movementState();
        require(hurt.vault && hurt.vault->hands == PlayerVault::Hands::right,"Lost healthy grip");
        hurt.injuryMovement.rightArm = .9f;
        player.restoreMovement(hurt);
        player.update(tick,{},world);
        require(!player.movementState().vault && player.verticalVelocity()<0,"Hung on two disabled arms");
    }
    FPSController player;
    player.teleport({0,.6f,.46f});
    player.update(.8f,{0,1,180},world);
    const auto path = player.movementState().vault;
    require(path && path->hanging() && path->hands==PlayerVault::Hands::right,"Side grab missed near hand");
    player = start(world);
    auto state = player.movementState();
    state.injuryMovement.rightArm = .9f;
    player.restoreMovement(state);
    auto input = jump;
    input.run = true;
    player.update(tick,input,world);
    require(player.movementState().vault && player.movementState().vault->hands == PlayerVault::Hands::left &&
            player.movementState().vault->effort > 0,"Injured arm accepted body weight");
    state.injuryMovement.leftArm = .9f;
    player.restoreMovement(state);
    player.update(tick,input,world);
    require(!player.movementState().vault,"Two unusable arms allowed a hanging grab");
}

void props() {
    auto model = ground();
    CollisionWorld world(model);
    BoxLayer boxes(std::make_shared<PhysicsWorld>());
    world.setBoxes(&boxes);
    boxes.add({0,.35f,-.4f},{1,.7f,.8f});
    const auto upper = boxes.add({0,.95f,-.4f},{1,.5f,.8f});
    auto player = start(world);
    player.update(.3f,jump,world);
    const auto path = player.movementState().vault;
    require(path && path->surface == PlayerVault::Surface::prop && path->climb,"Missing crate stack climb");
    const auto checkpoint = player.movementState();
    finish(player,world);
    require(std::abs(player.feet().y-1.2f)<.01f,"Missed stacked crate landing");
    player.restoreMovement(checkpoint);
    boxes.setPose(upper,{4,.25f,0},{1,0,0,0});
    player.update(tick,{},world);
    require(!player.movementState().vault,"Pulled up on a missing box");
    boxes.remove(upper);
    boxes.remove(0);
    BoxSpawnMotion motion;
    motion.mass = 4;
    boxes.add({0,.35f,-.4f},{1,.7f,.8f},motion);
    player = start(world);
    player.update(tick,jump,world);
    require(!player.movementState().vault,"Light prop held player weight");
    boxes.remove(0);
    motion.mass = 26;
    // A thin table top well above the knee-height approach ray.
    boxes.add({0,.765f,-.5f},{1,.04f,1},motion);
    player = start(world);
    player.update(.1f,jump,world);
    require(player.movementState().vault && player.movementState().vault->climb,"Missed a thin tabletop");
    finish(player,world);
    require(std::abs(player.feet().y-.785f)<.01f,"Missed tabletop landing");
}

void passages() {
    auto model = ground();
    quad(model,{-1,1.3f,-1},{1,1.3f,-1},{1,1.3f,0},{-1,1.3f,0},"beam");
    CollisionWorld beam(model);
    auto player = start(beam,{0,.002f,2});
    bool ducked = false;
    for (int i=0;i<270;++i) {
        player.update(tick,walk,beam);
        if (player.feet().z<0 && player.feet().z>-1) ducked |= player.bodyHeight()<1.30f;
    }
    require(ducked && player.feet().z<-1.5f && player.bodyHeight()>1.79f,"Duck or stand-up failed");
    for (float gap : {.52f,.42f}) {
        auto lane = ground();
        for (float x : {-.5f*gap,.5f*gap})
            quad(lane,{x,0,0},{x,0,-2},{x,2,-2},{x,2,0},"wall");
        CollisionWorld corridor(lane);
        player = start(corridor);
        bool squeezed = false, jumped = false;
        for (int i=0; i<280; ++i) {
            const bool takeoff = !jumped && squeezed && player.feet().z < -.7f;
            player.update(tick,takeoff ? jump : walk,corridor);
            if (takeoff) {
                jumped = true;
                require(player.verticalVelocity()>0 && player.bodyRadius()<.26f,
                    "Jump expanded shoulders into narrow walls");
            }
            squeezed |= player.movementState().traversal.sideways;
        }
        if (gap>.5f) require(jumped && player.feet().z<-2.4f && player.bodyRadius()==.30f,
            "Shoulders did not turn and return");
        else require(!squeezed && player.feet().z>0,"Squeezed through an impossible gap");
    }
}

void doors() {
    auto model = interior_fixture::town();
    auto physics = std::make_shared<PhysicsWorld>();
    DoorLayer doors(prepareDoorPanels(model),physics);
    CollisionWorld world(model,{},&doors);
    auto player = start(world,{0,.002f,3});
    for (bool run : {false,true}) {
        FPSInput input{1,0,90,run};
        for (int i=0; i<120; ++i) {
            player.update(tick,input,world);
            player.pushObstacles(tick,input,world,doors);
            physics->step(tick);
        }
        if (!run) require(doors.angle(0)==0 && player.feet().z<6,"Walking barged a closed door");
    }
    require(doors.angle(0)>.5f && player.feet().z>6,"Running failed to push an outward-swinging door");
}

void windows() {
    auto model = window_fixture::house(false);
    CollisionWorld world(model);
    world.enableWindows(model);
    auto& glass = *world.windows();
    glass.setObservers({{{2.6f,1.5f,7}}});
    const auto center = glass.leaf(4).center;
    for (int mode=0; mode<3; ++mode) {
        if (mode==1) glass.setAngle(4,90);
        if (mode==2) glass.apply({4,0,0,128,128});
        auto player = start(world,{center.x,.002f,center.z+.6f});
        auto input = jump;
        if (mode == 2) input.yawDegrees += 23;
        player.update(.1f,input,world);
        const auto path = player.movementState().vault;
        if (!mode) require(!path,"Intact window permitted passage");
        else {
            require(path && path->style()==PlayerVault::Style::window,"Open or broken window blocked passage");
            player.update(.9f,{},world);
            require(player.collisionBox().has_value(),"Window failed to tuck body");
            finish(player,world);
            require(player.feet().z < center.z-.9f,"Did not clear sill");
        }
    }
}

void windowDrops() {
    enum class Exit { drop, slope, edge, platform, wall };
    for (auto exit : {Exit::drop,Exit::slope,Exit::edge,Exit::platform,Exit::wall}) {
        auto model = window_fixture::house();
        quad(model,{1,3,4},{1,3,6},{4,3,6},{4,3,4},"floor");
        if (exit==Exit::slope)
            quad(model,{1.8f,3,6.4f},{1.8f,3,8},{3.4f,3.8f,8},{3.4f,3.8f,6.4f},"ramp");
        if (exit==Exit::edge)
            quad(model,{1,3.4f,6.4f},{1,3.4f,7.25f},{4,3.4f,7.25f},{4,3.4f,6.4f},"balcony");
        if (exit==Exit::platform)
            quad(model,{1,3.8f,6.4f},{1,3.8f,8},{4,3.8f,8},{4,3.8f,6.4f},"platform");
        if (exit==Exit::wall)
            quad(model,{1,3,6.1f},{4,3,6.1f},{4,6,6.1f},{1,6,6.1f},"wall");
        CollisionWorld world(model);
        world.enableWindows(model);
        auto& glass = *world.windows();
        const auto middle = glass.opening(6).center;
        glass.setObservers({{middle-vec3(0,0,.8f)}});
        glass.setAngle(6,90);
        glass.setAngle(7,90);
        auto player = start(world,{middle.x,3.002f,middle.z-.8f});
        player.update(tick,{1,0,90,false,true},world);
        const auto path = player.movementState().vault;
        if (exit==Exit::wall) {
            require(!path,"Started climbing into a wall just beyond an upstairs window");
            continue;
        }
        require(path && path->style()==PlayerVault::Style::window,"Required a level landing outside the window");
        completeTraversal(player,world);
        require(player.feet().z>middle.z+.9f,"Did not clear the sill");
        if (exit==Exit::platform) {
            require(player.grounded() && std::abs(player.feet().y-3.8f)<.01f,"Missed a platform just below the sill");
            continue;
        }
        require(!player.grounded(),"Expected to fall beyond the sill");
        const auto impact = player.update(1,{},world);
        require(player.grounded() && impact.speed>0,"Window exit bypassed ordinary falling");
        if (exit==Exit::drop)
            require(player.feet().y<.01f && impact.speed>=7,"Upstairs drop did not produce a damaging landing");
        else
            require(player.feet().y>3.39f && player.feet().y<3.5f,"Fell through the surface below the window");
    }
}

void blockedWindow(CollisionWorld& world) {
    const auto center = world.windows()->leaf(4,0).center;
    const vec3 outside{center.x,.002f,center.z+.6f};
    auto player = start(world,outside);
    player.update(.8f,jump,world);
    BoxLayer boxes(std::make_shared<PhysicsWorld>());
    world.setBoxes(&boxes);
    boxes.add({center.x,1.24f,center.z-.6f},{.2f,.4f,.1f});
    player.update(.8f,{},world);
    const auto stopped = player.movementState();
    const auto box = player.collisionBox();
    require(stopped.vault && box && world.contacts(*box,0,ContactPolicy::player).empty() &&
            glm::length(stopped.horizontalVelocity)<.001f,"Expanded into the frame when the route closed");
    // Look back at the approach side. S still retreats and W still continues.
    finish(player,world,{-1,0,90});
    require(glm::distance(player.feet(),outside)<.001f,"Could not back out of a blocked window");
    player.restoreMovement(stopped);
    world.setBoxes(nullptr);
    finish(player,world,{1,0,90});
    require(player.feet().z<center.z-.9f,"Did not resume after the obstruction moved");
}

void pairedWindows() {
    auto model = window_fixture::house();
    CollisionWorld world(model);
    world.enableWindows(model);
    auto& glass = *world.windows();
    const auto middle = glass.opening(4).center;
    glass.setObservers({{middle+vec3(0,0,1)}});
    const auto approach = [&](float distance, float offset) {
        auto player = start(world,{middle.x+offset,.002f,middle.z+distance});
        auto input = jump;
        input.yawDegrees = distance>0 ? -90.f : 90.f;
        player.update(tick,input,world);
        return player;
    };
    const auto crossPair = [&] {
        for (float distance : {.31f,-.31f,.9f,-.9f}) {
            for (float offset : {0.f,-.14f,.14f}) {
                auto player = approach(distance,offset);
                const auto path = player.movementState().vault;
                require(path && path->style()==PlayerVault::Style::window &&
                        std::abs(path->ledge.x-middle.x-offset)<.001f,"Did not use the clear line through the pair");
                finish(player,world);
                require((player.feet().z-middle.z)*distance<0 && player.stance()==PlayerStance::Standing,
                        "Failed to cross the double window");
            }
        }
    };
    glass.setAngle(5,90);
    require(!approach(.9f,0).movementState().vault,"Crossed a closed half at the seam");
    glass.setAngle(4,90);
    crossPair();
    blockedWindow(world);
    glass.setAngle(4,40);
    glass.setAngle(5,40);
    require(!approach(.9f,0).movementState().vault,"Crossed a narrow gap between partly open leaves");
    glass.setAngle(4,65);
    glass.setAngle(5,90);
    auto through = approach(.9f,-.14f);
    require(through.movementState().vault && through.movementState().vault->ledge.x>middle.x-.1f,
            "Did not line up between unequally opened leaves");
    finish(through,world);

    glass.setAngle(4,90);
    BoxLayer boxes(std::make_shared<PhysicsWorld>());
    world.setBoxes(&boxes);
    boxes.add({middle.x+.24f,1.2f,middle.z-.5f},{.1f,.4f,.1f});
    auto around = approach(.9f,0);
    const auto path = around.movementState().vault;
    require(path && path->ledge.x<middle.x-.05f && path->ledge.x>=middle.x-.121f,
            "Did not find a nearby clear route around the box");
    finish(around,world);
    boxes.add({middle.x,.9f,middle.z-1.15f},{1.2f,1.8f,.2f});
    require(!approach(.9f,0).movementState().vault,"Accepted a blocked landing");
    world.setBoxes(nullptr);
    for (auto first : {4u,5u}) {
        glass.reset();
        glass.apply({first,0,0,128,128});
        require(!approach(.9f,0).movementState().vault,"Climbed through the intact neighbor");
        glass.setAngle(first^1u,90);
        crossPair();
        glass.apply({first^1u,0,0,128,128});
        crossPair();
    }
}

void narrowWindows() {
    auto model = window_fixture::house();
    CollisionWorld world(model);
    world.enableWindows(model);
    auto& glass = *world.windows();
    glass.setObservers({{{2.6f,1.5f,7}}});
    for (auto id : {4u,5u}) {
        const auto leaf = glass.leaf(id,0);
        require(std::abs(leaf.width-.564f)<.0001f,"Expected a full half of the standard opening");
        const auto approach = [&](float distance,float offset) {
            auto feet = leaf.center + distance * leaf.outward + offset * leaf.right;
            feet.y = .002f;
            auto player = start(world,feet);
            auto input = jump;
            input.yawDegrees = distance > 0 ? -70.f : 90.f;
            player.update(tick,input,world);
            return player;
        };
        glass.apply({id,0,0,128,128});
        require(!approach(1,0).movementState().vault,"Squeezed through a narrow broken frame");
        glass.apply({id,7500});
        require(!approach(1,0).movementState().vault,"Clipped a partly open sash");
        glass.setAngle(id,90);
        for (float distance : {.9f,-.9f,-.6f}) {
            auto player = approach(distance,distance == -.6f ? 0.f : .08f);
            const auto path = player.movementState().vault;
            require(path && path->style()==PlayerVault::Style::window,"Could not enter one open half");
            require(glm::distance(player.feet(),path->start)<.001f,"Snapped sideways at takeoff");
            finish(player,world);
            const float beyond = glm::dot(player.feet()-leaf.center,leaf.outward);
            require((distance > 0 ? beyond < -.9f : beyond > .9f) && player.stance()==PlayerStance::Standing,
                    "Failed to stand on the far side of the double window");
        }
        glass.setAngle(id,0);
    }
    // Test the cutoff itself on a rotated wall, with the player centered.
    for (float width : {.54f,.55f}) {
        const auto rotation = glm::rotate(glm::mat4(1),glm::radians(30.f),vec3(0,1,0));
        auto scaled = window_fixture::house(true,glm::scale(rotation,{width/glass.leaf(4,0).width,1,1}));
        CollisionWorld scene(scaled);
        scene.enableWindows(scaled);
        auto& windows = *scene.windows();
        const auto opening = windows.leaf(4);
        require(std::abs(opening.width-width)<.0001f,"Wrong window fixture width");
        windows.setObservers({{opening.center + opening.outward}});
        windows.setAngle(4,90);
        auto feet = opening.center + .6f * opening.outward;
        feet.y = .002f;
        auto crossing = start(scene,feet);
        crossing.update(tick,{1,0,-120,false,true},scene);
        if (width < .55f) {
            require(!crossing.movementState().vault,"Climbed through a 54 cm opening");
            windows.setAngle(5,90);
            const auto center = windows.opening(4).center;
            auto paired = start(scene,{center.x+.3f,.002f,center.z+.52f});
            paired.update(tick,{1,0,-120,false,true},scene);
            require(paired.movementState().vault && paired.movementState().vault->style()==PlayerVault::Style::window,
                    "Rejected the combined width of two narrow leaves on a rotated wall");
            finish(paired,scene);
            continue;
        }
        crossing.update(1.1f,{},scene);
        const auto box = crossing.collisionBox();
        require(box && std::abs(box->halfExtents.x-.25f)<.0001f,"Missing window-only shoulder tuck");
        finish(crossing,scene);
        require(glm::dot(crossing.feet()-opening.center,opening.outward)<-.9f,"Did not clear 55 cm opening");
    }
}
} // namespace
int main() try {
    timing();
    panels();
    cornerAndJump();
    catches();
    props();
    passages();
    doors();
    windows();
    windowDrops();
    pairedWindows();
    narrowWindows();
    std::cout << "Traversal timing, panels, grabs, prop stability, passages and windows passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
