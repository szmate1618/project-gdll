#include "loadout_ids.hpp"
#include "ground_items.hpp"
#include "collision_world.hpp"
#include "inventory/inventory_config.hpp"
#include "water_interaction.hpp"
#include "torch_item.hpp"
#include "inventory/item_config.hpp"
#include "physics_scene.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
const std::filesystem::path root(VIEWER_ITEM_ROOT);
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
bool tagged(const viewer::ItemModelPart& part,std::string_view tag) {
    return std::find(part.tags.begin(),part.tags.end(),tag)!=part.tags.end();
}
viewer::Model floorModel() {
    auto model=viewer::BoxLayer::unitCube();
    model.draws.push_back({0,glm::translate(glm::mat4(1),glm::vec3(0,-.05f,0))*
        glm::scale(glm::mat4(1),glm::vec3(20,.1f,20)),"floor"});
    return model;
}
b3BodyId bodyOf(const viewer::PhysicsProp& prop,const std::shared_ptr<viewer::PhysicsWorld>& world) {
    struct Query { const viewer::PhysicsProp& prop; std::shared_ptr<viewer::PhysicsWorld> world; b3BodyId body{}; } query{prop,world,{}};
    const auto center=prop.center();
    b3World_OverlapAABB(world->id(),{{center.x-1,center.y-1,center.z-1},{center.x+1,center.y+1,center.z+1}},
        b3DefaultQueryFilter(),[](b3ShapeId shape,void* context) {
            auto& result=*static_cast<Query*>(context); const auto body=b3Shape_GetBody(shape);
            if (viewer::PhysicsProp(result.world,body)==result.prop) { result.body=body; return false; }
            return true;
        },&query);
    require(b3Body_IsValid(query.body),"Could not find the absorption target body");
    return query.body;
}
struct Fixture {
    std::shared_ptr<viewer::PhysicsWorld> world=std::make_shared<viewer::PhysicsWorld>(root/"storage");
    viewer::GroundItems items{world};
    viewer::CollisionWorld collision{floorModel()};
    viewer::PhysicsScene scene{world,collision,{-10,-1,-10},{10,10,10}};
    void step() { items.prepare(scene); world->step(viewer::PhysicsWorld::fixedStepSeconds); }
    void emitOne(std::string_view liquid) {
        auto definition=viewer::loadItem(root/"storage/items","gasoline_can");
        auto config=definition.inventory();
        config.liquidContainer->liquidId=std::string(liquid);
        config.liquidContainer->initialFillLitres=20.5f;
        const viewer::Item source("liquid_source",config,{},definition.tags());
        const auto id=items.add(source,0,{}, {0,2,0});
        b3Body_SetGravityScale(bodyOf(*items.prop(id),world),0);
        step();
        require(items.liquidDrops().size()==1 && items.liquidDrops()[0].liquidId==liquid,
            "Poured parcels must retain the material identity of their source liquid");
        require(items.setLiquidFill(id,0),"Could not stop the one-parcel source");
    }
    void accelerateParcel() {
        const auto drop=items.liquidDrops().front();
        struct Query { b3BodyId body{}; } query;
        auto filter=b3DefaultQueryFilter(); filter.maskBits=viewer::liquidDropCategory;
        b3World_OverlapAABB(world->id(),{{drop.center.x-.1f,drop.center.y-.1f,drop.center.z-.1f},
            {drop.center.x+.1f,drop.center.y+.1f,drop.center.z+.1f}},filter,
            [](b3ShapeId shape,void* context) {
                static_cast<Query*>(context)->body=b3Shape_GetBody(shape); return false;
            },&query);
        require(b3Body_IsValid(query.body),"Could not find the poured parcel body");
        b3Body_SetLinearVelocity(query.body,{0,-200,0});
    }
};
void mappedWater() {
    auto model = floorModel();
    model.draws.push_back({0,glm::translate(glm::mat4(1),{0,.5f,0}),"water_surface_test"});
    auto simulation = std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems items(simulation);
    viewer::CollisionWorld collision(model);
    viewer::PhysicsScene scene(simulation,collision,{-10,-1,-10},{10,10,10});
    const auto rag=viewer::loadItem(root/"storage/items","rag");
    const auto removed=items.add(rag,1,{}, {-2,.75f,0});
    const auto dry=*items.prop(items.add(rag,1,{}, {2,.75f,0}));
    const auto wet=*items.prop(items.add(rag,1,{}, {0,.75f,0}));
    require(items.erase(removed),"Could not compact ground cloth slots");
    items.prepare(scene);
    items.prepare(scene);
    require(items.find(wet)->item.hasTag("soaked_water") && !items.find(dry)->item.hasTag("soaked_water") &&
            std::abs(wet.mass()-2*dry.mass())<.001f,"Mapped water must soak loose cloth exactly once");
}
void carriedCloth() {
    auto inventory = viewer::loadPlayerInventory(root);
    const auto torch = inventory.find(loadoutId("rags"))->withTag("soaked_gasoline").withPartTag(0,"soaked_gasoline");
    require(inventory.setItemTags(torch) && viewer::itemHasTorchParts(*inventory.find(loadoutId("rags"))),
            "Fuel-soaked rag fixture did not burn");
    const auto mass = inventory.carriedMassKg();
    require(viewer::soakCarriedCloth(inventory) && !viewer::soakCarriedCloth(inventory),
            "Immersion must soak each carried absorbent part exactly once");
    require(inventory.find(loadoutId("rags"))->hasTag("soaked_water") && inventory.quantity(loadoutId("rags"))==4 &&
            !viewer::itemHasTorchParts(*inventory.find(loadoutId("rags"))) && !inventory.find(loadoutId("pistol"))->hasTag("soaked_water") &&
            inventory.carriedMassKg()>mass, "Water should douse the torch, preserve stacks and add cloth mass");
}
void nativeClothAbsorption() {
    for (const auto* liquid: {"gasoline","water","alcohol"}) for (const auto* definition: {"rag","bandage"}) {
        Fixture fixture;
        const auto cloth=viewer::loadItem(root/(std::string(definition)=="rag" ? "storage/items" : "storage/medical"),definition);
        const auto id=fixture.items.add(cloth,1,{}, {.075f,1,0});
        const auto prop=*fixture.items.prop(id);
        fixture.world->parkCraftingProp(bodyOf(prop,fixture.world));
        fixture.emitOne(liquid);
        fixture.accelerateParcel();
        fixture.step();
        const auto& soaked=fixture.items.find(prop)->item;
        const auto tag="soaked_"+std::string(liquid);
        require(soaked.hasTag(tag) && tagged(soaked.inventory().model.parts[0],tag),
            "Liquid hitting cloth must add both the item and actual cloth-part string tags");
        require(!soaked.custom() && soaked.prototype()==cloth.prototype() && soaked.inventory().type==cloth.inventory().type,
            "Soaking native cloth must retain its definition, quantity category and provenance");
        require(fixture.items.liquidDrops().empty() && fixture.items.liquidStains().empty(),
            "An absorbed sphere must disappear exactly once without creating a floor stain");
        for (int tick=0;tick<30;++tick) fixture.step();
        require(fixture.items.liquidDrops().empty() && fixture.items.liquidStains().empty(),
            "An absorbed sphere must not publish a delayed duplicate landing");
    }
}
viewer::Item mixedItem() {
    const auto rag=viewer::loadItem(root/"storage/items","rag");
    viewer::ItemModelConfig model; model.massKg=1.04f;
    viewer::ItemModelPart metal; metal.name="metal"; metal.material="steel"; metal.massKg=1;
    metal.center={-.1f,0,0}; metal.size={.08f,.02f,.08f}; model.parts.push_back(metal);
    auto cloth=rag.inventory().model.parts.front(); cloth.center={.1f,0,0}; cloth.size={.08f,.02f,.08f};
    model.parts.push_back(cloth);
    return rag.withModel(model);
}
void exactCraftedPart() {
    for (const bool hitCloth:{false,true}) {
        Fixture fixture;
        const auto item=mixedItem();
        const auto id=fixture.items.add(item,0,{}, {hitCloth ? -.025f : .175f,1,0});
        const auto prop=*fixture.items.prop(id);
        fixture.world->parkCraftingProp(bodyOf(prop,fixture.world));
        fixture.emitOne("gasoline"); fixture.accelerateParcel(); fixture.step();
        const auto& result=fixture.items.find(prop)->item;
        require(!tagged(result.inventory().model.parts[0],"soaked_gasoline"),
            "A solid nonabsorbent part must not gain another part's soaking tag");
        require(tagged(result.inventory().model.parts[1],"soaked_gasoline")==hitCloth &&
                result.hasTag("soaked_gasoline")==hitCloth,
            "Multipart soaking must follow the contacted cloth shape, not the crafted item's broad bounds");
        // The sweep must soak held cloth within this tick. A parcel that misses
        // cloth may need later solves to publish its actual floor manifold.
        if (!hitCloth)
            for (int tick=0;tick<120 && !fixture.items.liquidDrops().empty();++tick) fixture.step();
        require(fixture.items.liquidDrops().empty() &&
                (hitCloth ? fixture.items.liquidStains().empty() : fixture.items.liquidStains().size()==1),
            "Unabsorbed liquid must retain the ordinary floor-stain path");
    }
}
void colliderIdentity() {
    const auto world=std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(world);
    const std::vector<viewer::PropCollider> parts{
        {viewer::PropColliderShape::Box,{-.2f,0,0},{.1f,.1f,.1f},0},
        {viewer::PropColliderShape::Box,{.2f,0,0},{.1f,.1f,.1f},0}};
    const auto index=boxes.addCompound({0,1,0},parts);
    const auto first=boxes.colliderShape(index,0),second=boxes.colliderShape(index,1);
    const auto body=b3Shape_GetBody(first);
    require(boxes.colliderIndex(index,first)==0 && boxes.colliderIndex(index,second)==1,
        "A prop must keep authored part identity independently of Box3D's shape-list order");
    auto definition=b3DefaultShapeDef(); definition.isSensor=true; definition.density=0; definition.filter.maskBits=0;
    const b3Sphere sphere{{},.1f};
    const auto sensor=b3CreateSphereShape(body,&definition,&sphere);
    require(!boxes.colliderIndex(index,sensor),"Attached sensors must not masquerade as an authored collider part");
    boxes.replaceColliders(index,parts);
    require(!b3Shape_IsValid(first) && !b3Shape_IsValid(second) && !b3Shape_IsValid(sensor) &&
        boxes.colliderIndex(index,boxes.colliderShape(index,0))==0 && boxes.colliderIndex(index,boxes.colliderShape(index,1))==1,
        "Replacing shapes must atomically refresh the authored-part identity mapping");
}
}
int main() {
    try { mappedWater(); carriedCloth(); nativeClothAbsorption(); exactCraftedPart(); colliderIdentity(); std::cout<<"Liquid absorption checks passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
