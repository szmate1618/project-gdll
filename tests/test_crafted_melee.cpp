#include "loadout_ids.hpp"
#include "action_selection.hpp"
#include "crafted_combat.hpp"
#include "crafted_melee_geometry.hpp"
#include "crafted_swing.hpp"
#include "collision_world.hpp"
#include "dog_layer.hpp"
#include "fps_controller.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "melee_sweep.hpp"
#include "melee_grip.hpp"
#include "melee_thrust.hpp"
#include "player_exertion.hpp"
#include "sword_fixture.hpp"
#include "vehicle_layer.hpp"
#include "weapon_switch.hpp"
#include "weapons.hpp"
#include "zombie_layer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Item prototype(std::optional<float> damage = .2f) {
    viewer::ItemInventoryConfig config;
    config.name="Test crafted tool"; config.type="equipment"; config.width=config.height=1;
    config.meleeDamage=damage;
    return viewer::Item("custom_tool",config,{}, {"wood","crafting"}).withId(1);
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
    part.bladeEdges.push_back({glm::vec3(.2f,-.4f,0),glm::vec3(.05f,.4f,0)});
    part.thrustPoint=glm::vec3(0,.4f,0);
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
    require(glm::distance(glm::vec3(transform*glm::vec4(parts[0].solid[0],1)),bottom)<1e-6f &&
            glm::distance(glm::vec3(transform*glm::vec4(parts[0].solid[4],1)),top)<1e-6f,
            "Sweeps must retain each part rotation and both frustum footprints");
    const auto& edge=parts[0].bladeEdges.at(0);
    const auto& hull=parts[0].solid;
    require(glm::distance(edge[0],(hull[1]+hull[2])*.5f)<1e-6f &&
            glm::distance(edge[1],(hull[5]+hull[6])*.5f)<1e-6f && parts[0].thrustPoint &&
            glm::distance(*parts[0].thrustPoint,(hull[4]+hull[6])*.5f)<1e-6f,
            "The edge and thrust point must rotate with the same frustum and saved palm");
    model=tool().inventory().model;
    for (std::size_t index=0;index<model.parts.size();++index) {
        model.parts[index].size=glm::vec3(.1f);
        model.parts[index].center={index ? 1.f : -1.f,0,0};
    }
    const auto separated=viewer::craftedMeleeParts(prototype().withCrafting(model,{{}}));
    const glm::vec3 center(0);
    const auto target=viewer::meleeCollider(&center,1,.1f,glm::dmat4(1));
    for (const auto& shape:separated)
        require(!viewer::castMeleeShape(viewer::meleeSweep(shape.solid.data(),8,glm::mat4(1),glm::mat4(1)),target),
                "Separate model parts must preserve empty space rather than fill one bounding box");
}
bool equipTool(viewer::Weapons& weapons, const viewer::Item& item) {
    static const auto storage = viewer::loadStorageLoadout(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage");
    viewer::PlayerInventory inventory(storage,{});
    return inventory.insert(item,0,{viewer::backpackStorageReference(storage.backpack->id),0,0}) &&
        weapons.equipCrafted(inventory,item.id());
}
void equipment() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",false);
    require(!weapons.equip(viewer::craftedSlot) && !equipTool(weapons,prototype()),
            "An empty custom slot or an item without a saved grip cannot equip");
    auto item=tool();
    require(equipTool(weapons,item) && weapons.slot()==viewer::craftedSlot && weapons.craftedItem() &&
            weapons.craftedItem()->id()==item.id() && viewer::directionalMeleeSlot(weapons.slot()),
            "A crafted item must equip even without the prototype melee skills");
    weapons.trigger(true); weapons.directionalMelee().drag({-40,0});
    require(weapons.directionalMelee().update(1),"Custom equipment must accept the ordinary directional swing input");
    weapons.synchronizeCrafted(item);
    require(weapons.craftedMelee().startedAt()==1 && weapons.status().find(item.inventory().name)!=std::string::npos,
            "Replicating an equipped definition must retain the active swing and item name");
    require(weapons.equip(viewer::handlingSlot) && !weapons.craftedItem() && !weapons.equip(viewer::craftedSlot) &&
            equipTool(weapons,item), "Changing equipment must release the combat model until drawn from storage");
    weapons.syncAmmo(viewer::PlayerInventory(viewer::loadStorageLoadout(root/"storage"),{}));
    require(!weapons.craftedItem() && weapons.slot()==viewer::handlingSlot && !weapons.equip(viewer::craftedSlot),
            "Dropping a custom item must clear ownership and return to object handling");

    auto heavyModel=item.inventory().model; heavyModel.massKg=30;
    const auto heavy=item.withCrafting(heavyModel,item.grips());
    const auto lightRate=viewer::craftedSwingProperties(item).playbackRate;
    const auto heavyRate=viewer::craftedSwingProperties(heavy).playbackRate;
    require(heavyRate<lightRate && equipTool(weapons,heavy),"A heavier crafted tool must equip with a slower swing");
    weapons.trigger(false); weapons.trigger(true); weapons.craftedMelee().drag({-40,0});
    require(weapons.craftedMelee().update(10) && weapons.craftedMelee().playbackRate()==heavyRate,
            "Equipping a crafted tool must apply its geometry-dependent swing speed");
    weapons.synchronizeCrafted(heavy);
    viewer::SwordMelee preview;
    preview.trigger(true); preview.drag({-40,0});
    preview.copyPlaybackRatesFrom(weapons.directionalMelee());
    require(preview.update(10) && preview.playbackRate()==heavyRate,
            "Updating predicted rates must retain the local swing gesture");
    weapons.setMeleeStrength(.5f);
    preview.copyPlaybackRatesFrom(weapons.directionalMelee());
    require(weapons.craftedMelee().startedAt()==10 && weapons.craftedMelee().playbackRate()==heavyRate &&
            preview.playbackRate()==heavyRate,
            "Equipment and strength updates must preserve the active crafted swing speed");
    weapons.craftedMelee().drag({-40,0});
    preview.drag({-40,0});
    require(weapons.craftedMelee().update(15) &&
            preview.update(15) && preview.playbackRate()==weapons.craftedMelee().playbackRate() &&
            std::abs(weapons.craftedMelee().playbackRate()-heavyRate*.8660254f)<1e-6f,
            "The next swing must pick up a strength change without re-equipping");
    auto farGrips=heavy.grips(); farGrips.front().position.y=-1;
    const auto endHeld=heavy.withCrafting(heavyModel,farGrips);
    require(viewer::craftedSwingProperties(endHeld).playbackRate<heavyRate && equipTool(weapons,endHeld),
            "Moving the saved grip farther from the same tool's mass must reduce swing speed");
    weapons.trigger(false); weapons.trigger(true); weapons.craftedMelee().drag({-40,0});
    require(weapons.craftedMelee().update(20) &&
            std::abs(weapons.craftedMelee().playbackRate()-viewer::craftedSwingProperties(endHeld).playbackRate*.8660254f)<1e-6f,
            "Regripping must apply the wielder's current strength to the new inertia");
    weapons.setMeleeStrength(.5f); weapons.secondaryTrigger(true,30);
    preview.copyPlaybackRatesFrom(weapons.directionalMelee());
    preview.thrust(true);
    require(weapons.craftedMelee().update(30) && weapons.craftedMelee().pose(30).attack==viewer::MeleeAttack::Thrust,
            "Secondary input must dispatch to the equipped crafted item's thrust");
    const float weakRate=weapons.craftedMelee().playbackRate();
    require(preview.update(30) && preview.playbackRate()==weakRate,
            "Local thrust prediction must use the same strength and mass as the equipped item");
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
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml");
    require(equipTool(weapons,physical),"The physical spear must equip");
    float baseDamage=0;
    for (const float strength:{1.f,.5f,2.f}) {
        auto zombies=thrustTargets(); viewer::CraftedCombat combat;
        weapons.setMeleeStrength(strength);
        auto& thrust=weapons.craftedMelee();
        thrust.thrust(true);
        require(thrust.update(1),"The physical spear must thrust");
        const float rate=thrust.playbackRate();
        combat.update(thrust,physical,eye(),1+1/rate,1+1/rate,world,&zombies,nullptr);
        const auto* injury=zombies.damage().injury(0);
        require(injury && injury->health<1 && injury->health>0,
                "A physical spear thrust must apply finite, nonzero contact energy damage");
        const float damage=1-injury->health;
        if (strength==1) baseDamage=damage;
        else require(std::abs(damage-baseDamage*(strength<1 ? .75f : 1.5f))<1e-5f,
                "The actual spear collision must scale once with the available work");
        thrust.thrust(false);
        thrust.cancel();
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
void effortAndRecovery() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml");
    const auto item=tool();
    const auto start=[&](const viewer::Item& weapon,bool thrust,const viewer::PlayerExertion& state) {
        require(equipTool(weapons,weapon),"Effort fixture could not equip tool");
        viewer::SwordMelee gesture;
        gesture.copyPlaybackRatesFrom(weapons.craftedMelee());
        if (thrust) gesture.thrust(true);
        else { gesture.trigger(true); gesture.drag({-40,0}); }
        const auto cost=weapons.updateCraftedAttack(gesture,1,1,state,42);
        require(cost>0 && cost<.25f,"A committed attack must cost finite stamina before any contact");
        const auto pose=gesture.pose(1);
        gesture.drag({30,0});
        require(weapons.updateCraftedAttack(gesture,1.01,1,{},43)==0 &&
                gesture.playbackRate()==pose.playbackRate && gesture.pose(1.01).direction==pose.direction,
                "Another input during recovery must preserve speed and aim and cost nothing");
        return std::pair{cost,pose};
    };
    auto otherGrip=item.grips(); otherGrip.front().position.y=-1;
    const auto longTool=item.withCrafting(item.inventory().model,otherGrip);
    const auto [swingCost,swing]=start(item,false,{});
    const auto [thrustCost,thrust]=start(item,true,{});
    require(swingCost>thrustCost && start(longTool,false,{}).first>swingCost &&
            start(longTool,true,{}).first==thrustCost,
            "A longer lever must increase rotational effort only");
    auto model=item.inventory().model;
    model.massKg=500;
    const auto heavy=item.withCrafting(model,item.grips());
    require(start(heavy,true,{}).first>thrustCost && start(heavy,false,{}).first>swingCost,
            "An extreme load must cost more than a light improvised weapon");
    viewer::ItemId nextId = item.id() + 1;
    const auto held=[&](const char* id,float y) {
        const auto tool=viewer::loadItem(root/"storage/items",id);
        return tool.withCrafting(tool.inventory().model,{viewer::modelYMeleeGrip({0,y,0})}).withId(nextId++);
    };
    const auto sword=held("arming_sword",0);
    const auto [lightCost,light]=start(held("hunting_knife",-.06f),false,{});
    const auto [mediumCost,medium]=start(sword,false,{});
    const auto [heavyCost,slow]=start(held("reference_axe",0),false,{});
    require(lightCost<mediumCost && mediumCost<heavyCost &&
            light.playbackRate>medium.playbackRate && medium.playbackRate>slow.playbackRate,
            "The lighter catalog builds should sustain quicker, less tiring cuts");
    viewer::PlayerExertion repeated;
    for (int i=0;i<20;++i)
        repeated.spendCombatStamina(start(sword,false,repeated).first);
    require(repeated.stamina==0 && repeated.strain>0 &&
            start(sword,false,repeated).second.playbackRate<medium.playbackRate,
            "Attacks without recovery must continue at a slower pace after stamina runs out");
    viewer::PlayerExertion tired;
    tired.stamina=thrustCost*.5f;
    tired.spendCombatStamina(thrustCost);
    require(tired.stamina==0 && std::abs(tired.strain-.2f*thrustCost)<1e-6f,
            "Only the unfunded half of the attack should add strain");
    for (const bool stab:{false,true}) {
        auto [cost,pose]=start(item,stab,tired);
        const auto fresh=stab ? thrust : swing;
        require(cost==(stab ? thrustCost : swingCost) && pose.playbackRate<fresh.playbackRate &&
                glm::distance(pose.direction,fresh.direction)>.001f,
                "Fatigue must slow and deflect both strikes without discounting a miss");
        pose.elapsed=viewer::swordWindupSeconds+.5f*viewer::swordCutSeconds;
        const auto motion=viewer::sampleMeleeAttack(pose,pose.playbackRate);
        require(glm::distance(glm::vec3(motion.transform[3]),glm::vec3(viewer::swordTransform(pose)[3]))<1e-5f,
                "Displayed and physical strikes must use the same fatigued direction");
        if (stab) require(std::abs(motion.gripVelocity.x)>.001f,
                         "The deflected thrust velocity must turn with the point");
    }
}
void physicalPointDamage() {
    const auto base=spear(std::nullopt);
    const viewer::CollisionWorld world(viewer::Model{});
    const auto damage=[&](std::optional<glm::vec3> tip,bool square=true) {
        auto model=base.inventory().model;
        model.parts.front().thrustPoint=tip;
        auto weapon=base.withCrafting(model,base.grips());
        auto zombies=thrustTargets();
        if (square) {
            zombies.assets[0].skeleton.push_back({"torso"});
            zombies.capsuleAssets.emplace_back().capsules.push_back({0,{0,1.3f,0},{0,1.6f,0},.07f,false});
            zombies.rebuildSpatialIndex();
        }
        viewer::SwordMelee thrust;
        thrust.setThrustPlaybackRate(viewer::meleeThrustPlaybackRate(model.massKg));
        thrust.thrust(true); thrust.update(1);
        viewer::CraftedCombat combat;
        combat.update(thrust,weapon,eye(),2,2,world,&zombies,nullptr);
        const auto* injury=zombies.damage().injury(0);
        require(injury && !zombies.damage().injury(1) && combat.hitEvents()==1,"Point fixture missed");
        return 1-injury->health;
    };
    const float blunt=damage({});
    require(damage(glm::vec3(0,.6f,0))>blunt*2 && damage(glm::vec3(0,.5f,0))==blunt,
            "A thrust needs a point on the actual contacting cap to increase damage");
    // On the rounded fallback body the lower corner touches first. The
    // centre of this flat cap never meets the skin even at full extension.
    require(damage(glm::vec3(0,.6f,0),false)==damage({},false),
            "A glancing corner must not inherit the centre point's damage");
}
void armingSwordContacts() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory=viewer::loadPlayerInventory(root);
    require(inventory.assignShortcut(9,loadoutId("arming_sword")),"The starter sword must be assignable to the hotbar");
    const auto shortcut=viewer::actionShortcuts(inventory)[9];
    require(shortcut.equipment==viewer::craftedSlot,"The Arming Sword must use crafted melee");
    const viewer::CollisionWorld world(viewer::Model{});
    for (const bool thrust:{false,true}) for (const bool removeFirst:{false,true}) {
        viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
        viewer::WeaponSwitch draw;
        require(draw.begin(weapons,inventory,*shortcut.equipment,0,shortcut.item) &&
                draw.update(weapons,inventory,10) && weapons.craftedItem(),
                "The sword must equip from its scabbard without a manual grip edit");
        auto zombies=bodies();
        // Separate torso capsules. Removing the first must leave the other within reach.
        zombies.assets[0].skeleton.push_back({"torso"});
        zombies.capsuleAssets.emplace_back().capsules.push_back({0,{0,1.3f,0},{0,1.6f,0},.07f,false});
        if (thrust) for (std::size_t n=0;n<2;++n) {
            auto& target=zombies.instances[n];
            target.restRoot=target.restTransform=target.transform=
                glm::translate(glm::mat4(1),{0,0,n==0 ? -1.42f : -1.62f});
        }
        zombies.instances[0].removed=removeFirst;
        zombies.rebuildSpatialIndex();
        auto& swing=weapons.directionalMelee();
        if (thrust) weapons.secondaryTrigger(true,11);
        else { weapons.trigger(true); swing.drag({-40,0}); }
        require(swing.update(11),"The Arming Sword must accept swing and thrust input");
        viewer::CraftedCombat combat;
        const auto rate=swing.playbackRate();
        const double end=11+1/rate;
        combat.update(swing,*weapons.craftedItem(),eye(),end,end,world,&zombies,nullptr);
        combat.update(swing,*weapons.craftedItem(),eye(),end+1,end+1,world,&zombies,nullptr);
        const auto* injury=zombies.damage().injury(removeFirst ? 1 : 0);
        require(injury && injury->health<1 && combat.hitEvents()==1 &&
                swing.pose(11+.3/rate).stoppedElapsed>=viewer::swordWindupSeconds &&
                !zombies.damage().injury(removeFirst ? 0 : 1),
                thrust ? "The Arming Sword thrust must stop at the first zombie" :
                         "The Arming Sword swing must stop at the first zombie");
    }
}
// A single exposed shoulder at swing height. Its torso is farther left, so
// the same right-to-left swing can meet the joint at any chosen grip distance.
void shoulderStrike(const viewer::Item& item,float reach,bool sever,bool thrust=false,float rate=1,
                    float skinDepth=0,float alongBlade=0) {
    auto zombies=sword_fixture::population();
    zombies.dismembermentAssets[0].joints.resize(1);
    zombies.dismembermentAssets[0].meshes.resize(1);
    if (skinDepth>0) {
        const auto& shoulder=zombies.dismembermentAssets[0].joints.front();
        zombies.capsuleAssets[0].capsules.push_back({shoulder.bone,{0,-.02f,alongBlade},{0,.02f,alongBlade},
            shoulder.radius+skinDepth,false});
    }
    auto& target=zombies.instances[0];
    target.restRoot=target.restTransform=target.transform=
        glm::translate(glm::mat4(1),{-.24f,0,-reach}) *
        glm::rotate(glm::mat4(1),glm::radians(180.f),glm::vec3(0,1,0));
    zombies.rebuildSpatialIndex();
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::SwordMelee swing;
    viewer::CraftedCombat combat;
    if (thrust) swing.thrust(true);
    else { swing.setPlaybackRate(rate); swing.trigger(true); swing.drag({-40,0}); }
    require(swing.update(1),"Shoulder strike did not start");
    const double end=1+1/swing.playbackRate();
    combat.update(swing,item,eye(),end,end,world,&zombies,nullptr);
    combat.update(swing,item,eye(),end+1,end+1,world,&zombies,nullptr);
    require(combat.hitEvents()==1 && swing.pose(1+.3/swing.playbackRate()).stoppedElapsed>=viewer::swordWindupSeconds,
            "A joint contact must stop the crafted weapon and report just one hit");
    if (sever) {
        require(target.severedJoint==0 && target.ragdoll && !zombies.damage().injury(0),
                "A blade swing hitting an exposed joint must kill a healthy zombie immediately");
    } else {
        require(!target.ragdoll && target.severedJoint==-1,
                "A blunt part, thrust or harmless weapon must not sever the shoulder");
        const auto* injury=zombies.damage().injury(0);
        require(item.inventory().meleeDamage==0.f ? !injury : injury && injury->health<1,
                "A blunt joint contact must still apply ordinary damage unless explicitly disabled");
    }
}

