#include "box_layer.hpp"
#include "collision_world.hpp"
#include "dog_layer.hpp"
#include "fps_controller.hpp"
#include "physics_scene.hpp"
#include "player_body.hpp"
#include "melee_combat.hpp"
#include "player_vitals.hpp"
#include "water_interaction.hpp"
#include "sword_melee.hpp"
#include "zombie_chase.hpp"
#include "zombie_layer.hpp"
#include "zombie_perception.hpp"
#include "zombie_ragdoll.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
constexpr float tick = 1.f/60;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void quad(Model& model, const char* name, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
    Primitive mesh;
    for (auto point : {a,b,c,d}) mesh.vertices.push_back({point});
    mesh.indices = {0,1,2,0,2,3};
    model.draws.push_back({model.primitives.size(),glm::mat4(1),name});
    model.primitives.push_back(std::move(mesh));
}

Model basin(float depth, bool stream = false) {
    Model model;
    quad(model,"terrain",{-24,0,-24},{-24,0,24},{24,0,24},{24,0,-24});
    quad(model,"water_surface_test",{-20,depth,-20},{-20,depth,20},{20,depth,20},{20,depth,-20});
    if (stream) for (auto& vertex : model.primitives.back().vertices) {
        vertex.uv.x = 1;
        vertex.color.a = vertex.position.x < 0 ? .99f : .01f;
    }
    return model;
}

void mappedSurface() {
    auto model = basin(3,true);
    auto& draw = model.draws.back();
    draw.transform = glm::scale(glm::translate(glm::mat4(1),{1,.5f,-1}),{-1,1,1});
    for (auto& vertex : model.primitives.back().vertices) vertex.position.y += vertex.position.z*.1f;
    const CollisionWorld world(model);
    const auto sample = world.waterColumn(1,4);
    require(sample && std::abs(sample->depth()-4) < .001f,"Transformed sloping sheet disagrees with terrain");
    require(sample->surface.current.x > .45f && std::abs(sample->surface.current.y)<.01f,
            "Downstream interpolation reversed at the angle wrap");
    require(!world.waterColumn(1,21) && !world.waterColumn(25,1),"Water extended past a shoreline");
    require(world.water().immersion({1,4.1f,4}) == 0 && std::abs(world.water().immersion({1,3,4})-1)<.001f,
            "Immersion must be relative to a point's elevation");
}

void scatteredPonds() {
    Model model;
    for (int i=0; i<100; ++i) {
        const float x = 25.f*(i%10)-100;
        const float z = 25.f*(i/10)-100;
        quad(model,"water_surface_pond",{x,1,z},{x,1,z+4},{x+4,1,z+4},{x+4,1,z});
    }
    const WaterWorld water(model);
    for (int i=0; i<100; ++i) {
        const float x = 25.f*(i%10)-100;
        const float z = 25.f*(i/10)-100;
        require(water.surface(x,z) && water.surface(x+2,z+2) && water.surface(x+4,z+4) &&
                !water.surface(x+4.01f,z+2) && !water.surface(x+12,z+12),
                "Coarse water lookup changed a pond edge or a gap between ponds");
    }
}

