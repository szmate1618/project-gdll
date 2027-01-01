#include "grip_placement.hpp"
#include "crafted_melee_geometry.hpp"
#include "melee_swing.hpp"
#include "sword_melee.hpp"
#include "binding_placement.hpp"
#include "box_layer.hpp"
#include "camera.hpp"
#include "ground_items.hpp"
#include "inventory/crafted_item.hpp"
#include "inventory/item_config.hpp"
#include "inventory/item_mass.hpp"
#include "item_model_geometry.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
const std::filesystem::path root(VIEWER_ITEM_ROOT);
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
glm::vec3 vector(b3Vec3 value) { return {value.x,value.y,value.z}; }
bool sameRotation(glm::quat a,glm::quat b) { return std::abs(glm::dot(glm::normalize(a),glm::normalize(b)))>.99999f; }

b3BodyId bodyOf(const std::shared_ptr<viewer::PhysicsWorld>& world,const viewer::PhysicsProp& prop) {
    struct Query { const viewer::PhysicsProp& prop; std::shared_ptr<viewer::PhysicsWorld> world; b3BodyId body{}; } query{prop,world,{}};
    const auto center=prop.center();
    b3World_OverlapAABB(world->id(),{{center.x-3,center.y-3,center.z-3},{center.x+3,center.y+3,center.z+3}},
        b3DefaultQueryFilter(),[](b3ShapeId shape,void* context) {
            auto& current=*static_cast<Query*>(context);
            const auto body=b3Shape_GetBody(shape);
            if (viewer::PhysicsProp(current.world,body)==current.prop) { current.body=body; return false; }
            return true;
        },&query);
    require(b3Body_IsValid(query.body),"Could not resolve a fixture body");
    return query.body;
}
viewer::Camera cameraAt(glm::vec3 position,glm::vec3 target) {
    const auto direction=glm::normalize(target-position);
    viewer::Camera camera; camera.setPosition(position);
    camera.setOrientation(glm::degrees(std::atan2(direction.z,direction.x)),glm::degrees(std::asin(direction.y)));
    return camera;
}
struct Fixture {
    std::filesystem::path directory=std::filesystem::temp_directory_path()/
        ("gd-grip-placement-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::shared_ptr<viewer::PhysicsWorld> world=std::make_shared<viewer::PhysicsWorld>(root/"storage");
    viewer::BoxLayer boxes{world};
    viewer::GroundItems items{world};
    viewer::GripPlacement grips{items,world,directory};
    Fixture() { grips.setBoxes(&boxes); }
    ~Fixture() { std::error_code ignored; std::filesystem::remove_all(directory,ignored); }
    viewer::PhysicsProp broom(glm::vec3 center={0,1,0},glm::quat q={1,0,0,0}) {
        return *items.prop(items.add(viewer::loadItem(root/"storage/items","broom"),0,{},center,{},q));
    }
    void step() { world->step(1.f/60); }
    std::size_t savedCount() const {
        if (!std::filesystem::exists(directory)) return 0;
        return static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator(directory),std::filesystem::directory_iterator{}));
    }
};

void worldScopedCrafts() {
    Fixture first, second;
    const auto directory=first.directory/"run-a";
    const auto craft=[](Fixture& fixture,const std::filesystem::path& destination,float height) {
        auto& editor=fixture.items.grips(&fixture.boxes);
        fixture.items.instances().resumeWorld(destination,40);
        fixture.broom();
        const auto camera=cameraAt({0,height,.8f},{0,height,0});
        const auto id=editor.begin(camera);
        editor.move(id,camera);
        editor.finish(id);
        const auto item=fixture.items.poses().front().entry.item;
        require(item.crafted() && item.id()==42,"The broom and craft must share one world counter");
        return item.grips().front().position;
    };
    const auto a=craft(first,directory,1);
    const auto b=craft(second,first.directory/"run-b",1.1f);
    const auto savedA=viewer::loadCraftedItem(directory/"42.toml");
    const auto savedB=viewer::loadCraftedItem(first.directory/"run-b/42.toml");
    require(savedA.id()==42 && savedB.id()==42 && glm::distance(a,b)>.05f &&
            glm::distance(savedA.grips().front().position,a)<1e-5f && glm::distance(savedB.grips().front().position,b)<1e-5f,
        "An equal item number in a different world overwrote the first craft");

    viewer::ItemInstances reopened;
    reopened.resumeWorld(directory,40);
    require(reopened.create(savedA).id()==43,"An older checkpoint reused a craft saved just before an interruption");
    viewer::ItemInstances newer;
    newer.resumeWorld(directory,70);
    require(newer.create(savedA).id()==71,"The crafted directory rewound a newer checkpoint");
}