void bladeContacts() {
    const auto sword=viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/items","arming_sword");
    shoulderStrike(sword,.72f,false); // handle
    shoulderStrike(sword,.81f,false); // guard
    shoulderStrike(sword,1.22f,true); // long blade
    shoulderStrike(sword,1.62f,true); // sharpened side of the taper
    shoulderStrike(sword,1.42f,false,true);
    shoulderStrike(sword,1.22f,true,false,.02f);
    // Shipped rigs have skin capsules outside the joint spheres.
    shoulderStrike(sword,1.22f,true,false,1,.04f);
    shoulderStrike(sword,1.22f,false,false,1,.06f);
    // A ray normal to this earlier patch of skin misses the shoulder by 12 cm.
    // The full line must still find the joint farther along the blade.
    shoulderStrike(sword,1.22f,true,false,1,.03f,.12f);
    shoulderStrike(sword,.81f,false,false,1,.04f);

    // Aim at the middle of each tool's sharpened length, with the grip on
    // the handle. This exercises the rotated cleaver bevel and the axe rim.
    const auto catalog=std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/items";
    for (const auto* id:{"reference_axe","cleaver","knife","paring_knife","utility_knife","hunting_knife","machete"}) {
        const auto tool=viewer::loadItem(catalog,id);
        const auto& model=tool.inventory().model;
        const auto grip=viewer::modelYMeleeGrip(model.parts.front().center);
        const auto edge=std::find_if(model.parts.begin(),model.parts.end(),[](const auto& p) { return !p.bladeEdges.empty(); });
        require(edge!=model.parts.end(),"A catalog cutting tool has no cutting edge");
        shoulderStrike(tool.withCrafting(model,{grip}),.72f+edge->center.y-grip.position.y,true);
    }

    // Set grip gives assembled parts generic names. An item tag or a name
    // alone must never confer the blade on a leading blunt component.
    viewer::ItemModelConfig model;
    viewer::ItemModelPart blade;
    blade.name="part_0"; blade.material="steel"; blade.tags={"blade"};
    blade.center={0,.5f,0}; blade.size={.03f,.25f,.02f};
    auto blunt=blade;
    blunt.name="blade"; blunt.tags.clear();
    blade.bladeEdges.push_back({glm::vec3(.015f,-.125f,0),glm::vec3(.015f,.125f,0)});
    model.parts={blade,blunt};
    const auto weapon=[&](float damage) {
        return prototype(damage).withTag("blade").withTag("bladed").withCrafting(model,{viewer::modelYMeleeGrip()});
    };
    for (const float x:{.12f,.02f,0.f,-.12f}) {
        model.parts[1].center.x=x;
        shoulderStrike(weapon(.1f),1.22f,x<0);
        std::reverse(model.parts.begin(),model.parts.end());
        shoulderStrike(weapon(.1f),1.22f,x<0);
        std::reverse(model.parts.begin(),model.parts.end());
    }
    shoulderStrike(weapon(0),1.22f,false);

    model.parts.resize(1);
    auto& part=model.parts.front();
    part.tags.clear();
    shoulderStrike(weapon(.1f),1.22f,true); // no part tag needed
    part.rotation=glm::angleAxis(glm::radians(180.f),glm::vec3(0,1,0));
    shoulderStrike(weapon(.1f),1.22f,false); // the blunt spine leads
    part.rotation={1,0,0,0};
    part.bladeEdges.front()[0].y=.09f;
    shoulderStrike(weapon(.1f),1.22f,false); // only the last 3.5 cm are sharp
    part.bladeEdges.clear();
    part.tags={"blade","piercing"};
    part.thrustPoint=glm::vec3(0,.125f,0);
    shoulderStrike(weapon(.1f),1.22f,false); // a point cannot cut on a swing
    shoulderStrike(weapon(.1f),1.22f,false,true);
}

