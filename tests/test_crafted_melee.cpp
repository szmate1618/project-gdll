#include "crafted_combat.hpp"
#include "crafted_melee_geometry.hpp"
#include "crafted_swing.hpp"
#include "collision_world.hpp"
#include "dog_layer.hpp"
#include "melee_sweep.hpp"
#include "melee_grip.hpp"
#include "melee_thrust.hpp"
#include "weapons.hpp"
#include "zombie_layer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Item prototype(std::optional<float> damage = .2f) {
    viewer::ItemInventoryConfig config;
    config.name="Test crafted tool"; config.type="equipment"; config.width=config.height=1;
    config.meleeDamage=damage;
    return viewer::Item("custom_tool",config,{}, {"wood","crafting"});
}
viewer::Item tool(bool tiny=false) {
    viewer::ItemModelConfig model;
    viewer::ItemModelPart part;
    part.name="handle"; part.material="wood"; part.center={0,.35f,0}; part.size={.05f,.8f,.05f};
    if (tiny) { part.center={0,0,0}; part.size=glm::vec3(.001f); }
    model.parts.push_back(part);
    if (!tiny) {
        part.name="head"; part.center={-.08f,.86f,0}; part.size={.44f,.2f,.1f}; model.parts.push_back(part);
    }
    return prototype().withCrafting(model,{viewer::modelYMeleeGrip()});
}
viewer::Camera eye() {
    viewer::Camera camera; camera.setPosition({0,1.5f,0}); camera.setOrientation(-90,0); return camera;
}
viewer::ZombieLayer bodies() {
    viewer::ZombieLayer zombies;
    viewer::AnimatedModel asset; asset.model.boundsMin={-.12f,0,-.12f}; asset.model.boundsMax={.12f,1.8f,.12f};
    zombies.assets.push_back(std::move(asset));
    for (const float x:{.25f,-.45f}) {
        viewer::ZombieInstance zombie;
        zombie.restRoot=zombie.restTransform=zombie.transform=glm::translate(glm::mat4(1),{x,0,-1.45f});
        zombies.instances.push_back(zombie);
    }
    zombies.rebuildSpatialIndex(); return zombies;
}
viewer::Model wall() {
    viewer::Model scene; auto& mesh=scene.primitives.emplace_back();
    for (const glm::vec3 point:{glm::vec3(-4,-1,-.95f),{4,-1,-.95f},{4,4,-.95f},{-4,4,-.95f}}) {
        viewer::Vertex vertex; vertex.position=point; mesh.vertices.push_back(vertex);
    }
    mesh.indices={0,1,2,0,2,3}; scene.draws.emplace_back(); return scene;
}
void geometry() {
    auto model=tool().inventory().model;
    model.parts.resize(1);
    auto& part=model.parts.front();
    part.shape=viewer::ItemModelShape::Frustum; part.center={.2f,.1f,-.2f};
    part.size={.4f,.8f,.6f}; part.topSize={.1f,.2f};
    part.rotation=glm::angleAxis(.7f,glm::normalize(glm::vec3(1,2,0)));
    const viewer::ItemGrip grip{{-.3f,.2f,.1f},glm::angleAxis(-.4f,glm::vec3(0,1,0))};
    const auto item=prototype().withCrafting(model,{grip});
    const auto transform=glm::translate(glm::mat4(1),grip.position)*
        glm::mat4_cast(grip.rotation*glm::conjugate(viewer::palmToMeleeRotation()));
    const auto toGrip=viewer::craftedItemToGrip(item);
    require(glm::distance(glm::vec3(toGrip*glm::vec4(grip.position,1)),glm::vec3(0))<1e-6f,
            "The saved palm contact must become the held origin");
    const auto parts=viewer::craftedMeleeParts(item);
    require(parts.size()==1,"A frustum must produce one exact convex volume");
    const auto partFrame=glm::translate(glm::mat4(1),part.center)*glm::mat4_cast(part.rotation);
    const auto bottom=glm::vec3(partFrame*glm::vec4(-.2f,-.4f,-.3f,1));
    const auto top=glm::vec3(partFrame*glm::vec4(-.05f,.4f,-.1f,1));
    require(glm::distance(glm::vec3(transform*glm::vec4(parts[0][0],1)),bottom)<1e-6f &&
            glm::distance(glm::vec3(transform*glm::vec4(parts[0][4],1)),top)<1e-6f,
            "Sweeps must retain each part rotation and both frustum footprints");
    model=tool().inventory().model;
    for (std::size_t index=0;index<model.parts.size();++index) {
        model.parts[index].size=glm::vec3(.1f);
        model.parts[index].center={index ? 1.f : -1.f,0,0};
    }
    const auto separated=viewer::craftedMeleeParts(prototype().withCrafting(model,{{}}));
    const glm::vec3 center(0);
    const auto target=viewer::meleeCollider(&center,1,.1f,glm::dmat4(1));
    for (const auto& shape:separated)
        require(!viewer::castMeleeShape(viewer::meleeSweep(shape.data(),8,glm::mat4(1),glm::mat4(1)),target),
                "Separate model parts must preserve empty space rather than fill one bounding box");
}
void equipment() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",false);
    require(!weapons.equip(viewer::craftedSlot) && !weapons.equipCrafted(prototype()),
            "An empty custom slot or an item without a saved grip cannot equip");
    auto item=tool();
    require(weapons.equipCrafted(item) && weapons.slot()==viewer::craftedSlot && weapons.craftedItem() &&
            weapons.craftedItem()->id()==item.id() && viewer::directionalMeleeSlot(weapons.slot()),
            "A crafted item must equip even without the prototype melee skills");
    weapons.trigger(true); weapons.directionalMelee().drag({-40,0});
    require(weapons.directionalMelee().update(1),"Custom equipment must accept the ordinary directional swing input");
    weapons.synchronizeCrafted(&item);
    require(weapons.craftedMelee().startedAt()==1 && weapons.status().find(item.inventory().name)!=std::string::npos,
            "Replicating an equipped definition must retain the active swing and item name");
    require(weapons.equip(viewer::handlingSlot) && weapons.craftedItem() && weapons.equip(viewer::craftedSlot),
            "Changing equipment must retain the custom held slot");
    weapons.clearCrafted();
    require(!weapons.craftedItem() && weapons.slot()==viewer::handlingSlot && !weapons.equip(viewer::craftedSlot),
            "Dropping a custom item must clear ownership and return to object handling");

    auto heavyModel=item.inventory().model; heavyModel.massKg=30;
    const auto heavy=item.withCrafting(heavyModel,item.grips());
    const auto lightRate=viewer::craftedSwingProperties(item).playbackRate;
    const auto heavyRate=viewer::craftedSwingProperties(heavy).playbackRate;
    require(heavyRate<lightRate && weapons.equipCrafted(heavy),"A heavier crafted tool must equip with a slower swing");
    weapons.trigger(false); weapons.trigger(true); weapons.craftedMelee().drag({-40,0});
    require(weapons.craftedMelee().update(10) && weapons.craftedMelee().playbackRate()==heavyRate,
            "Equipping a crafted tool must apply its geometry-dependent swing speed");
    weapons.synchronizeCrafted(&heavy);
    require(weapons.craftedMelee().startedAt()==10 && weapons.craftedMelee().playbackRate()==heavyRate,
            "Repeated equipped snapshots must preserve the active crafted swing speed");
    auto farGrips=heavy.grips(); farGrips.front().position.y=-1;
    const auto endHeld=heavy.withCrafting(heavyModel,farGrips);
    require(viewer::craftedSwingProperties(endHeld).playbackRate<heavyRate && weapons.equipCrafted(endHeld),
            "Moving the saved grip farther from the same tool's mass must reduce swing speed");
    weapons.trigger(false); weapons.trigger(true); weapons.craftedMelee().drag({-40,0});
    require(weapons.craftedMelee().update(20) && weapons.craftedMelee().playbackRate()<heavyRate,
            "Re-equipping with a different grip must apply its new swing speed");
    weapons.setMeleeStrength(.5f); weapons.secondaryTrigger(true,30);
    require(weapons.craftedMelee().update(30) && weapons.craftedMelee().pose(30).attack==viewer::MeleeAttack::Thrust,
            "Secondary input must dispatch to the equipped crafted item's thrust");
    const float weakRate=weapons.craftedMelee().playbackRate();
    weapons.setMeleeStrength(2.f);
    require(weapons.craftedMelee().playbackRate()==weakRate,
            "Updating muscle attributes must preserve an active thrust's speed");
    weapons.secondaryTrigger(false,32); weapons.secondaryTrigger(true,32);
    require(weapons.craftedMelee().update(32) && weapons.craftedMelee().playbackRate()>weakRate,
            "The next crafted thrust must use the stronger upper-body attribute");
}
viewer::Item spear(std::optional<float> damage=.2f) {
    viewer::ItemModelConfig model; model.massKg=1.25f;
    viewer::ItemModelPart shaft;
    shaft.name="spear shaft"; shaft.material="wood"; shaft.massKg=1.25f;
    shaft.center={0,.6f,0}; shaft.size={.025f,1.2f,.025f}; model.parts.push_back(shaft);
    return prototype(damage).withCrafting(model,{viewer::modelYMeleeGrip()});
}
viewer::ZombieLayer thrustTargets() {
    auto zombies=bodies(); zombies.instances.resize(3);
    for (std::size_t id=0;id<zombies.instances.size();++id) {
        auto& instance=zombies.instances[id];
        const glm::vec3 position=id==0 ? glm::vec3(0,0,-1.9f) :
            id==1 ? glm::vec3(1,0,-1.9f) : glm::vec3(0,0,-2.1f);
        instance.restRoot=instance.restTransform=instance.transform=glm::translate(glm::mat4(1),position);
    }
    zombies.rebuildSpatialIndex(); return zombies;
}
void thrustContacts() {
    float contact=-1;
    const auto item=spear();
    for (const bool blocked:{false,true}) for (const bool coarse:{false,true}) {
        auto scene=wall();
        for (auto& vertex:scene.primitives.front().vertices) vertex.position.z=-1.55f;
        const viewer::CollisionWorld world(blocked ? scene : viewer::Model{});
        auto zombies=thrustTargets(); viewer::SwordMelee thrust; viewer::CraftedCombat combat;
        const float rate=viewer::meleeThrustPlaybackRate(item.inventory().model.massKg);
        thrust.setThrustPlaybackRate(rate); thrust.thrust(true);
        require(thrust.update(1),"A spear thrust must start without dragging");
        const double windup=1+viewer::swordWindupSeconds*.5/rate;
        combat.update(thrust,item,eye(),windup,windup,world,&zombies,nullptr);
        require(!zombies.damage().injury(0),"A spear must not damage targets while drawing back");
        if (coarse) combat.update(thrust,item,eye(),1+1/rate,1+1/rate,world,&zombies,nullptr);
        else for (int step=1;step<=120;++step)
            combat.update(thrust,item,eye(),1+step/(180.*rate),1+step/(180.*rate),world,&zombies,nullptr);
        const auto pose=thrust.pose(1+.3/rate);
        require(pose.stoppedElapsed>=viewer::swordWindupSeconds,
                "The forward spear volume must stop at its first solid contact");
        require(!zombies.damage().injury(1) && !zombies.damage().injury(2),
                "A narrow thrust must miss side targets and stop before a second target");
        const auto* injury=zombies.damage().injury(0);
        require(blocked ? !injury : injury && std::abs(injury->health-.8f)<1e-6f,
                "A spear must hit the frontal target once and stop against an earlier wall");
        combat.update(thrust,item,eye(),1+2/rate,1+2/rate,world,&zombies,nullptr);
        require(combat.hitEvents()==(blocked ? 0u : 1u),
                "Recovery must not replay a thrust contact or create damage behind a wall");
        if (!blocked) {
            if (contact<0) contact=pose.stoppedElapsed;
            else require(std::abs(contact-pose.stoppedElapsed)<.003f,
                    "Thrust contact timing must survive a frame stall without changing the hit");
        }
    }
    const auto physical=spear(std::nullopt);
    const viewer::CollisionWorld world(viewer::Model{});
    float weakDamage=0;
    for (const float strength:{.5f,2.f}) {
        auto zombies=thrustTargets(); viewer::SwordMelee thrust; viewer::CraftedCombat combat;
        const float rate=viewer::meleeThrustPlaybackRate(physical.inventory().model.massKg,strength);
        thrust.setThrustPlaybackRate(rate); thrust.thrust(true); thrust.update(1);
        combat.update(thrust,physical,eye(),1+1/rate,1+1/rate,world,&zombies,nullptr);
        const auto* injury=zombies.damage().injury(0);
        require(injury && injury->health<1 && injury->health>0,
                "A physical spear thrust must apply finite, nonzero contact energy damage");
        const float damage=1-injury->health;
        if (strength<1) weakDamage=damage;
        else require(damage>weakDamage,
                "A stronger player must deliver more damage through the actual spear collision");
    }
    auto zombies=thrustTargets();
    zombies.instances[0].restRoot=zombies.instances[0].restTransform=zombies.instances[0].transform=
        glm::translate(glm::mat4(1),{0,0,-1.2f});
    zombies.rebuildSpatialIndex();
    viewer::SwordMelee thrust; viewer::CraftedCombat combat;
    thrust.thrust(true); thrust.update(1);
    combat.update(thrust,item,eye(),2,2,world,&zombies,nullptr);
    require(!zombies.damage().injury(0) && zombies.damage().injury(2),
            "A spear already inside one actor must exclude that actor while still hitting a later target");
    zombies.instances[0].restRoot=zombies.instances[0].restTransform=zombies.instances[0].transform=
        glm::translate(glm::mat4(1),{0,0,-1.9f});
    zombies.instances[2].restRoot=zombies.instances[2].restTransform=zombies.instances[2].transform=
        glm::translate(glm::mat4(1),{3,0,-2.1f});
    zombies.rebuildSpatialIndex();
    thrust.thrust(false); thrust.thrust(true); thrust.update(3);
    combat.update(thrust,item,eye(),4,4,world,&zombies,nullptr);
    require(zombies.damage().injury(0),
            "An initial-overlap exclusion must reset when the next thrust starts");
}
void stoppedCuts() {
    float reference=-1;
    const auto camera=eye();
    const viewer::CollisionWorld world(viewer::Model{});
    for (const float mass:{.3f,30.f}) for (const bool coarse:{true,false}) {
        auto model=tool().inventory().model; model.massKg=mass;
        const auto item=tool().withCrafting(model,tool().grips());
        const float rate=viewer::craftedSwingProperties(item).playbackRate;
        auto zombies=bodies(); viewer::SwordMelee swing; viewer::CraftedCombat combat;
        swing.setPlaybackRate(rate);
        swing.trigger(true); swing.drag({-40,0}); require(swing.update(1),"Custom cut did not start");
        const double windup=1+.5*viewer::swordWindupSeconds/rate;
        combat.update(swing,item,camera,windup,windup,world,&zombies,nullptr);
        require(!zombies.damage().injury(0),"A slower crafted swing must not damage actors before its scaled windup");
        require(combat.hitEvents()==0,"Windup must not publish a landed melee contact");
        if (coarse) combat.update(swing,item,camera,1+1/rate,1+1/rate,world,&zombies,nullptr);
        else for (int step=6;step<=60;++step)
            combat.update(swing,item,camera,1+step/(120.*rate),1+step/(120.*rate),world,&zombies,nullptr);
        const auto pose=swing.pose(1+.3/rate);
        require(pose.stoppedElapsed>=viewer::swordWindupSeconds && pose.stoppedElapsed<.3f,
                "The actual crafted volume must stop at its first contact even through a frame stall");
        require(zombies.damage().injury(0) && std::abs(zombies.damage().injury(0)->health-.8f)<1e-6f &&
                !zombies.damage().injury(1),"One crafted swing must damage the first body once and stop");
        combat.update(swing,item,camera,1+2/rate,1+2/rate,world,&zombies,nullptr);
        require(combat.hitEvents()==1,"A stopped crafted cut must publish one contact without replaying it during recovery");
        require(std::abs(zombies.damage().injury(0)->health-.8f)<1e-6f && !zombies.damage().injury(1),
                "A stopped crafted cut must not continue damaging during recovery");
        if (reference<0) reference=pose.stoppedElapsed;
        else require(std::abs(reference-pose.stoppedElapsed)<.003f,
                "Crafted contacts must be independent of swing speed and update cadence");
    }
    auto zombies=bodies(); viewer::SwordMelee swing; viewer::CraftedCombat combat;
    swing.trigger(true); swing.drag({-40,0}); swing.update(1);
    combat.update(swing,tool(true),camera,2,2,world,&zombies,nullptr);
    require(!zombies.damage().injury(0) && !zombies.damage().injury(1) && swing.pose(1.3).stoppedElapsed<0,
            "A tiny crafted object must not inherit the axe collider or reach");
}
void worldAndDogs() {
    const auto item=tool(); const auto camera=eye();
    for (const bool blocked:{false,true}) {
        viewer::DogLayer dogs;
        auto& asset=dogs.assets.emplace_back(); auto& mesh=asset.model.primitives.emplace_back();
        for (const glm::vec3 point:{glm::vec3(-.5f,0,0),{.5f,0,0},{.5f,2,0},{-.5f,2,0}}) {
            viewer::Vertex vertex; vertex.position=point; mesh.vertices.push_back(vertex);
        }
        mesh.indices={0,1,2,0,2,3}; asset.animation.resize(1);
        dogs.assetBounds.push_back({{-.5f,0,-.01f},{.5f,2,.01f}}); dogs.instances.resize(1);
        dogs.instances[0].root=dogs.instances[0].transform=glm::translate(glm::mat4(1),{0,0,-1});
        dogs.rebuildSpatialIndex();
        const viewer::CollisionWorld world(blocked ? wall() : viewer::Model{});
        viewer::SwordMelee swing; viewer::CraftedCombat combat;
        swing.trigger(true); swing.drag({-40,0}); swing.update(1);
        combat.update(swing,item,camera,2,2,world,nullptr,&dogs);
        require(std::abs(dogs.instances[0].health-(blocked ? 1.f : .8f))<1e-6f,
                "Crafted parts must hit a dog once and respect world occlusion");
        if (blocked) require(swing.pose(1.3).stoppedElapsed>=viewer::swordWindupSeconds,
                "A solid wall must stop the crafted volume even without an actor contact");
    }
    const viewer::CollisionWorld world(viewer::Model{}); auto zombies=bodies();
    viewer::SwordMelee swing; viewer::CraftedCombat combat;
    swing.trigger(true); swing.drag({-40,0}); swing.update(1); swing.cancel();
    combat.update(swing,item,camera,2,2,world,&zombies,nullptr);
    require(!zombies.damage().injury(0) && swing.pose(1.3).stoppedElapsed<0,
            "Cancelling a custom swing must prevent later damage");
}
float stickDamage(float radius, std::optional<float> damage = std::nullopt, bool coarse = true,
                  float rateScale = 1) {
    viewer::ItemModelConfig model; model.massKg=2;
    viewer::ItemModelPart stick;
    stick.name="stick"; stick.material="wood"; stick.size={.04f,1,.04f};
    stick.center={0,.5f,0}; stick.massKg=2; model.parts.push_back(stick);
    const auto item=prototype(damage).withCrafting(model,{viewer::modelYMeleeGrip()});
    viewer::DogLayer dogs;
    auto& asset=dogs.assets.emplace_back(); auto& mesh=asset.model.primitives.emplace_back();
    const float z=-.72f-radius;
    for (const glm::vec3 point:{glm::vec3(0,1.2f,z-.02f),{0,1.7f,z-.02f},
                                {0,1.7f,z+.02f},{0,1.2f,z+.02f}}) {
        viewer::Vertex vertex; vertex.position=point; mesh.vertices.push_back(vertex);
    }
    mesh.indices={0,1,2,0,2,3}; asset.animation.resize(1);
    dogs.assetBounds.push_back({{-.001f,1.2f,z-.02f},{.001f,1.7f,z+.02f}});
    dogs.instances.resize(1); dogs.rebuildSpatialIndex();
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::SwordMelee swing; viewer::CraftedCombat combat;
    const float rate=viewer::craftedSwingProperties(item).playbackRate*rateScale;
    swing.setPlaybackRate(rate); swing.trigger(true); swing.drag({-40,0});
    require(swing.update(1),"Blunt stick swing did not start");
    if (coarse) combat.update(swing,item,eye(),1+1/rate,1+1/rate,world,nullptr,&dogs);
    else for (int step=1;step<=60;++step)
        combat.update(swing,item,eye(),1+step/(120.*rate),1+step/(120.*rate),world,nullptr,&dogs);
    require(swing.pose(1+.3/rate).stoppedElapsed>=viewer::swordWindupSeconds,
        "Both mid-stick and tip contacts must hit and stop the actual crafted volume");
    return 1-dogs.instances[0].health;
}
void physicalDamage() {
    const float middle=stickDamage(.45f),tip=stickDamage(.95f);
    require(middle>0 && tip>middle,
        "An unconfigured stick must damage more at its fast tip than at its midpoint");
    require(std::abs(stickDamage(.95f,std::nullopt,false)-tip)<.002f,
        "Blunt impact damage must be independent of update cadence");
    require(stickDamage(.95f,std::nullopt,true,.5f)<tip,
        "A slower actual swing must deal less damage even with the same mass and contact point");
    require(std::abs(stickDamage(.45f,.137f)-.137f)<1e-6f &&
            std::abs(stickDamage(.95f,.137f)-.137f)<1e-6f,
        "An explicitly configured damage value must override the physical model at every contact point");
    require(stickDamage(.95f,0.f)==0,
        "An explicit zero damage value must disable damage without bypassing contact stopping");
}
void relativeVelocity() {
    const auto item=prototype(std::nullopt).withCrafting(tool().inventory().model,tool().grips());
    const float rate=viewer::craftedSwingProperties(item).playbackRate;
    const viewer::CollisionWorld world(viewer::Model{});
    const auto damage=[&](glm::vec3 playerVelocity,glm::vec3 targetVelocity) {
        auto zombies=bodies(); zombies.instances.resize(1); zombies.rebuildSpatialIndex();
        zombies.instances[0].locomotionVelocity=targetVelocity;
        viewer::SwordMelee swing; viewer::CraftedCombat combat;
        swing.setPlaybackRate(rate); swing.trigger(true); swing.drag({-40,0});
        require(swing.update(1),"Relative-velocity fixture must start its physical crafted cut");
        combat.update(swing,item,eye(),1+1/rate,1+1/rate,world,&zombies,nullptr,playerVelocity);
        const auto* injury=zombies.damage().injury(0);
        require(injury && injury->health>0 && injury->health<1 && !zombies.instances[0].ragdoll &&
                swing.pose(1+.3/rate).stoppedElapsed>=viewer::swordWindupSeconds,
            "Relative-velocity comparisons must use a real, stopped, nonlethal zombie contact");
        return 1-injury->health;
    };
    // This leftward cut first contacts the target from +X. Keep the same
    // contact geometry while changing only the measured locomotion velocities.
    const float stationary=damage({},{});
    const float approaching=damage({},{1,0,0}),receding=damage({},{-1,0,0});
    require(approaching>stationary && stationary>receding,
        "A zombie moving toward the strike must take more damage and one moving away must take less");
    const glm::vec3 sharedVelocity(.8f,0,-.3f);
    require(std::abs(damage(sharedVelocity,sharedVelocity)-stationary)<1e-6f,
        "Matching player and zombie translation must cancel while preserving rotational swing damage");
    require(std::abs(damage({-1,0,0},{})-approaching)<1e-6f &&
            std::abs(damage({1,0,0},{})-receding)<1e-6f,
        "Equivalent player-relative-to-zombie velocities must produce the same contact damage");
}
}
int main() {
    try {
        geometry(); equipment(); thrustContacts(); stoppedCuts(); worldAndDogs(); physicalDamage(); relativeVelocity();
        std::cout<<"Crafted grip geometry, equipment and actual-volume combat checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