void palmAttachmentRotationAndRelease() {
    Fixture fixture;
    const auto prop=fixture.broom(); const auto body=bodyOf(fixture.world,prop);
    const auto camera=cameraAt({0,1,.8f},{0,1,0});
    const auto id=fixture.grips.begin(camera);
    require(fixture.items.count()==1 && fixture.grips.active(id) && fixture.grips.previews().size()==1,
        "The always-present grip tool must begin without acquiring or creating an inventory item");
    fixture.grips.move(id,camera);
    const auto snapped=fixture.grips.previews().front();
    require(glm::distance(snapped.position,{0,1,.013f})<1e-5f && glm::dot(snapped.rotation*glm::vec3(0,-1,0),glm::vec3(0,0,1))>.99999f,
        "The palm heel must coincide with the hit surface, with the forearm perpendicular and pointing outward");
    fixture.grips.release(id);
    require(fixture.grips.active(id) && fixture.savedCount()==0 && !fixture.items.poses()[0].entry.item.crafted(),
        "Mouse release must retain a preview without prematurely saving the item");
    const auto turned=glm::angleAxis(.6f,glm::normalize(glm::vec3(1,2,0)))*snapped.rotation;
    fixture.grips.rotate(id,turned);
    require(glm::distance(fixture.grips.previews()[0].position,snapped.position)<1e-6f && sameRotation(fixture.grips.rotation(id),turned),
        "Rotating the grip must preserve its palm-heel pivot");
    const auto localPoint=vector(b3Body_GetLocalPoint(body,{snapped.position.x,snapped.position.y,snapped.position.z}));
    const auto q=glm::angleAxis(.4f,glm::vec3(0,1,0));
    b3Body_SetGravityScale(body,0);
    b3Body_SetTransform(body,{.3f,1.2f,-.1f},{{q.x,q.y,q.z},q.w});
    fixture.step();
    const auto moved=fixture.grips.previews()[0];
    require(glm::distance(moved.position,vector(b3Body_GetWorldPoint(body,{localPoint.x,localPoint.y,localPoint.z})))<1e-5f &&
            sameRotation(moved.rotation,q*turned),
        "A released marker must follow the target's local point and rotation");
    require(b3World_GetCounters(fixture.world->id()).jointCount==0,"A ghost hand must not add a physical constraint");
    fixture.grips.cancel(id);
    require(!fixture.grips.active(id) && fixture.grips.previews().empty() && fixture.savedCount()==0 && prop.valid(),
        "Cancelling must clear the ghost and preserve the source object without a save");
}

void savedBroomSwingFollowsHand() {
    Fixture fixture;
    const glm::vec3 center(0, 1, 0);
    const auto bodyRotation=glm::angleAxis(.43f,glm::normalize(glm::vec3(1,2,-1)));
    fixture.broom(center,bodyRotation);
    const auto camera=cameraAt(center+bodyRotation*glm::vec3(.8f,0,0),center);
    const auto id=fixture.grips.begin(camera);
    fixture.grips.move(id,camera);
    // The wrist points outward from the handle's +X side. The shaft crosses
    // the palm along hand +X, as in an authored, visually correct broom grip.
    const auto handRotation=bodyRotation*glm::angleAxis(glm::radians(90.f),glm::vec3(0,0,1));
    fixture.grips.rotate(id,handRotation);
    fixture.grips.release(id);
    fixture.grips.finish(id);
    const auto saved=fixture.items.poses().front();
    const auto loaded=viewer::loadCraftedItem(fixture.directory/(std::to_string(saved.entry.item.id())+".toml"));
    require(sameRotation(saved.body.rotation*loaded.grips().front().rotation,handRotation),
        "Saving and loading must retain the authored hand orientation");
    const auto& parts=loaded.inventory().model.parts;
    const auto shaft=std::max_element(parts.begin(),parts.end(),
        [](const auto& a,const auto& b) { return a.size.y<b.size.y; });
    const auto toMelee=viewer::craftedItemToGrip(loaded);
    const auto shaftAxis=glm::normalize(glm::mat3(toMelee)*(shaft->rotation*glm::vec3(0,1,0)));
    require(glm::distance(shaftAxis,{0,1,0})<1e-5f,
        "A broom crossing the saved palm must extend along the equipped weapon");
    // The collider's long edge must follow the same shaft as the drawn model.
    const auto shapes=viewer::craftedMeleeParts(loaded);
    const auto& shape=shapes[static_cast<std::size_t>(shaft-parts.begin())].solid;
    require(glm::distance(glm::normalize(shape[4]-shape[0]),shaftAxis)<1e-5f,
        "The broom collider must share the equipped visual orientation");
    for (glm::vec2 direction : {glm::vec2(-1,0),{1,0},{0,-1},{0,1},{1,-1},{-1,1}}) {
        direction=glm::normalize(direction);
        const auto start=viewer::sampleMeleeSwing(direction,viewer::swordWindupSeconds);
        const auto middle=viewer::sampleMeleeSwing(direction,viewer::swordWindupSeconds+viewer::swordCutSeconds*.5f);
        const auto end=viewer::sampleMeleeSwing(direction,viewer::swordWindupSeconds+viewer::swordCutSeconds);
        require(glm::distance(glm::mat3(start.transform)*shaftAxis,glm::vec3(-direction,0))<1e-5f &&
                glm::distance(glm::mat3(middle.transform)*shaftAxis,{0,0,-1})<1e-5f &&
                glm::distance(glm::mat3(end.transform)*shaftAxis,glm::vec3(direction,0))<1e-5f,
            "A saved broom must sweep through the drag plane rather than remain across it");
    }
}