void combatAndMist() {
    const CollisionWorld world(basin(3));
    const auto& water = world.water();
    require(!water.stopsShot({0,6,0},{0,1.1f,0}) && water.stopsShot({0,6,0},{0,.9f,0}),
            "Air travel counted against the underwater shot range");
    require(!water.stopsShot({0,3,-4},{0,3,4}) && !water.stopsShot({0,2,0},{1,2,1}),
            "Shot skimmed the waterline or counted the shared triangle edge twice");
    require(water.stopsShot({-21,2,0},{21,2,0}) && !water.stopsShot({-21,2,21},{21,2,21}),
            "Shot trace ignored an intervening channel or extended past its bank");
    Model streams;
    for (float x : {0.f, 4.f})
        quad(streams,"water_surface_stream",{x,1,-1},{x,1,1},{x+1.1f,1,1},{x+1.1f,1,-1});
    const WaterWorld channels(streams);
    require(!channels.stopsShot({-2,.5f,0},{2,.5f,0}) && channels.stopsShot({-2,.5f,0},{7,.5f,0}),
            "Water crossings must accumulate only the wetted distance");

    const auto wet = waterExposure(world,{0,2,0});
    const auto dry = waterExposure(world,{0,5,0});
    require(wet.submerged() && !waterExposure(world,{0,3.2f,0}).submerged() && !dry.wetChest(),
            "Firearm handling threshold disagrees with breathing");
    for (bool thrust : {false,true}) {
        SwordMelee air, submerged;
        for (auto* attack : {&air,&submerged}) {
            if (thrust) attack->thrust(true);
            else { attack->trigger(true); attack->drag({42,0}); }
        }
        require(air.update(1,dry.meleeSpeed()) && submerged.update(1,wet.meleeSpeed()) &&
                air.elapsed(1.3) > .29 && submerged.elapsed(1.3) < .20 && submerged.elapsed(1.3) > .1,
                "Water did not slow an active melee attack");
    }
    const auto punchSpeed = [](const CollisionWorld& scene) {
        auto simulation = std::make_shared<PhysicsWorld>();
        PlayerBody body(simulation,1.7f);
        MeleeCombat melee(simulation);
        const glm::vec3 eye(0,1.7f,0), aim(0,0,-1);
        body.follow(eye,aim,true);
        require(melee.punch(body,eye,aim,scene),"Water blocked an unarmed strike");
        const auto v = b3Body_GetLinearVelocity(body.body(PlayerBodyPart::rightFist));
        return glm::length(glm::vec3(v.x,v.y,v.z));
    };
    const float wetSpeed = punchSpeed(world);
    require(wetSpeed > 0 && wetSpeed < .8f*punchSpeed(CollisionWorld(basin(0))),
            "Immersion did not reduce the actual fist launch speed");

    BloodMist mist;
    mist.emit({0,4,0},BloodMistSize::small,0);
    mist.emit({0,2,0},BloodMistSize::large,0,9);
    require(mist.sample(1.5,&water).size()==1 && mist.sample(1.5).empty() && mist.recent(2,9,&water).empty(),
            "Submerged cloud lifetime changed dry mist or observer filtering");
    BloodMist remote;
    remote.replace(mist.recent(2,0,&water),12);
    require(remote.sample(12.5,&water).size()==1 && remote.sample(13.1,&water).empty(),
            "Remote blood cloud did not retain its age and dissipate");
}

void splashes() {
    PlayerNoiseEmitter noise;
    auto entry = noise.update(tick,{{0,1,0},false},{{0,.8f,0},false},false,.2f);
    require(entry.size()==1 && entry[0].kind==NoiseEvent::Kind::splash &&
            noiseLevelAt(entry[0],{20,1,0}) >= zombieHearingThresholdDecibels,
            "A hard water entry should attract nearby enemies");
    CollisionWorld world(basin(3,true));
    FPSController player;
    player.teleport({0,.01f,0});
    for (int i=0; i<360; ++i) player.update(tick,{},world);
    int strokes = 0;
    for (int i=0; i<120; ++i) {
        player.update(tick,{},world);
        require(player.noises().empty(),"Drifting with the current made stroke noises");
    }
    FPSInput input; input.forward = 1;
    for (int i=0; i<120; ++i) {
        player.update(tick,input,world);
        for (const auto& event : player.noises()) {
            require(event.kind==NoiseEvent::Kind::splash && std::abs(event.position.y-3)<.25f,
                    "Surface stroke used a footstep or placed spray below the surface");
            ++strokes;
        }
    }
    require(strokes==2,"Swimming did not emit periodic strokes");
}

void wading() {
    CollisionWorld creek(basin(.35f)), dry(basin(0));
    FPSController wet, reference;
    FPSInput input; input.forward = 1;
    for (int i=0; i<120; ++i) {
        wet.update(tick,input,creek);
        reference.update(tick,input,dry);
    }
    require(!wet.water().swimming && wet.grounded() && wet.feet().z > reference.feet().z+.3f,
            "Shallow wading did not keep footing and slow the player");
    CollisionWorld current(basin(.8f,true));
    FPSController upstream, downstream;
    for (int i=0; i<120; ++i) {
        input.yawDegrees = 180;
        upstream.update(tick,input,current);
        input.yawDegrees = 0;
        downstream.update(tick,input,current);
    }
    require(downstream.feet().x > -upstream.feet().x + .4f && upstream.feet().x < -1,
            "Wading against the current should be slower than walking downstream");
    input = {}; input.toggleProne = true;
    wet.update(tick,input,creek);
    wet.update(1,{},creek);
    require(wet.eyePosition().y >= .35f && wet.water().breath < PlayerWater::fullBreath,
            "Prone mouth should be below water before the eyes");
    PlayerVitals vitals;
    for (int i=0; i<28; ++i) {
        wet.update(1,{},creek);
        vitals.drown(wet.drowningDamage());
    }
    require(vitals.health() < .9f && !vitals.bleeding() && vitals.healthState().injuries().size()==1 &&
            vitals.healthState().injuries().front().type()==InjuryType::Hypoxia,
            "Drowning did not produce one non-bleeding systemic injury");
    wet.update(tick,input,creek);
    wet.update(1,{},creek);
    require(wet.water().breath > 1 && wet.drowningDamage()==0,"Breathing did not recover on standing");
}