void pointContacts() {
    const auto sword=viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/items","arming_sword");
    const viewer::CollisionWorld world(viewer::Model{});
    for (int placement=0;placement<3;++placement) {
        auto model=sword.inventory().model;
        auto& tip=model.parts.back();
        if (placement==1) tip.thrustPoint.reset();
        if (placement==2) tip.thrustPoint=glm::vec3(0,-.05f,0); // recessed by 10 cm
        const auto item=prototype(.05f).withCrafting(model,sword.grips());
        auto zombies=sword_fixture::population(0,-.18f);
        auto& asset=zombies.assets[0];
        const int head=asset.ragdollBones[std::size_t(viewer::RagdollPart::head)];
        auto& mesh=asset.model.primitives.emplace_back();
        auto& skin=asset.animation.emplace_back();
        for (auto point:{glm::vec3(-.06f,1.56f,.05f),{.06f,1.56f,.05f},{.06f,1.68f,.05f},{-.06f,1.68f,.05f}}) {
            viewer::Vertex vertex; vertex.position=point; mesh.vertices.push_back(vertex);
            viewer::SkinningVertex weights; weights.joints[0]=head; weights.weights[0]=1;
            skin.skinning.push_back(weights);
        }
        mesh.indices={0,1,2,0,2,3};
        zombies.capsuleAssets[0].capsules={{head,{0,-.05f,0},{0,.05f,0},.1f,true}};
        auto& target=zombies.instances.front();
        target.restRoot=target.restTransform=target.transform=glm::translate(glm::mat4(1),{0,-.18f,-1.5f});
        zombies.rebuildSpatialIndex();
        viewer::SwordMelee thrust; viewer::CraftedCombat combat;
        thrust.thrust(true); thrust.update(1);
        combat.update(thrust,item,eye(),2,2,world,&zombies,nullptr);
        const auto* injury=zombies.damage().injury(0);
        require(combat.hitEvents()==1 && injury && std::abs(injury->health-.90f)<1e-6f && target.severedJoint<0,
            "All three thrusts must stop and apply the same damage once");
        require(bool(zombies.wounds().find(0))==(placement==0),
            "Only the actual thrust point at the cap can puncture the surface");
        if (placement==0) {
            const glm::vec3 origin(0,1.44f,0), direction(0,0,-1);
            require(zombies.traceShot(0,target,origin,direction,2,nullptr) &&
                    !zombies.traceShot(0,target,origin,direction,2),
                "The first puncture must clear the target for bullets");
            thrust.thrust(false); thrust.thrust(true); thrust.update(3);
            combat.update(thrust,item,eye(),4,4,world,&zombies,nullptr);
            injury=zombies.damage().injury(0);
            require(combat.hitEvents()==2 && injury && std::abs(injury->health-.80f)<1e-6f &&
                    !zombies.traceShot(0,target,origin,direction,4),
                "A second thrust into the opening must deal normal damage and leave the bullet path clear");
        }
    }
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
                  float rateScale = 1, float edgeX = 0) {
    viewer::ItemModelConfig model; model.massKg=2;
    viewer::ItemModelPart stick;
    stick.name="stick"; stick.material="wood"; stick.size={.04f,1,.04f};
    stick.center={0,.5f,0}; stick.massKg=2;
    if (edgeX!=0) stick.bladeEdges.push_back({glm::vec3(edgeX,-.5f,0),glm::vec3(edgeX,.5f,0)});
    model.parts.push_back(stick);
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
    const float blade=stickDamage(.95f,std::nullopt,true,1,.02f);
    require(blade>1.4f*tip && std::abs(stickDamage(.95f,std::nullopt,true,1,-.02f)-tip)<1e-5f,
        "Only the leading edge can increase damage against a dog");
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
    auto item=prototype(std::nullopt).withCrafting(tool().inventory().model,tool().grips());
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    const viewer::Weapons initial(root/"storage/weapons",root/"inventory.toml");
    const viewer::CollisionWorld world(viewer::Model{});
    const auto damage=[&](glm::vec3 playerVelocity,glm::vec3 targetVelocity,float muscle=1.f) {
        auto zombies=bodies(); zombies.instances.resize(1); zombies.rebuildSpatialIndex();
        zombies.instances[0].locomotionVelocity=targetVelocity;
        auto weapons=initial;
        weapons.setMeleeStrength(muscle);
        require(equipTool(weapons,item),"The relative-velocity fixture must equip its tool");
        weapons.setMeleeStrength(muscle);
        viewer::CraftedCombat combat;
        auto& swing=weapons.craftedMelee();
        swing.trigger(true); swing.drag({-40,0});
        require(swing.update(1),"Relative-velocity fixture must start its physical crafted cut");
        const float rate=swing.playbackRate();
        combat.update(swing,item,eye(),1+1/rate,1+1/rate,world,&zombies,nullptr,playerVelocity);
        const auto* injury=zombies.damage().injury(0);
        require(swing.pose(1+.3/rate).stoppedElapsed>=viewer::swordWindupSeconds,
            "The first solid contact must stop the weapon at any speed");
        if (zombies.instances[0].ragdoll) return 1.f;
        require(injury && injury->health>0 && injury->health<1,
            "Relative-velocity comparisons must use real damaging contacts");
        return 1-injury->health;
    };
    // This leftward cut first contacts the target from +X. Keep the same
    // contact geometry while changing only the measured locomotion velocities.
    const float stationary=damage({},{});
    require(std::abs(damage({},{},.5f)-stationary*.75f)<1e-5f &&
            std::abs(damage({},{},2.f)-stationary*1.5f)<1e-5f,
        "Strength must affect physical contact through swing speed exactly once");
    // At higher strength the same world motion contributes a smaller
    // fraction of closing speed. It is independent of the player's muscles.
    require(std::abs(damage({-1.2247449f,0,0},{},2.f)-1.5f*damage({-1,0,0},{}))<1e-5f,
        "Strength must scale weapon speed before adding movement");
    const float approaching=damage({},{1,0,0}),receding=damage({},{-1,0,0});
    require(approaching>stationary && stationary>receding,
        "A zombie moving toward the strike must take more damage and one moving away must take less");
    require(damage({-40,0,0},{})==1.f,
        "A high closing velocity must still make an ordinary blunt contact lethal");
    const glm::vec3 sharedVelocity(.8f,0,-.3f);
    require(std::abs(damage(sharedVelocity,sharedVelocity)-stationary)<1e-6f,
        "Matching player and zombie translation must cancel while preserving rotational swing damage");
    require(std::abs(damage({-1,0,0},{})-approaching)<1e-6f &&
            std::abs(damage({1,0,0},{})-receding)<1e-6f,
        "Equivalent player-relative-to-zombie velocities must produce the same contact damage");

    // Sample the same contact with the viewer's solved velocity on takeoff.
    // Move the car one tick first so including platform follow would double the speed.
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>());
    cars.add({0,viewer::vehiclePivotHeight,0});
    viewer::CollisionWorld road(viewer::Model{});
    road.setVehicles(&cars);
    viewer::FPSController rider;
    rider.teleport({0,2,.2f});
    rider.update(.5f,{},road);
    require(rider.grounded(),"Melee fixture missed the car roof");
    auto cruising = rider.movementState();
    cruising.horizontalVelocity = cruising.vehicleCarry = {-25,0};
    rider.restoreMovement(cruising);
    const float dt = rider.config().fixedDt;
    auto pose = cars.pose(0);
    pose.chassis.center.x -= 25*dt;
    for (auto& wheel : pose.wheels) wheel[3].x -= 25*dt;
    cars.setPose(0,pose,{-25,0,0});
    viewer::FPSInput jump;
    jump.jump = true;
    jump.swingMovementScale = 0;
    rider.update(dt,jump,road);
    const auto velocity = rider.solvedVelocity();
    require(!rider.grounded() && std::abs(velocity.x+25)<.001f && velocity.y>3 &&
            std::abs(damage(velocity,{-25,velocity.y,0})-stationary)<.0001f &&
            damage(velocity,{})>stationary,
            "Airborne melee must include the car's velocity once and cancel matching target motion");

    const float strong=damage({},{},2.f);
    auto model=item.inventory().model;
    model.parts[0].name="guard";
    model.parts[1].name="handle";
    model.parts[1].tags={"handle","wood"};
    item=viewer::Item("improvised_club",item.inventory(),{},{"club"}).withCrafting(model,item.grips()).withId(item.id());
    require(std::abs(damage({},{},2.f)-strong)<1e-6f,
        "Relabeling a head as a handle must leave the same physical impact unchanged");
}
}
int main() {
    try {
        geometry(); equipment(); thrustContacts(); physicalPointDamage(); armingSwordContacts(); bladeContacts(); pointContacts();
        stoppedCuts(); worldAndDogs(); physicalDamage(); relativeVelocity(); effortAndRecovery();
        std::cout<<"Crafted grip geometry, equipment and actual-volume combat checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