void forearmFollowsSurfaceNormal() {
    Fixture fixture;
    const glm::vec3 center{0,1,0};
    const auto box=fixture.boxes.add(center,glm::vec3(.4f));
    const auto id=fixture.grips.begin(cameraAt({0,1,.9f},center));
    const glm::quat rotations[]={{1,0,0,0},glm::angleAxis(.63f,glm::normalize(glm::vec3(1,2,-1)))};
    const glm::vec3 localNormals[]={{1,0,0},{0,1,0},{0,0,1},{-1,0,0},{0,-1,0},{0,0,-1}};
    for (const auto q:rotations) {
        fixture.boxes.setPose(box,center,q);
        for (const auto localNormal:localNormals) {
            const auto normal=q*localNormal;
            const auto contact=center+normal*.2f;
            const auto camera=cameraAt(contact+normal*.7f,contact).aimed(-normal);
            fixture.grips.move(id,camera);
            const auto pose=fixture.grips.previews().front();
            require(glm::distance(pose.position,contact)<1e-5f && glm::dot(pose.rotation*glm::vec3(0,-1,0),normal)>.99999f,
                "The wrist must extend outward perpendicular to wall, top, underside and sloped contact surfaces");
            fixture.grips.move(id,camera);
            require(sameRotation(fixture.grips.rotation(id),pose.rotation),
                "A stationary surface contact must retain its grip orientation");
        }
    }
    fixture.grips.cancel(id);
}