void swimming() {
    CollisionWorld world(basin(3,true));
    FPSController player;
    player.teleport({0,.01f,0});
    for (int i=0; i<360; ++i) player.update(tick,{},world);
    require(player.water().swimming && player.eyePosition().y>3.1f && player.eyePosition().y<3.3f &&
            player.feet().x>2, "Unloaded player did not surface and drift downstream");
    FPSInput dive; dive.crouch = true;
    player.update(1,dive,world);
    require(player.eyePosition().y < 2.6f && player.water().breath < PlayerWater::fullBreath &&
            player.exertion().stamina < .99f,"Dive did not consume breath and stamina");
    FPSInput rise; rise.jump = true;
    player.update(1,rise,world);
    require(player.eyePosition().y > 3 && player.eyePosition().y < 3.4f, "Ascent missed or jumped through surface");
    player.setEquipmentMassKg(80);
    for (int i=0; i<4; ++i) player.update(1,{},world);
    require(player.eyePosition().y<1.6f,"Heavy player did not sink");
    player.setEquipmentMassKg(0);
    for (int i=0; i<5; ++i) player.update(1,{},world);
    require(player.eyePosition().y>3.1f,"Dropping equipment did not restore buoyancy");

    auto model = basin(3);
    quad(model,"bridge_slab_test",{-4,2.7f,-4},{4,2.7f,-4},{4,2.7f,4},{-4,2.7f,4});
    CollisionWorld overhead(model);
    player.teleport({0,.01f,0});
    for (int i=0; i<180; ++i) player.update(tick,rise,overhead);
    require(player.eyePosition().y < 2.7f && player.water().breath < PlayerWater::fullBreath-2,
            "Swimmer escaped through a low solid ceiling");

    auto bank = basin(3);
    quad(bank,"terrain_slope",{0,0,-10},{0,0,10},{8,4,10},{8,4,-10});
    CollisionWorld shore(bank);
    player.teleport({-1,1.5f,0});
    FPSInput out; out.forward = 1; out.yawDegrees = 0;
    for (int i=0; i<360; ++i) player.update(tick,out,shore);
    require(!player.water().swimming && player.feet().x>6, "Swimmer could not walk out on the bank");
    player.teleport({7,3.55f,0});
    out.yawDegrees = 180;
    int transitions = 0;
    for (int i=0; i<360; ++i) {
        const bool before = player.water().swimming;
        player.update(tick,out,shore);
        transitions += before != player.water().swimming;
    }
    require(player.water().swimming && transitions == 1 && player.eyePosition().y>3.1f,
            "Walking downhill into a lake must transition smoothly from wading to swimming");
}

void bankClimb() {
    auto model = basin(3);
    quad(model,"bank_wall",{-4,0,0},{4,0,0},{4,3.35f,0},{-4,3.35f,0});
    quad(model,"bank_top",{-4,3.35f,-5},{-4,3.35f,0},{4,3.35f,0},{4,3.35f,-5});
    CollisionWorld world(model);
    FPSController player;
    player.teleport({0,1.4f,.55f});
    for (int i=0; i<120; ++i) player.update(tick,{},world);
    FPSInput climb;
    climb.forward = 1; climb.jump = true;
    const auto eye = player.eyePosition();
    player.update(tick,climb,world);
    const auto state = player.movementState();
    require(state.vault && state.vault->fromWater && glm::distance(eye,player.eyePosition()) < .1f,
            "Bank climb was missing or started with a camera jump");
    FPSController replay;
    replay.restoreMovement(state);
    for (int i=0; i<120; ++i) {
        player.update(tick,{},world);
        replay.update(tick,{},world);
    }
    require(!player.water().swimming && player.grounded() && player.feet().z<0 && player.feet().y>3.34f &&
            glm::distance(player.feet(),replay.feet())<.0001f,"Bank climb lost support or diverged on replay");
}

