#include "player_fall_pose.hpp"
#include "player_landing.hpp"
#include "player_vitals.hpp"
#include "interior_fixture.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "vehicle_player.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using glm::vec3;
constexpr float dt = PhysicsWorld::fixedStepSeconds;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
Model ground() {
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model,{-120,0,-120},{-120,0,120},{120,0,120},{120,0,-120},"terrain");
    interior_fixture::bounds(model);
    model.boundsMax.y=100;
    return model;
}
struct Scene {
    Model model;
    std::shared_ptr<PhysicsWorld> physics = std::make_shared<PhysicsWorld>();
    CollisionWorld world{model};
    PhysicsScene scene{physics,world,model.boundsMin,model.boundsMax};
    FPSController player;
    PlayerVitals vitals;
    PlayerFall fall;
    explicit Scene(Model level=ground()) : model(std::move(level)) {
        require(player.spawn({0,1.7f,0},world),"No floor");
    }
    void tick(FPSInput input={}, bool launch=false) {
        if (!fall.input(dt,input,launch,player,world,physics))
            receivePlayerLanding(vitals,player.update(dt,input,world));
        physics->step(dt,[&](float) { fall.prepare(scene); },[&](float step) { fall.finish(step,player,vitals,world); });
    }
};
float kneeDistance(const PhysicalPlayerPose& pose) {
    const auto knee = vec3(pose.parts[8]*glm::vec4(playerRig::Side(0).knee,1));
    return glm::distance(pose.eye(),knee);
}
void tuckAndRecover(bool crouch, bool prone, bool startCrouched=true) {
    Scene s;
    FPSInput input;
    input.crouch = startCrouched;
    input.toggleProne = prone;
    for (int i=0;i<60;++i) { s.tick(input); input.toggleProne=false; }
    input.curl=true;
    for (int i=0;i<120;++i) s.tick(input);
    require(s.fall.active(),"Holding X must keep the player curled");
    require(kneeDistance(s.fall.pose())<.85f,"Knees did not fold toward the chest");
    const auto& p = s.fall.pose().parts;
    for (int i=0; i<2; ++i) {
        const auto side = playerRig::Side(i);
        const auto palm = vec3(glm::inverse(p[2])*p[4+2*i]*glm::vec4(side.palm,1));
        require(glm::distance(palm,vec3(.11f*side.s,1.65f,0)) < .13f,
                "A hand missed its side of the head");
        const auto ear = vec3(glm::inverse(p[1])*p[2]*glm::vec4(0,1.65f,0,1));
        require(ear.z < .13f,"Neck pitched the head too far forward");
    }
    input.crouch=crouch;
    input.curl=false;
    for (int i=0;i<240;++i) s.tick(input);
    require(!s.fall.active() && s.player.grounded(),"Recovery failed");
    const auto expected = prone ? PlayerStance::Prone : crouch ? PlayerStance::Crouched : PlayerStance::Standing;
    require(s.player.stance()==expected,"Recovery lost prone toggle or current Ctrl");
    require(s.vitals.health()==1,"A voluntary tuck hurt the player");
}
void recoveryClearance() {
    auto low = ground();
    interior_fixture::quad(low,{-3,.6f,-3},{3,.6f,-3},{3,.6f,3},{-3,.6f,3},"obstacle");
    FPSController player;
    const CollisionWorld covered(low);
    const bool recovered=player.recoverFromFall({0,0,0},0,false,false,covered);
    require(recovered &&
            player.stance()==PlayerStance::Prone && glm::length(player.feet())<.05f,
            "Recovery should use available space before relocating");
    auto blocked = ground();
    interior_fixture::quad(blocked,{0,0,-3},{0,3,-3},{0,3,3},{0,0,3},"obstacle");
    const CollisionWorld intersecting(blocked);
    require(player.recoverFromFall({.01f,0,0},90,false,false,intersecting) &&
            std::abs(player.feet().x)>.30f && glm::length(player.feet())<=2,
            "Embedded player should use the existing bounded overlap search");
}
void swimming() {
    auto level = ground();
    interior_fixture::quad(level,{-20,4,-20},{-20,4,20},{20,4,20},{20,4,-20},"water_surface_test");
    Scene s(std::move(level));
    s.player.teleport({0,2,0});
    FPSInput input;
    input.curl=true;
    for (int i=0;i<20;++i) s.tick(input);
    require(s.fall.active(),"Holding X in water failed");
    s.tick();
    require(!s.fall.active() && s.player.water().swimming,"Deep water required a floor to recover");
}
void wallImpact() {
    auto level = ground();
    interior_fixture::quad(level,{3,0,4},{3,5,4},{3,5,-4},{3,0,-4},"obstacle");
    Scene s(std::move(level));
    auto state=s.player.movementState();
    state.feet.y=1.f;
    state.grounded=false;
    state.bodyYawDegrees=0;
    state.horizontalVelocity={13,0};
    s.player.restoreMovement(state);
    s.tick({},true);
    require(s.vitals.health()==1,"Launch alone caused damage");
    for (int i=0;i<14;++i) s.tick();
    for (const auto& injury:s.vitals.healthState().injuries()) {
        if (injury.cause()==InjuryCause::BodyImpact && injury.bodyPart()==InjuryBodyPart::Head) return;
    }
    throw std::runtime_error("Head-first wall contact did not injure the head");
}
void rolling() {
    Scene s;
    auto state=s.player.movementState();
    state.feet.y=.35f;
    state.grounded=false;
    state.bodyYawDegrees=90;
    state.horizontalVelocity={11,0};
    s.player.restoreMovement(state);
    FPSInput input;
    input.curl=true;
    for (int i=0;i<35;++i) s.tick(input,i==0);
    const auto folded=kneeDistance(s.fall.pose());
    require(glm::length(s.fall.velocity())>2,"Expected a moving ground roll");
    input.curl=false;
    for (int i=0;i<25;++i) s.tick(input);
    require(s.fall.active() && kneeDistance(s.fall.pose())>folded+.2f &&
            glm::length(s.fall.velocity())>1,"Releasing X during a roll must let the body unfold and keep moving");
    for (int i=0;i<480 && s.fall.active();++i) s.tick(input);
    require(!s.fall.active() && s.player.stance()==PlayerStance::Standing,"A rolled-out survivor did not get up");
}
void handoff() {
    // At 60 Hz these drops finish on opposite sides of the physical handoff.
    for (bool physical : {false,true}) {
        Scene s;
        s.player.teleport({0,physical ? 7.f : 6.7f,0});
        bool activated = false;
        for (int i=0; i<180; ++i) {
            s.tick();
            activated |= s.fall.active();
        }
        require(activated==physical, "Drops must exercise both movement controllers");
        require(s.vitals.damageEvents()==1 && std::abs(s.vitals.health()-.79f)<.01f,
                "Switching to physics must not add another ground impact");
        const auto& wounds=s.vitals.healthState().injuries();
        require(wounds.size()==(physical ? 2 : 1), "Each supporting leg must have one wound");
        for (const auto& wound:wounds)
            require(wound.type()==InjuryType::Fracture &&
                    (wound.bodyPart()==InjuryBodyPart::LeftLowerLeg ||
                     wound.bodyPart()==InjuryBodyPart::RightLowerLeg),
                    "Feet-first landing assigned a wound to the wrong body part");
    }
}
void rolledImpact() {
    // With the same tucked pose, lateral momentum carries the knees and
    // torso through a roll. The vertical drop alone just folds onto the hips.
    const auto drop = [](float horizontal) {
        Scene s;
        s.player.teleport({0,15,0});
        auto state=s.player.movementState();
        state.bodyYawDegrees=90;
        state.horizontalVelocity=state.vehicleCarry={horizontal,0};
        s.player.restoreMovement(state);
        FPSInput input;
        input.curl=true;
        for (int i=0; i<160 && !s.vitals.damageEvents(); ++i) s.tick(input);
        require(s.vitals.damageEvents()==1,"A tucked landing must still register contact");
        return 1-s.vitals.health();
    };
    const float vertical=drop(0), rolling=drop(12);
    require(vertical>.38f && rolling>.32f && rolling<vertical-.03f,
            "A physical roll should soften the landing, holding curl alone should not");
}
void unsupported() {
    Scene s;
    s.player.teleport({0,12,0});
    for (int i=0;i<110 && !s.fall.active();++i) s.tick();
    require(s.fall.active() && s.player.feet().y>1 && s.vitals.health()==1,
            "A long drop must hand off before contact without inflicting damage in flight");
    for (int i=0;i<80;++i) s.tick();
    require(s.vitals.damageEvents()==1 && s.vitals.health()>.67f && s.vitals.health()<.71f,
            "A 12 m drop and the subsequent brace must share one landing's damage");
}
void roofJump() {
    Scene s;
    auto movement = s.player.movementState();
    movement.feet.y=1.5f;
    movement.grounded=false;
    movement.horizontalVelocity=movement.vehicleCarry={14,0};
    s.player.restoreMovement(movement);
    for (int i=0;i<40 && !s.fall.active();++i) s.tick();
    require(s.fall.active() && s.fall.velocity().x>10 && s.vitals.health()==1,
            "A fast jump to the street must preserve momentum without speed damage");
}
void deck(const VehicleConfig& type) {
    Scene s;
    VehicleLayer cars(s.physics,{type});
    s.world.setVehicles(&cars);
    cars.add({0,vehiclePivotHeight,0});
    auto car=cars.pose(0);
    cars.setPose(0,car,{0,0,-14});
    auto state=s.player.movementState();
    const auto surface=cars.groundAt(0,0,0,3);
    require(surface.has_value(),"Missing test roof");
    state.feet.y=surface->height+s.player.config().skin;
    state.horizontalVelocity=state.vehicleCarry={0,-14};
    state.grounded=true;
    s.player.restoreMovement(state);
    require(s.player.vehicleSurfaceVelocity(s.world).has_value(),"Missing deck support");
    FPSInput input;
    for (int i=0;i<20;++i)
        require(!s.fall.input(dt,input,false,s.player,s.world,s.physics),"Steady deck caused a fall");
    cars.setPose(0,car,{});
    for (int i=0;i<6 && !s.fall.active();++i) s.tick();
    require(s.fall.active() && s.fall.velocity().z<-10,"Abrupt braking lost the rider's momentum");
    const auto start=s.fall.pose().eye();
    for (int i=0;i<8;++i) s.tick();
    require(s.fall.pose().eye().z < start.z-1,"Body failed to pitch forward off a stopping car");
}
void midair() {
    Scene s;
    s.player.teleport({0,15,0});
    auto state=s.player.movementState();
    state.horizontalVelocity = state.vehicleCarry = {16,0};
    s.player.restoreMovement(state);
    FPSInput input;
    input.curl=true;
    for (int i=0;i<35;++i) s.tick(input);
    const auto folded=kneeDistance(s.fall.pose());
    input.curl=false;
    for (int i=0;i<34;++i) s.tick(input);
    require(s.fall.active() && kneeDistance(s.fall.pose())>folded+.45f,"Release did not extend in flight");
    require(s.fall.velocity().x>13 && s.vitals.health()==1,"Airborne speed was lost or caused damage");
    input.curl=true;
    for (int i=0;i<25;++i) s.tick(input);
    require(kneeDistance(s.fall.pose())<.85f,"Failed to tuck again");
    for (int i=0;i<40;++i) s.tick(input);
    bool impact=false;
    for (const auto& injury:s.vitals.healthState().injuries()) impact |= injury.cause()==InjuryCause::BodyImpact;
    require(impact,"No contact injury from a high fall");
}
void movingDoor(const VehicleConfig& type, bool manual) {
    Scene s;
    VehicleLayer cars(s.physics,{type});
    s.world.setVehicles(&cars);
    cars.add({0,vehiclePivotHeight,0});
    const VehicleSeatRef driver{0,0};
    VehicleSeatRef place=driver;
    VehicleAccess access;
    VehicleUse use;
    FPSInput input;
    access.toggleDriving(cars,place);
    cars.setPose(0,cars.pose(0),{0,0,-25});
    use.toggleDriving=true;
    require(!access.update(dt,cars,place,s.world,s.player,input,{},&use) && !access.driving && !access.climb,
            "Stopping driving must keep the player seated");
    use={manual ? VehicleUse::manual : VehicleUse::exit,place,VehiclePart::FrontLeft};
    if (manual) use.fraction=255;
    for(int i=0;i<100;++i) {
        if(auto exit=access.update(dt,cars,place,s.world,s.player,input,{},&use)) {
            require(use.kind==VehicleUse::launched && exit->horizontalVelocity.x<-1 &&
                    exit->horizontalVelocity.y<-24,"Door exit lost the moving vehicle's velocity");
            s.player.restoreMovement(*exit);
            s.tick(input,true);
            require(s.fall.active() && s.fall.pose().eye().x<exit->feet.x-.35f &&
                    kneeDistance(s.fall.pose())>1,"Bailout should lean out without automatic tuck");
            return;
        }
    }
    throw std::runtime_error("Door failed to launch");
}
}
int main() {
    try {
        recoveryClearance();
        swimming();
        wallImpact();
        rolling();
        midair();
        tuckAndRecover(false,false,false);
        tuckAndRecover(false,false);
        tuckAndRecover(true,false);
        tuckAndRecover(false,true);
        handoff();
        rolledImpact();
        unsupported();
        roofJump();
        for (const auto& type:loadVehicleConfigs(TEST_VEHICLE_CONFIGS))
            if (type.id=="volkswagen_golf_mk1_1983") {
                deck(type);
                movingDoor(type,false);
                movingDoor(type,true);
                return 0;
            }
        throw std::runtime_error("No test car");
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