struct ExpectedPart { glm::vec3 center,size; glm::quat rotation; std::string material; float massKg; };
void appendExpected(std::vector<ExpectedPart>& result,const viewer::GroundItemPose& pose) {
    const auto bounds=viewer::itemModelBounds(pose.entry.item.inventory().model);
    const auto center=(bounds.minimum+bounds.maximum)*.5f;
    const auto model=viewer::itemStackModel(pose.entry.item,pose.entry.quantity);
    const auto masses=viewer::itemPartMasses(model);
    for (std::size_t index=0;index<model.parts.size();++index) {
        const auto& part=model.parts[index];
        result.push_back({pose.body.center+pose.body.rotation*(part.center-center),part.size,pose.body.rotation*part.rotation,part.material,masses[index]});
    }
}
void join(const std::shared_ptr<viewer::PhysicsWorld>& world,b3BodyId a,b3BodyId b) {
    auto definition=b3DefaultRevoluteJointDef(); definition.base.bodyIdA=a; definition.base.bodyIdB=b;
    const auto point=b3Body_GetPosition(a);
    definition.base.localFrameA.p=b3Body_GetLocalPoint(a,point); definition.base.localFrameB.p=b3Body_GetLocalPoint(b,point);
    require(b3Joint_IsValid(b3CreateRevoluteJoint(world->id(),&definition)),"Could not join the fixture assembly");
}
void requirePrimitiveColliders(b3BodyId body,const viewer::ItemModelConfig& model) {
    std::vector<b3ShapeId> shapes(static_cast<std::size_t>(b3Body_GetShapeCount(body)));
    b3Body_GetShapes(body,shapes.data(),static_cast<int>(shapes.size()));
    require(shapes.size()==model.parts.size(),"Saved physics must keep a separate collider for each model primitive");
    const auto bounds=viewer::itemModelBounds(model); const auto center=(bounds.minimum+bounds.maximum)*.5f;
    std::vector<bool> matched(model.parts.size(),false);
    for (const auto shape:shapes) {
        require(b3Shape_GetType(shape)==b3_hullShape,"Saved primitive physics must use solid hulls");
        const auto* hull=b3Shape_GetHull(shape); const auto* vertices=b3GetHullPoints(hull);
        require(hull->vertexCount==8,"Each box or approximated frustum must use an eight-vertex collider");
        bool found=false;
        for (std::size_t index=0;index<model.parts.size() && !found;++index) {
            if (matched[index]) continue;
            const auto& part=model.parts[index]; auto half=part.size*.5f;
            if (part.shape==viewer::ItemModelShape::Frustum) { half.x=std::max(half.x,part.topSize.x*.5f); half.z=std::max(half.z,part.topSize.y*.5f); }
            bool allVertices=true;
            for (int vertex=0;vertex<hull->vertexCount && allVertices;++vertex) {
                bool cornerFound=false;
                for (int corner=0;corner<8;++corner) {
                    const auto local=glm::vec3(corner&1 ? half.x : -half.x,corner&2 ? half.y : -half.y,corner&4 ? half.z : -half.z);
                    cornerFound|=glm::distance(vector(vertices[vertex]),part.center-center+part.rotation*local)<2e-5f;
                }
                allVertices=cornerFound;
            }
            if (allVertices) {
                require(b3Shape_GetSurfaceMaterial(shape).userMaterialId==viewer::propMaterialId(part.material),
                    "Completed assemblies must use each part's material instead of inheriting a wooden root tag");
                require(part.massKg && std::abs(b3Shape_ComputeMassData(shape).mass-*part.massKg)<1e-5f,
                    "Completed assemblies must retain each primitive's physical mass after recentering and replacement");
                matched[index]=true; found=true;
            }
        }
        require(found,"A saved collider must retain its primitive's local center, size, and rotation");
    }
}
void finishedAssemblyPreservesEveryPart() {
    Fixture fixture;
    const auto q=glm::angleAxis(.35f,glm::normalize(glm::vec3(1,2,3)));
    const glm::vec3 origin{0,1,0};
    const auto broomDefinition=viewer::loadItem(root/"storage/items","broom"); auto tags=broomDefinition.tags(); tags.push_back("wood");
    const auto woodenRoot=viewer::Item(broomDefinition.prototype(),broomDefinition.inventory(),{},tags);
    const auto broom=*fixture.items.prop(fixture.items.add(woodenRoot,0,{},origin,{},q)); const auto broomBody=bodyOf(fixture.world,broom);
    auto tape=viewer::loadItem(root/"storage/items","duct_tape");
    auto tapeConfig=tape.inventory(); tapeConfig.model.parts[0].rotation=glm::angleAxis(.4f,glm::vec3(0,0,1));
    tape=viewer::Item(tape.prototype(),tapeConfig,{},tape.tags());
    const auto tapeProp=*fixture.items.prop(fixture.items.add(tape,2500,{},origin+q*glm::vec3(.35f,.1f,0),{},q*glm::angleAxis(.55f,glm::vec3(0,1,0))));
    const auto partQ=glm::angleAxis(.65f,glm::vec3(0,0,1));
    const std::vector<viewer::PropCollider> colliders{
        {viewer::PropColliderShape::Box,{-.1f,0,0},{.12f,.035f,.04f},viewer::propMaterialId("wood"),partQ},
        {viewer::PropColliderShape::Box,{.15f,.04f,0},{.06f,.025f,.03f},0,glm::quat(1,0,0,0)}};
    viewer::BoxSpawnMotion motion; motion.rotation=q*glm::angleAxis(-.3f,glm::vec3(1,0,0));
    const auto boxIndex=fixture.boxes.addCompound(origin+q*glm::vec3(-.4f,.1f,0),colliders,motion);
    const auto boxProp=fixture.boxes.prop(boxIndex);
    join(fixture.world,broomBody,bodyOf(fixture.world,tapeProp)); join(fixture.world,broomBody,bodyOf(fixture.world,boxProp));
    std::vector<ExpectedPart> expected;
    for (const auto& pose:fixture.items.poses()) appendExpected(expected,pose);
    const auto boxPose=fixture.boxes.pose(boxIndex);
    for (const auto& part:fixture.boxes.colliders(boxIndex))
        expected.push_back({boxPose.center+boxPose.rotation*part.center,part.halfExtents*2.f,boxPose.rotation*part.rotation,
            part.materialId==viewer::propMaterialId("wood") ? "wood" : "unknown",part.massKg});
    const auto camera=cameraAt(origin+q*glm::vec3(0,0,.8f),origin);
    const auto id=fixture.grips.begin(camera); fixture.grips.move(id,camera);
    const auto preview=fixture.grips.previews()[0]; fixture.grips.release(id); fixture.grips.finish(id);
    require(!fixture.grips.active(id) && fixture.grips.previews().empty() && fixture.items.count()==1 && fixture.savedCount()==1,
        "Finishing must replace the entire joined assembly with one saved equippable item");
    require(!broom.valid() && !tapeProp.valid() && !boxProp.valid() && !fixture.boxes.active(boxIndex) &&
            b3World_GetCounters(fixture.world->id()).jointCount==0,
        "Saving must remove every old body and joint, including ordinary BoxLayer parts");
    const auto saved=fixture.items.poses()[0]; const auto& item=saved.entry.item;
    require(item.crafted() && item.grips().size()==1 && item.inventory().model.parts.size()==expected.size() && saved.entry.quantity==0 && !saved.entry.weapon,
        "The completed item must own all actual model primitives and its grip as one nonstackable assembly");
    const auto bounds=viewer::itemModelBounds(item.inventory().model); const auto modelCenter=(bounds.minimum+bounds.maximum)*.5f;
    require(glm::distance(saved.body.center+saved.body.rotation*(item.grips()[0].position-modelCenter),preview.position)<2e-5f &&
            sameRotation(saved.body.rotation*item.grips()[0].rotation,preview.rotation),
        "Recentering an asymmetric assembly must preserve the authored grip in world space");
    std::vector<bool> matched(expected.size(),false);
    for (const auto& part:item.inventory().model.parts) {
        bool found=false;
        for (std::size_t index=0;index<expected.size();++index) {
            const auto& before=expected[index];
            if (!matched[index] && glm::distance(saved.body.center+saved.body.rotation*(part.center-modelCenter),before.center)<2e-5f &&
                glm::distance(part.size,before.size)<1e-6f && sameRotation(saved.body.rotation*part.rotation,before.rotation) && part.material==before.material &&
                part.massKg && std::abs(*part.massKg-before.massKg)<1e-5f) {
                matched[index]=true; found=true; break;
            }
        }
        require(found,"A joined component's position, rotated primitive, dimensions, or material changed while saving");
    }
    const auto reloaded=viewer::loadCraftedItem(fixture.directory/(std::to_string(item.id())+".toml"));
    require(reloaded.inventory().model.parts.size()==expected.size() && reloaded.grips()[0].position==item.grips()[0].position,
        "Reloading the saved assembly must retain its complete geometry and local grip");
    for (std::size_t index=0;index<item.inventory().model.parts.size();++index)
        require(reloaded.inventory().model.parts[index].massKg==item.inventory().model.parts[index].massKg,
            "Reloading a joined assembly must retain every component mass");
    requirePrimitiveColliders(bodyOf(fixture.world,*fixture.items.prop(saved.entry.id)),item.inventory().model);
    const auto edited=fixture.grips.begin(camera); fixture.grips.move(edited,camera); fixture.grips.finish(edited);
    const auto regripped=fixture.items.poses().front();
    require(fixture.items.count()==1 && fixture.savedCount()==1 && regripped.entry.item.id()==item.id(),
        "Changing a completed assembly's grip must replace its existing body and durable definition");
    for (std::size_t index=0;index<item.inventory().model.parts.size();++index)
        require(regripped.entry.item.inventory().model.parts[index].massKg==item.inventory().model.parts[index].massKg,
            "Regripping a parked completed assembly must preserve component masses instead of recomputing them from volume");
}