float fall(float depth) {
    CollisionWorld world(basin(depth));
    FPSController player;
    player.teleport({0,12,0});
    float speed = 0;
    for (int i=0; i<240; ++i) speed = std::max(speed,player.update(tick,{},world).speed);
    return speed;
}

void pursuit() {
    CollisionWorld world(basin(2.5f));
    ZombieInstance zombie;
    AnimatedModel asset;
    moveZombieToward(zombie,asset,{0,0,8},3,1,world,0);
    const glm::vec3 feet(zombie.restRoot[3]);
    require(feet.z>.6f && feet.z<1.2f && std::abs(feet.y)<.01f,"Submerged pursuer failed to walk the bed slowly");
    std::size_t rays = 0;
    require(sampleZombieSight(zombie,{{0,1.7f,8}},world,rays)==ZombieSight::none,
            "Submerged zombie could see a distant swimmer through silt");
    require(sampleZombieSight(zombie,{{0,1.7f,3}},world,rays)!=ZombieSight::none,
            "Silt prevented a close encounter");

    DogLayer dogs;
    dogs.assets.emplace_back(); dogs.assets[0].duration=1; dogs.assets[0].frameCount=2;
    dogs.instances.emplace_back(); dogs.rebuildSpatialIndex();
    for (int i=0; i<180; ++i)
        dogs.updateBehavior(tick,{{{0,1.7f,10},1,1.1f,1}},world,i*tick);
    const auto paw = glm::vec3(dogs.instances[0].root[3]);
    require(paw.y>2 && paw.y<2.2f && paw.z>1 && paw.z<4 && !dogs.instances[0].running,
            "Dog failed to surface and paddle after a swimmer");
}

void bodies() {
    CollisionWorld world(basin(3,true));
    auto simulation = std::make_shared<PhysicsWorld>();
    PhysicsScene scene(simulation,world,{-24,-1,-24},{24,6,24});
    scene.ensureNear({-10,-1,-10},{10,6,10});
    BoxLayer boxes(simulation);
    BoxSpawnMotion motion;
    motion.mass = 20;
    const auto light = boxes.add({0,1,0},glm::vec3(.4f),motion);
    motion.mass = 180;
    const auto dense = boxes.add({0,2,-3},glm::vec3(.4f),motion);
    motion.mass = 65;
    motion.rotation = glm::angleAxis(.4f,glm::vec3(0,0,1));
    const auto plank = boxes.add({-4,3,-6},{1.2f,.2f,.5f},motion);
    motion.rotation = {1,0,0,0};
    motion.mass = 1; motion.displacement=.0004f;
    const auto weapon = boxes.add({0,2,3},{1,.1f,.1f},motion);
    ZombieRagdollWorld ragdolls(simulation);
    const auto corpse = ragdolls.create({-6,.05f,5},0,{});
    ragdolls.prepareScenePhysics(corpse,scene);
    for (int i=0; i<360; ++i) simulation->step(tick);
    const auto floating = boxes.pose(light).center;
    require(floating.y>2.9f && floating.y<3.25f && floating.x>1,"Light prop did not float downstream");
    require(boxes.pose(dense).center.y<.3f && boxes.pose(weapon).center.y<.15f,
            "A dense prop or hollow weapon collision box floated");
    const auto level = boxes.pose(plank);
    require(std::abs((level.rotation * glm::vec3(1,0,0)).y) < .15f && std::abs(level.center.y-3)<.15f,
            "Uneven immersion failed to level the tilted plank");
    const auto pelvis = ragdolls.bodyTransforms(corpse)[std::size_t(RagdollPart::pelvis)][3];
    require(pelvis.y>1.3f && pelvis.y<3.4f && pelvis.x>-5.5f,"Submerged corpse failed to rise and drift");
    boxes.replaceColliders(light,boxes.colliders(light),200);
    for (int i=0; i<180; ++i) simulation->step(tick);
    require(boxes.pose(light).center.y<.3f,"A mass change retained stale buoyancy");
    boxes.retire(light); ragdolls.destroy(corpse);
    simulation->step(tick);
}
}

int main() try {
    mappedSurface();
    scatteredPonds();
    combatAndMist();
    splashes();
    wading();
    swimming();
    bankClimb();
    require(fall(.2f)>10 && fall(3)<7,"Water depth did not cushion falls progressively");
    pursuit();
    bodies();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
