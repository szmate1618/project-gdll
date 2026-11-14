#include "camera_rig.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void quad(viewer::Model& model, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
    viewer::Primitive primitive;
    for (const auto p : {a,b,c,d}) { viewer::Vertex v; v.position = p; primitive.vertices.push_back(v); }
    primitive.indices = {0,1,2,0,2,3};
    model.draws.push_back({model.primitives.size(), glm::mat4(1), "terrain"});
    model.primitives.push_back(primitive);
}
viewer::Model ground() {
    viewer::Model model;
    quad(model, {-20,0,-20}, {-20,0,20}, {20,0,20}, {20,0,-20});
    return model;
}
void advance(viewer::FPSController& player, viewer::FPSInput input, const viewer::CollisionWorld& world, int frames = 60) {
    for (int i=0; i<frames; ++i) player.update(1.f/120, input, world);
}
void poses() {
    const auto model = ground(); viewer::CollisionWorld world(model);
    viewer::FPSController player; require(player.spawn({0,1.7f,0}, world), "Spawn failed");
    const auto feet = player.feet(); const auto neutral = player.eyePosition();
    viewer::FPSInput input; input.lean = 1;
    advance(player, input, world);
    require(player.lean() == 1 && player.eyePosition().x > .34f && player.eyePosition().y < neutral.y,
        "E must move the eye right and slightly down");
    require(glm::distance(player.feet(), feet) < .001f, "Lean moved the feet");
    input.lean = -1; advance(player, input, world);
    require(player.lean() == -1 && player.eyePosition().x < -.34f, "Q must lean left");
    input.yawDegrees = 0; input.lean = 1; advance(player, input, world);
    require(player.eyePosition().z > .34f && std::abs(player.eyePosition().x) < .001f,
        "Lean must follow view yaw");
    input.lean = 0; advance(player, input, world);
    require(player.lean() == 0 && glm::distance(player.eyePosition(), neutral) < .001f,
        "Releasing Q/E must return to neutral");
    input.lean = 1; input.crouch = true; advance(player, input, world);
    require(player.eyePosition().z > .19f && player.eyePosition().z < .23f, "Crouch must shorten the lean");
    input.toggleProne = true; player.update(1.f/120, input, world); input.toggleProne = false;
    advance(player, input, world, 120);
    require(player.stance() == viewer::PlayerStance::Prone && player.lean() == 0, "Prone must not side lean");
    viewer::CameraRig rig(world, {-20,0,-20}, {20,5,20}, 1);
    rig.camera().setPosition({0,3,0}); rig.camera().setOrientation(-90,0); const auto before = rig.camera().position();
    rig.update(.2f,0,0,0,false,false,false,false,1,1);
    require(rig.camera().position() == before && rig.camera().rollDegrees() == 0,
        "Lean input leaked into free flight");
    require(rig.enterWalking(glm::vec3(0,1.7f,0)), "Walking transition failed");
    rig.update(.25f,0,0,0,false,false,false,false,1,1);
    require(rig.camera().position().x > .34f && rig.camera().rollDegrees() > 0, "Walking camera did not lean");
    rig.enterFreeFly(); require(rig.camera().rollDegrees() == 0, "Lean roll persisted into free flight");
}
void cover() {
    auto model = ground();
    quad(model, {-5,0,-.4f}, {.1f,0,-.4f}, {.1f,3,-.4f}, {-5,3,-.4f});
    viewer::CollisionWorld world(model); viewer::FPSController player;
    require(player.spawn({0,1.7f,0}, world), "Cover spawn failed");
    const glm::vec3 target(0,1.5f,-10);
    require(!world.lineOfSight(player.eyePosition(),target), "Neutral eye must be behind cover");
    viewer::FPSInput input; input.lean = 1; advance(player,input,world);
    require(world.lineOfSight(player.eyePosition(),target), "Leaned firing ray must clear the wall edge");
    require(!world.lineOfSight(player.feet()+glm::vec3(0,.8f,0),target), "Lower body must remain behind cover");
    // A thin side wall intersects the lean, rather than the upright capsule.
    quad(model, {.46f,0,-2}, {.46f,0,2}, {.46f,3,2}, {.46f,3,-2});
    viewer::CollisionWorld blocked(model);
    advance(player,input,blocked,1);
    require(player.lean() < .95f && player.eyePosition().x < .34f,
        "An already leaned pose must retract when clearance changes");
    const auto eye = player.eyePosition();
    require(blocked.contacts(eye-glm::vec3(0,.12f,0),.12f,.24f).empty(), "Head intersects side wall");
    // Turning the leaned head into nearby cover must also recompute clearance.
    input.yawDegrees = -180; advance(player,input,blocked);
    require(std::abs(player.eyePosition().x) < .001f, "Lean failed to follow a turn beside cover");
}
}
int main() {
    try { poses(); cover(); std::cout << "Player lean pose, cover clearance and camera modes passed\n"; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