void savedBladeOnBroom() {
    Fixture fixture;
    const auto broom=fixture.broom();
    const auto knife=viewer::loadItem(root/"storage/items","hunting_knife");
    const auto rotation=glm::angleAxis(.6f,glm::vec3(0,0,1));
    const auto knifeProp=*fixture.items.prop(fixture.items.add(knife,0,{}, {.15f,1.65f,0},{},rotation));
    join(fixture.world,bodyOf(fixture.world,broom),bodyOf(fixture.world,knifeProp));
    const auto camera=cameraAt({0,1,.8f},{0,1,0});
    const auto id=fixture.grips.begin(camera);
    fixture.grips.move(id,camera);
    fixture.grips.release(id);
    fixture.grips.finish(id);
    const auto saved=fixture.items.poses().front();
    const auto loaded=viewer::loadCraftedItem(fixture.directory/(std::to_string(saved.entry.item.id())+".toml"));
    std::size_t cuttingParts=0;
    for (const auto& part:loaded.inventory().model.parts) {
        if (part.bladeEdges.empty()) {
            require(!part.thrustPoint,"A thrust point leaked into the shaft, guard or handle");
            continue;
        }
        ++cuttingParts;
        require(part.name.find("part_")==0 && (part.size==knife.inventory().model.parts[2].size ||
                part.size==knife.inventory().model.parts[3].size) && sameRotation(part.rotation,rotation),
                "Only the rotated knife blade and point should cut after assembly");
        const auto& original=knife.inventory().model.parts[part.size==knife.inventory().model.parts[2].size ? 2 : 3];
        require(part.bladeEdges==original.bladeEdges && part.thrustPoint==original.thrustPoint &&
                part.tags==original.tags,"Assembly and reload must preserve each knife collider in its own local frame");
    }
    require(cuttingParts==2 && loaded.inventory().model.parts.size()==7,
            "Set grip and reload must preserve both cutting parts among the five blunt components");
}

void onlyCompletedBindingsJoinSavedParts() {
    for (bool completed : {false,true}) {
        Fixture fixture;
        const auto first=fixture.boxes.add({-.09f,1,0},glm::vec3(.1f));
        const auto second=fixture.boxes.add({.09f,1,0},glm::vec3(.1f));
        const auto camera=cameraAt({-.09f,1,.7f},{-.09f,1,0});
        const auto grip=fixture.grips.begin(camera);
        fixture.grips.move(grip,camera);
        fixture.grips.release(grip);

        // A second player starts tightening both boxes while the grip is parked.
        const auto tool=fixture.items.add(viewer::loadItem(root/"storage/items","duct_tape"),1000,{}, {0,1,0});
        const auto tape=*fixture.items.prop(tool);
        auto& bindings=fixture.items.bindings();
        bindings.update(tape,camera);
        require(b3World_GetCounters(fixture.world->id()).jointCount>0 && bindings.jointCount()==0,
            "The binding preview must pull both boxes before any tie is completed");
        if (completed) require(bindings.finish(tape),"Could not commit the binding");
        fixture.grips.finish(grip);
        if (!completed) bindings.cancel(tape);
        fixture.items.erase(tool);
        fixture.step();
        require(!fixture.boxes.active(first) && fixture.boxes.active(second)==!completed,
            "Grip saving may consume the second box only after the binding is committed");
        require(fixture.items.count()==1 && fixture.savedCount()==1 &&
                fixture.items.poses().front().entry.item.inventory().model.parts.size()==(completed ? 4u : 1u),
            "Only committed ties may add the second box and both markers to the saved model");
    }
}

