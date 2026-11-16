#include "dog_layer.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "simulation_clock.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
viewer::Model floor(float height, float slope) {
    viewer::Model model;
    viewer::Primitive primitive;
    for (auto point : {glm::vec3(-30,height-30*slope,-30),{-30,height+30*slope,30},
                       {30,height+30*slope,30},{30,height-30*slope,-30}}) {
        viewer::Vertex v; v.position = point; primitive.vertices.push_back(v);
    }
    primitive.indices = {0,1,2,0,2,3}; model.primitives.push_back(primitive);
    model.draws.push_back({0,glm::mat4(1),"terrain"});
    model.boundsMin = {-30,height-30*std::abs(slope),-30};
    model.boundsMax = {30,height+30*std::abs(slope)+4,30};
    return model;
}
void corpses(const std::filesystem::path& assets, float height, float slope) {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    const auto ground = floor(height,slope);
    viewer::CollisionWorld collision(ground);
    viewer::PhysicsScene scene(world,collision,ground.boundsMin,ground.boundsMax);
    std::vector<glm::mat4> placements;
    for (int i = 0; i < 12; ++i)
        placements.push_back(glm::translate(glm::mat4(1),{float(i%3)*4-4,height,float(i/3)*4-6})*
                             glm::rotate(glm::mat4(1),float(i)*.7f,{0,1,0}));
    for (auto& transform : placements) transform[3].y += transform[3].z*slope;
    auto dogs = viewer::loadDogLayer(assets,placements);
    dogs.setPhysicsWorld(world); dogs.releaseAnimationVertices();
    viewer::SimulationClock::instance().reset();
    std::vector<std::vector<glm::mat4>> captured;
    for (std::size_t i = 0; i < dogs.instances.size(); ++i) {
        auto& dog = dogs.instances[i]; const auto& asset = dogs.assets[dog.asset];
        dog.walking = i >= 3 && i < 9; dog.running = i >= 6 && i < 9; dog.attacking = i >= 9;
        dog.walkSeconds = .13; dog.attackSeconds = .31;
        dog.locomotionVelocity = dog.walking ? glm::vec3(dog.root[2])*3.f : glm::vec3(0);
        const auto pose = viewer::sampleAnimatedPose(asset,dog.attacking ? dog.attackSeconds : dog.walking ? dog.walkSeconds : 0,
            dog.attacking ? 0 : dog.phase,viewer::dogAnimationClip(asset,dog));
        require(dogs.damage(i,1,{1,0,0}),"Lethal damage rejected");
        require(dog.dead && !dog.walking && !dog.attacking && dog.ragdollBones.size()==asset.skeleton.size(),
                "Death must stop AI and publish a full quadruped skin");
        for (std::size_t b = 0; b < pose.size(); ++b) {
            const auto expected = placements[i]*pose[b];
            const auto actual = dog.transform*dog.ragdollBones[b]*glm::inverse(asset.skeleton[b].inverseBind);
            for (int c = 0; c < 4; ++c)
                require(glm::length(expected[c]-actual[c])<.001f,"Death snapped away from the captured animation pose");
        }
        captured.push_back(dog.ragdollBones);
        require(!dogs.damage(i,1),"Dead dogs must not create duplicate rigs");
    }
    const auto bodyCount = b3World_GetCounters(world->id()).bodyCount;
    require(bodyCount == 12*13,"Each dog must own a separate 13-body quadruped rig");
    bool moved = false;
    for (int step = 0; step < 720; ++step) {
        dogs.prepareRagdolls(scene);
        world->step(1.f/60);
        dogs.updateRagdolls();
        if (step == 0) for (std::size_t i = 0; i < dogs.instances.size(); ++i)
            moved = moved || dogs.instances[i].ragdollBones != captured[i];
    }
    require(moved,"Corpse poses never followed the shared physics solve");
    for (std::size_t i = 0; i < dogs.instances.size(); ++i) {
        const auto& dog = dogs.instances[i];
        require(dog.ragdollBounds.has_value(),"Physical corpse lost rendering bounds");
        const auto& bounds = *dog.ragdollBounds;
        const float floorY = height+(bounds.minimum.z+bounds.maximum.z)*.5f*slope;
        require(bounds.minimum.y>floorY-.4f && bounds.maximum.y<floorY+1.1f,
                "Dog corpse fell through the scene or failed to collapse");
        for (const auto& bone : dog.ragdollBones) for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) require(std::isfinite(bone[c][r]),"Nonfinite dog corpse skin");
    }
    if (slope == 0) {
        const auto revision = dogs.instances[0].ragdollRevision;
        for (int step = 0; step < 120; ++step) {
            dogs.prepareRagdolls(scene); world->step(1.f/60); dogs.updateRagdolls();
        }
        require(dogs.instances[0].ragdollRevision==revision,"Supported dog corpses failed to settle and stop publishing");
    }
    // Resetting a mission must release the bodies before reusing stable dog IDs.
    const auto previousRevision=dogs.instances[0].ragdollRevision;
    for (auto& dog : dogs.instances) { dog.dead=false; dog.health=1; dog.ragdollRevision=0; dog.ragdollBones.clear(); dog.ragdollBounds.reset(); }
    dogs.rebuildSpatialIndex();
    require(b3World_GetCounters(world->id()).bodyCount < bodyCount,"Reset retained old dog corpse bodies");
    require(dogs.damage(0,1),"Reset dog cannot die again");
    require(dogs.instances[0].ragdollRevision>previousRevision,"Reused dog ID repeated an old skin palette revision");
    dogs.instances[0].removed=true; dogs.updateRagdolls();
    require(b3World_GetCounters(world->id()).bodyCount < bodyCount,"Removed corpse retained physical bodies");
    require(dogs.damage(1,1),"Second reset dog cannot die again");
    dogs.updateRagdolls(height+100);
    require(dogs.instances[1].removed && dogs.instances[1].ragdollBones.empty(),"Below-map dog corpse was not retired");
}
}
int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected dog asset directory");
        corpses(argv[1],0,0); corpses(argv[1],3,.15f);
        std::cout << "Dog ragdolls: animation handoff, shared scene support, settling and cleanup passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