void ragBindingPreservesItsSoakedPartInSavedAssembly() {
    Fixture fixture;
    const auto parent=fixture.broom();
    const auto cloth=viewer::loadItem(root/"storage/items","rag").withTag("soaked_gasoline").withPartTag(0,"soaked_gasoline");
    const auto sourceId=fixture.items.add(cloth,1,{}, {0,1,0});
    const auto source=*fixture.items.prop(sourceId);
    fixture.world->parkCraftingProp(bodyOf(fixture.world,source));
    const auto camera=cameraAt({0,1,.8f},{0,1,0});
    auto& bindings=fixture.items.bindings(); bindings.update(source,camera);
    require(bindings.finish(source),"A rag must attach visibly to one crafting item");
    fixture.items.erase(sourceId);
    bool marker=false;
    for (const auto& pose:fixture.items.poses()) if (pose.entry.item.hasTag("binding_marker")) {
        marker=true;
        const auto& tags=pose.entry.item.inventory().model.parts.front().tags;
        require(std::find(tags.begin(),tags.end(),"rag")!=tags.end() &&
                std::find(tags.begin(),tags.end(),"soaked_gasoline")!=tags.end(),
            "An applied binding must retain the source rag's liquid tag on its physical part");
    }
    require(marker,"Binding must create a persistent physical marker");
    const auto grip=fixture.grips.begin(camera); fixture.grips.move(grip,camera); fixture.grips.finish(grip);
    require(!parent.valid() && fixture.items.count()==1 && fixture.savedCount()==1,
        "Saving a bound item must replace the item and its welded marker with one equipped assembly");
    const auto saved=fixture.items.poses().front().entry.item;
    const auto tagged=[](const viewer::ItemModelPart& part) {
        return std::find(part.tags.begin(),part.tags.end(),"rag")!=part.tags.end() &&
            std::find(part.tags.begin(),part.tags.end(),"soaked_gasoline")!=part.tags.end();
    };
    require(saved.crafted() && std::count_if(saved.inventory().model.parts.begin(),saved.inventory().model.parts.end(),tagged)==1,
        "The saved crafted item must contain exactly one individually tagged soaked rag part");
    const auto reloaded=viewer::loadCraftedItem(fixture.directory/(std::to_string(saved.id())+".toml"));
    require(std::count_if(reloaded.inventory().model.parts.begin(),reloaded.inventory().model.parts.end(),tagged)==1,
        "Saving and reloading the crafted grip must preserve the soaked binding part");
    fixture.step();
    require(fixture.items.count()==1,"Marker cleanup must not erase the replacement crafted assembly");
}

void mixedVisualAssemblyPreservesBothSources() {
    Fixture fixture;
    viewer::ItemModelConfig sourceModel; sourceModel.massKg=1.5f;
    const glm::vec3 offset{.16f,.04f,.01f};
    sourceModel.parts.push_back({"solid",viewer::ItemModelShape::Box,"wood",offset,{.34f,.32f,.22f},{.1f,.1f,.1f},{1,1},
        glm::angleAxis(.23f,glm::vec3(0,0,1))});
    const glm::vec3 points[]={{-.1f,-.1f,.04f},{.11f,-.1f,.04f},{0,.13f,.04f},{.02f,.01f,-.08f}};
    const int faces[][3]={{0,1,2},{0,3,1},{1,3,2},{2,3,0}};
    for (int face=0;face<4;++face) {
        const auto normal=glm::normalize(glm::cross(points[faces[face][1]]-points[faces[face][0]],points[faces[face][2]]-points[faces[face][0]]));
        for (int corner=0;corner<3;++corner)
            sourceModel.mesh.push_back({offset+points[faces[face][corner]],normal,{.2f+face*.15f,.25f+corner*.1f,.7f-face*.1f}});
    }
    viewer::ItemInventoryConfig config; config.name="Colored shard"; config.type="equipment";
    config.width=config.height=1; config.acoustics="crate";
    const auto sourceItem=viewer::Item("world_mesh",config,{}, {"wood","crafting"}).withModel(sourceModel).withId(101);
    const glm::vec3 origin{0,1.2f,0}; const auto q=glm::angleAxis(.47f,glm::normalize(glm::vec3(1,2,-1)));
    const auto sourceId=fixture.items.add(sourceItem,0,{},origin,{},q); const auto source=*fixture.items.prop(sourceId);
    const auto sourcePose=fixture.items.poses().front();
    const auto sourceBounds=viewer::itemModelBounds(sourceItem.inventory().model);
    const auto sourceCenter=(sourceBounds.minimum+sourceBounds.maximum)*.5f;
    std::vector<viewer::ItemModelVertex> expected;
    for (const auto& vertex:sourceItem.inventory().model.mesh)
        expected.push_back({origin+q*(vertex.position-sourceCenter),q*vertex.normal,vertex.color});
    const viewer::PropCollider collider{viewer::PropColliderShape::Box,{}, {.09f,.05f,.08f},viewer::propMaterialId("cardboard"),
        glm::angleAxis(-.5f,glm::vec3(0,1,0))};
    viewer::BoxSpawnMotion motion; motion.mass=.4f; motion.rotation=q*glm::angleAxis(.6f,glm::normalize(glm::vec3(2,-1,1)));
    const auto boxIndex=fixture.boxes.addCompound(origin+q*glm::vec3(.65f,.15f,.02f),{collider},motion);
    const auto box=fixture.boxes.prop(boxIndex); const auto boxPose=fixture.boxes.pose(boxIndex);
    viewer::ItemModelConfig primitiveModel;
    primitiveModel.parts.push_back({"box",viewer::ItemModelShape::Box,"cardboard",collider.center,collider.halfExtents*2.f,
        {.48f,.34f,.22f},{1,1},collider.rotation});
    const auto primitiveVisual=viewer::buildItemModel(primitiveModel);
    for (const auto& draw:primitiveVisual.draws) {
        const auto& primitive=primitiveVisual.primitives.at(draw.primitive);
        for (const auto index:primitive.indices) {
            const auto& vertex=primitive.vertices.at(index);
            expected.push_back({boxPose.center+boxPose.rotation*vertex.position,boxPose.rotation*vertex.normal,
                glm::vec3(primitiveVisual.materials.at(primitive.material).baseColor)*glm::vec3(vertex.color)});
        }
    }
    require(expected.size()==48,"The visual fixture must combine four custom triangles with twelve primitive triangles");
    join(fixture.world,bodyOf(fixture.world,source),bodyOf(fixture.world,box));
    const auto camera=cameraAt(origin+q*glm::vec3(0,0,.8f),origin);
    const auto id=fixture.grips.begin(camera); fixture.grips.move(id,camera);
    fixture.grips.rotate(id,glm::angleAxis(.3f,glm::normalize(glm::vec3(-1,1,1)))*fixture.grips.rotation(id));
    const auto preview=fixture.grips.previews().front(); fixture.grips.release(id); fixture.grips.finish(id);
    require(!source.valid() && !box.valid() && !fixture.boxes.active(boxIndex) && fixture.items.count()==1 && fixture.savedCount()==1 &&
            b3World_GetCounters(fixture.world->id()).jointCount==0,
        "Finishing the mixed visual assembly must replace both source owners and their joint exactly once");
    const auto saved=fixture.items.poses().front(); const auto& item=saved.entry.item; const auto& model=item.inventory().model;
    require(item.custom() && item.crafted() && item.prototype()==sourceItem.prototype() && model.mesh.size()==48 && model.parts.size()==2 &&
            item.inventory().height>sourceItem.inventory().height,
        "The completed mixed assembly must include both visual sources, both colliders, and an inferred compound footprint");
    const auto bounds=viewer::itemModelBounds(model); const auto center=(bounds.minimum+bounds.maximum)*.5f;
    std::vector<bool> matched(expected.size()/3,false);
    for (std::size_t triangle=0;triangle<model.mesh.size();triangle+=3) {
        bool found=false;
        for (std::size_t candidate=0;candidate<expected.size() && !found;candidate+=3) {
            if (matched[candidate/3]) continue;
            for (int cyclic=0;cyclic<3 && !found;++cyclic) {
                bool same=true;
                for (int corner=0;corner<3;++corner) {
                    const auto& vertex=model.mesh[triangle+corner]; const auto& before=expected[candidate+(corner+cyclic)%3];
                    same&=glm::distance(saved.body.center+saved.body.rotation*(vertex.position-center),before.position)<2e-5f &&
                        glm::distance(saved.body.rotation*vertex.normal,before.normal)<2e-5f && glm::distance(vertex.color,before.color)<1e-6f;
                }
                if (same) { matched[candidate/3]=true; found=true; }
            }
        }
        require(found,"Merging custom and primitive visuals must preserve every world-space triangle, normal, winding and color");
    }
    require(glm::distance(saved.body.center+saved.body.rotation*(item.grips()[0].position-center),preview.position)<2e-5f &&
            sameRotation(saved.body.rotation*item.grips()[0].rotation,preview.rotation),
        "Recentering mixed visuals must preserve the authored palm frame");
    requirePrimitiveColliders(bodyOf(fixture.world,*fixture.items.prop(saved.entry.id)),model);
    const auto reloaded=viewer::loadCraftedItem(fixture.directory/(std::to_string(item.id())+".toml"));
    require(reloaded.custom() && reloaded.crafted() && reloaded.prototype()==item.prototype() && reloaded.grips().size()==1 &&
            reloaded.inventory().width==item.inventory().width && reloaded.inventory().height==item.inventory().height &&
            reloaded.inventory().model.parts.size()==2 && reloaded.inventory().model.mesh.size()==48 &&
            reloaded.grips()[0].position==item.grips()[0].position && sameRotation(reloaded.grips()[0].rotation,item.grips()[0].rotation),
        "Saved mixed assemblies must reload their inferred footprint, collision parts, visual triangles and authored grip");
    for (std::size_t vertex=0;vertex<model.mesh.size();++vertex) {
        const auto& actual=reloaded.inventory().model.mesh[vertex]; const auto& before=model.mesh[vertex];
        require(actual.position==before.position && actual.color==before.color && glm::distance(actual.normal,before.normal)<1e-6f,
            "Saving and loading the merged mesh must retain its local positions, normals and colors");
    }
    Fixture native;
    const auto broom=viewer::loadItem(root/"storage/items","broom"); native.broom();
    const auto nativeId=native.grips.begin(cameraAt({0,1,.8f},{0,1,0}));
    native.grips.move(nativeId,cameraAt({0,1,.8f},{0,1,0})); native.grips.finish(nativeId);
    const auto nativePose=native.items.poses().front();
    require(nativePose.entry.item.inventory().width==broom.inventory().width && nativePose.entry.item.inventory().height==broom.inventory().height &&
            sourcePose.entry.item.inventory().width==1 && sourcePose.entry.item.inventory().height==1,
        "Inferring a compound footprint must leave a standalone authored item's native footprint unchanged");
}

void genericBoxAndCancellation() {
    Fixture fixture;
    const auto index=fixture.boxes.add({0,1,0},{.4f,.3f,.2f}); const auto original=fixture.boxes.prop(index);
    const auto camera=cameraAt({0,1,.8f},{0,1,0});
    const auto cancelled=fixture.grips.begin(camera); fixture.grips.move(cancelled,camera); fixture.grips.cancel(cancelled);
    require(original.valid() && fixture.items.count()==0 && fixture.savedCount()==0,"Cancelling a generic prop edit must leave its owner untouched");
    const auto id=fixture.grips.begin(camera); fixture.grips.move(id,camera); fixture.grips.finish(id);
    require(!original.valid() && !fixture.boxes.active(index) && fixture.items.count()==1 && fixture.savedCount()==1,
        "An unmarked ordinary box must become a saved item without leaving a duplicate physical source");
    const auto pose=fixture.items.poses()[0]; const auto& item=pose.entry.item;
    require(item.crafted() && item.prototype()=="crafted_object" && item.inventory().model.parts.size()==1 &&
            item.inventory().model.parts[0].material=="unknown", "A generic box must preserve its primitive with an explicit unknown material");
    const auto floating=fixture.grips.begin(cameraAt({4,4,4},{4,4,3})); fixture.grips.finish(floating);
    require(fixture.savedCount()==1 && fixture.items.count()==1 && !fixture.grips.active(floating),
        "Finishing an unattached tool must not create an empty crafted object");
}
void unsupportedJoinedOwnerDoesNotDuplicate() {
    Fixture fixture;
    const auto broom=fixture.broom();
    auto bodyDefinition=b3DefaultBodyDef(); bodyDefinition.type=b3_dynamicBody; bodyDefinition.position={.4f,1,0};
    const auto foreign=b3CreateBody(fixture.world->id(),&bodyDefinition);
    auto shapeDefinition=b3DefaultShapeDef(); shapeDefinition.filter.categoryBits=viewer::zombieContentsCategory;
    const auto hull=b3MakeBoxHull(.1f,.1f,.1f);
    require(b3Shape_IsValid(b3CreateHullShape(foreign,&shapeDefinition,&hull.base)),"Could not create an unsupported-owner fixture");
    b3Body_ApplyMassFromShapes(foreign);
    const auto unsupported=fixture.grips.begin(cameraAt({.4f,1,.9f},{.4f,1,0}));
    fixture.grips.move(unsupported,cameraAt({.4f,1,.9f},{.4f,1,0})); fixture.grips.finish(unsupported);
    require(fixture.items.count()==1 && fixture.savedCount()==0 && b3Body_IsValid(foreign),
        "A body without a removable owner must not be duplicated by the grip tool");
    join(fixture.world,bodyOf(fixture.world,broom),foreign);
    const auto id=fixture.grips.begin(cameraAt({0,1,.8f},{0,1,0}));
    fixture.grips.move(id,cameraAt({0,1,.8f},{0,1,0})); fixture.grips.finish(id);
    require(fixture.items.count()==1 && fixture.savedCount()==0 && broom.valid() && b3Body_IsValid(foreign) &&
            b3World_GetCounters(fixture.world->id()).jointCount==1,
        "An unsupported connected owner must reject the complete save before changing any source or file");
}
}

int main() {
    try {
        worldScopedCrafts();
        palmAttachmentRotationAndRelease(); forearmFollowsSurfaceNormal(); finishedAssemblyPreservesEveryPart(); mixedVisualAssemblyPreservesBothSources();
        savedBroomSwingFollowsHand(); savedBladeOnBroom();
        onlyCompletedBindingsJoinSavedParts();
        ragBindingPreservesItsSoakedPartInSavedAssembly();
        genericBoxAndCancellation(); unsupportedJoinedOwnerDoesNotDuplicate();
        std::cout<<"Grip placement and assembly persistence checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
