#include "loadout_ids.hpp"
#include "acoustics.hpp"
#include "physics_impacts.hpp"
#include "physics_grab.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "box_layer.hpp"
#include "collision_world.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "item_model_geometry.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Model ground(bool terrain) {
    viewer::Model model;
    viewer::Primitive p;
    for (const auto point : {glm::vec3(-5,0,-5),glm::vec3(-5,0,5),glm::vec3(5,0,5),glm::vec3(5,0,-5)}) {
        viewer::Vertex vertex; vertex.position=point; p.vertices.push_back(vertex);
    }
    p.indices={0,1,2,0,2,3};
    model.primitives.push_back(p);
    model.draws.push_back({0,glm::mat4(1),terrain ? "terrain" : "floor"});
    model.boundsMin={-5,-1,-5}; model.boundsMax={5,6,5};
    return model;
}
void drops(bool terrain, bool tree, bool unclassified = false) {
    auto physics=std::make_shared<viewer::PhysicsWorld>(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage");
    auto model=ground(terrain);
    if (unclassified) model.draws[0].name="bench";
    std::vector<viewer::TrunkCollider> trunks;
    if (tree) trunks.push_back({{0,0,0},.35f,3});
    viewer::CollisionWorld collision(model,trunks);
    viewer::PhysicsScene scene(physics,collision,model.boundsMin,model.boundsMax);
    scene.ensureNear(model.boundsMin,model.boundsMax);
    viewer::BoxLayer boxes(physics);
    viewer::BoxSpawnMotion motion;
    motion.acoustics="beer_bottle"; motion.mass=.35f;
    motion.velocity={0,-3,0};
    boxes.add({0,tree ? 4.5f : 1.5f,0},{.15f,.3f,.15f},motion);
    std::vector<viewer::PhysicsImpact> events;
    for (int i=0; i<180; ++i) {
        physics->step(1.f/60);
        const auto current=physics->impacts().take();
        if (i<90) events.insert(events.end(),current.begin(),current.end());
        else require(current.empty(),"Settled props must not produce contact chatter");
    }
    require(!events.empty(),"A real physics impact must produce an event");
    require(events.front().sound.hardSurface==((!terrain && !unclassified) || tree),"Wrong sample surface for terrain, floor, tree or unknown geometry");
    require(events.front().sound.material==viewer::AcousticMaterial::glass,"Named doodad acoustic profile was lost");
    require(events.front().noiseDb>0 && events.front().sound.gain>0,"Impact must carry independent hearing and playback levels");
    require(events.size()<8,"A single drop generated repeated triangle/contact noise");
    boxes.remove(0);
    motion.acoustics="stone";
    boxes.add({2,1.5f,0},{.2f,.2f,.2f},motion);
    bool stone=false;
    for (int i=0; i<60; ++i) {
        physics->step(1.f/60);
        for (const auto& event : physics->impacts().take()) stone |= event.sound.material==viewer::AcousticMaterial::rock;
    }
    require(stone,"A recycled body must use its new acoustic profile");
}
void groundItemDrops(const std::filesystem::path& storage) {
    using viewer::AcousticMaterial;
    using viewer::FurnitureKind;
    auto world=std::make_shared<viewer::PhysicsWorld>(storage);
    auto model=ground(false);
    viewer::CollisionWorld collision(model);
    viewer::PhysicsScene scene(world,collision,model.boundsMin,model.boundsMax);
    scene.ensureNear(model.boundsMin,model.boundsMax);
    viewer::GroundItems items(world);
    const auto drop=[&](const viewer::Item& item, std::optional<float> fillLitres={}) {
        const auto& model=item.inventory().model;
        float halfHeight=.04f;
        if (!model.parts.empty()) {
            const auto bounds=viewer::itemModelBounds(model);
            halfHeight=(bounds.maximum.y-bounds.minimum.y)*.5f;
        }
        // Weapon IDs must match their gameplay definitions. Stacks and
        // furnishings retain their acoustic ID across inventory renames.
        const auto id=items.add(item.inventory().type=="weapon" ? item : item.withId(102),
                                1,{}, {0,.65f+halfHeight,0});
        if (fillLitres)
            require(items.setLiquidFill(id,*fillLitres),"Changing the fill must rebuild the bottle colliders");
        for (int step=0;step<60;++step) {
            world->step(viewer::PhysicsWorld::fixedStepSeconds);
            const auto hits=world->impacts().take();
            if (hits.empty()) continue;
            const auto& sound=hits.front().sound;
            require(sound.hardSurface && sound.gain>0 && !world->impacts().takeNoises().empty(),
                    "A floor drop must produce both playback and hearing events");
            items.erase(id);
            return sound;
        }
        throw std::runtime_error("Silent ground item drop: "+item.prototype());
    };
    const auto bottle=viewer::loadItem(storage/"items","bottle");
    const auto empty=drop(bottle), filled=drop(bottle,.5f);
    const auto drained=drop(bottle.withLiquidFill(.5f),0.f);
    require(filled.material==AcousticMaterial::plastic && filled.hollowness<empty.hollowness &&
            filled.size>empty.size && drained.size==empty.size && drained.hollowness==empty.hollowness,
            "Filling a plastic bottle must lower and damp its knock until emptied");
    const auto can=viewer::loadItem(storage/"items","gasoline_can");
    require(drop(can).hollowness<drop(can.withLiquidFill(0)).hollowness,
            "A can's starting liquid must damp the shell before any pour");
    require(drop(viewer::loadItem(storage/"items","plastic_dustpan")).material==AcousticMaterial::plastic &&
            drop(viewer::furnitureItem(FurnitureKind::LaundryBasket)).material==AcousticMaterial::plastic &&
            drop(viewer::furnitureItem(FurnitureKind::PartsBin)).material==AcousticMaterial::plastic,
            "Thin polymer shells should use plastic contacts");
    require(drop(viewer::loadItem(storage/"items","knife")).material==AcousticMaterial::blade &&
            drop(viewer::loadItem(storage/"items","hammer")).material==AcousticMaterial::tool &&
            drop(viewer::loadItem(storage/"weapons","pistol")).material==AcousticMaterial::mechanical &&
            drop(viewer::loadItem(storage/"medical","painkiller")).material==AcousticMaterial::rattle,
            "Blades, heavy tools, firearms and loose pills need distinct recordings");
    for (const auto* name:{"pistol_rounds","smg_rounds","sniper_rounds","shotgun_shells"})
        require(drop(viewer::loadItem(storage/"ammo",name)).material==AcousticMaterial::brass,
                "Dropped ammunition should use cartridge sounds");
    const auto reserve=drop(viewer::loadItem(storage/"ammo","he_grenades"));
    const auto equipped=drop(viewer::loadItem(storage/"weapons","he_grenade"));
    require(reserve.material==AcousticMaterial::metal && reserve.material==equipped.material &&
            reserve.size==equipped.size && reserve.hollowness==equipped.hollowness && reserve.gain==equipped.gain,
            "A single reserve grenade should sound like the equipped grenade");
    require(drop(viewer::furnitureItem(FurnitureKind::Television)).material==AcousticMaterial::electronics &&
            drop(viewer::furnitureItem(FurnitureKind::Refrigerator)).material==AcousticMaterial::appliance,
            "Electronics and heavy appliances need distinct impact recordings");
    const auto pillow=drop(viewer::furnitureItem(FurnitureKind::Pillow));
    const auto mug=drop(viewer::furnitureItem(FurnitureKind::Mug));
    const auto plate=drop(viewer::furnitureItem(FurnitureKind::Plate));
    const auto chair=drop(viewer::furnitureItem(FurnitureKind::Chair));
    const auto toolbox=drop(viewer::furnitureItem(FurnitureKind::Toolbox));
    const auto plant=drop(viewer::furnitureItem(FurnitureKind::PottedPlant));
    require(pillow.material==AcousticMaterial::padded && pillow.hollowness==0 && pillow.gain<mug.gain &&
            mug.material==AcousticMaterial::ceramic && plate.material==mug.material &&
            chair.material==AcousticMaterial::wood && toolbox.material==AcousticMaterial::mechanical &&
            plant.material==AcousticMaterial::ceramic,
            "Renamed furnishings must sound like their materials when dropped");
    require(mug.size<plate.size && mug.hollowness>plate.hollowness,
            "The mug should be smaller and more resonant than a flat plate");
    for (const auto kind:viewer::furnitureKinds) {
        const auto& item=viewer::furnitureItem(kind);
        const auto directory=std::filesystem::is_regular_file(storage/"items"/(item.prototype()+".inventory.toml"))
            ? "items" : "furniture";
        if (item.inventory().acoustics!=item.prototype() ||
            !std::filesystem::is_regular_file(storage/directory/(item.prototype()+".acoustics.toml")))
            throw std::runtime_error("Missing furniture acoustics: "+item.prototype());
    }
}
void canopyDrops(const std::filesystem::path& storage) {
    auto world=std::make_shared<viewer::PhysicsWorld>(storage);
    auto model=ground(false);
    viewer::CollisionWorld collision(model);
    viewer::PhysicsScene scene(world,collision,model.boundsMin,model.boundsMax);
    scene.ensureNear(model.boundsMin,model.boundsMax);
    viewer::GroundItems items(world);
    const auto canopy=viewer::loadItem(storage/"items","canopy");
    for (float x:{-2.f,2.f}) items.add(canopy,0,{}, {x,.65f,0});
    for (int step=0;step<40;++step) world->step(viewer::PhysicsWorld::fixedStepSeconds);
    const auto hits=world->impacts().take();
    require(hits.size()==2 && world->impacts().takeNoises().size()==2 &&
            hits[0].sound.position.x*hits[1].sound.position.x<0,
            "Two flat canopies must each emit one contact and one hearing event");
    for (const auto& hit:hits)
        require(hit.sound.material==viewer::AcousticMaterial::fabric && hit.sound.hardSurface,
                "Canopy panels should play the fabric landing on the contacted surface");
}
void initialSettling() {
    auto world=std::make_shared<viewer::PhysicsWorld>();
    auto model=ground(true);
    viewer::CollisionWorld collision(model);
    viewer::PhysicsScene scene(world,collision,model.boundsMin,model.boundsMax);
    scene.ensureNear(model.boundsMin,model.boundsMax);
    viewer::BoxLayer boxes(world);
    const auto drop=[&](float x,float height=.5f) { return boxes.add({x,height,0},glm::vec3(.2f)); };
    const auto advance=[&](int steps) {
        for (int i=0;i<steps;++i) world->step(viewer::PhysicsWorld::fixedStepSeconds);
    };
    const auto untouched=drop(-3);
    drop(-3,1.1f); // A second generated item lands on the first.
    const auto grabbed=drop(-1), pushed=drop(1);
    boxes.markInitialSettling(untouched);
    drop(3); // A normal player drop during exactly the same physics steps.
    { viewer::PhysicsGrab grab(boxes.prop(grabbed),{},100.f); }
    boxes.applyImpulse(pushed,{0,-3,0},boxes.pose(pushed).center);
    advance(29);
    const auto heard=world->impacts().takeNoises();
    const auto audible=world->impacts().take();
    for (const float x:{-3.f,-1.f,1.f,3.f}) {
        const auto expected=x!=-3.f;
        require(std::any_of(heard.begin(),heard.end(),[&](const auto& e){return std::abs(e.position.x-x)<.25f;})==expected,
            "Only passive placement should be quiet to AI");
        require(std::any_of(audible.begin(),audible.end(),[&](const auto& e){return std::abs(e.sound.position.x-x)<.25f;})==expected,
            "Player drop, grab and push must be audible during initial settling");
    }

    // An outside moving body must immediately restore both participants'
    // impacts. Use different masses to exercise the real dynamic contact path.
    const auto placed=drop(0,.11f);
    boxes.markInitialSettling(placed);
    viewer::BoxSpawnMotion motion;
    motion.velocity={0,-3,0}; motion.mass=1;
    boxes.add({0,.6f,0},glm::vec3(.2f),motion);
    advance(10);
    const auto hits=world->impacts().takeNoises();
    require(std::count_if(hits.begin(),hits.end(),[](const auto& e){return std::abs(e.position.x)<.2f;})>=2,
            "External collision during settling must still produce impacts on both bodies");
    world->impacts().take();

    const auto recycled=drop(2);
    boxes.markInitialSettling(recycled);
    boxes.remove(recycled);
    drop(2);
    const auto slow=drop(-2,6.f); // First passive impact after more than one second.
    drop(4,55.f); // Artificially long fall to exercise the upper bound.
    boxes.markInitialSettling(slow);
    advance(230);
    const auto later=world->impacts().takeNoises();
    require(std::none_of(later.begin(),later.end(),[](const auto& e){return std::abs(e.position.x+2)<.25f;}),
            "An untouched item still settling after one second should remain quiet");
    for (const float x:{2.f,4.f})
        require(std::any_of(later.begin(),later.end(),[&](const auto& e){return std::abs(e.position.x-x)<.25f;}),
                "A reused body or a long fall must not inherit quiet placement");
}
void sleepEndsSettling() {
    auto world=std::make_shared<viewer::PhysicsWorld>();
    auto definition=b3DefaultBodyDef();
    auto shape=b3DefaultShapeDef();
    shape.filter.categoryBits=viewer::ordinaryBodyCategory;
    const auto hull=b3MakeBoxHull(1,.05f,1);
    const auto ground=b3CreateBody(world->id(),&definition);
    b3CreateHullShape(ground,&shape,&hull.base);
    definition.position.y=.4f;
    const auto shelf=b3CreateBody(world->id(),&definition);
    b3CreateHullShape(shelf,&shape,&hull.base);
    viewer::BoxLayer boxes(world);
    const auto item=boxes.add({0,.55f,0},glm::vec3(.2f));
    boxes.markInitialSettling(item);
    for (int step=0;step<36;++step) world->step(viewer::PhysicsWorld::fixedStepSeconds);
    require(!boxes.prop(item).awake() && world->impacts().takeNoises().empty() && world->impacts().take().empty(),
            "The item must sleep quietly on the shelf");
    // Drop the support without touching the item. Its first sleep should
    // already have restored impacts, even within the first second.
    b3DestroyBody(shelf);
    boxes.wake();
    for (int step=0;step<23;++step) world->step(viewer::PhysicsWorld::fixedStepSeconds);
    require(!world->impacts().takeNoises().empty() && !world->impacts().take().empty(),
            "A new fall after first sleep must be audible immediately");
    b3DestroyBody(ground);
}
void gameplayBypassesPlaybackBudget() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    const auto definition = b3DefaultBodyDef();
    const auto floor = b3CreateBody(world->id(),&definition);
    const auto hull = b3MakeBoxHull(100,.1f,2);
    auto shape = b3DefaultShapeDef();
    // The Box3D default includes the private ragdoll floor bit, which
    // excludes ordinary props from contact in the shared world.
    shape.filter.categoryBits=viewer::ordinaryBodyCategory;
    b3CreateHullShape(floor,&shape,&hull.base);
    viewer::BoxLayer boxes(world);
    viewer::BoxSpawnMotion motion; motion.velocity = {0,-3,0};
    for (int i = 0; i < 80; ++i) boxes.add({float(i-40),1,0},{.1f,.1f,.1f},motion);
    bool overflow = false;
    for (int i = 0; i < 45; ++i) {
        world->step(1.f/60);
        const auto playback = world->impacts().take();
        const auto gameplay = world->impacts().takeNoises();
        if (gameplay.size() == 80) {
            require(playback.size()==64,"The full playback budget should be used for simultaneous impacts");
            overflow = true;
        }
    }
    require(overflow,"Simultaneous physical sounds must reach gameplay even when playback drops events");
    b3DestroyBody(floor);
}
void category(std::uint64_t category) {
    auto world=std::make_shared<viewer::PhysicsWorld>();
    const auto def=b3DefaultBodyDef();
    const auto floor=b3CreateBody(world->id(),&def);
    const auto hull=b3MakeBoxHull(5,.1f,5);
    auto shape=b3DefaultShapeDef(); shape.filter.categoryBits=category;
    b3CreateHullShape(floor,&shape,&hull.base);
    viewer::BoxLayer boxes(world);
    viewer::BoxSpawnMotion motion; motion.velocity={0,-3,0};
    boxes.add({0,1,0},{.2f,.2f,.2f},motion);
    bool found=false;
    for (int i=0;i<45;++i) {
        world->step(1.f/60);
        for (const auto& noise : world->impacts().takeNoises())
            require((noise.audience == viewer::NoiseAudience::playersOnly) == (category == viewer::zombieAttackBodyCategory),
                "Gameplay impact stream lost its player-only audience");
        for(const auto& e:world->impacts().take()) {
            found=true;
            require(e.sound.hardSurface==((category & (viewer::hardImpactCategory | viewer::doorBodyCategory | viewer::vehicleBodyCategory)) != 0),
                "Car/door/unknown surface classification is wrong");
            require((e.audience == viewer::NoiseAudience::playersOnly) == (category == viewer::zombieAttackBodyCategory),
                "An item struck by a zombie must not feed its impact noise back into AI hearing");
        }
    }
    require(found,"Synthetic collision did not generate a hit");
    b3DestroyBody(floor);
}
}
int main() {
    try {
        const auto storage=std::filesystem::path(VIEWER_ITEM_ROOT)/"storage";
        for(const auto& file:viewer::acousticConfigFiles(storage)) viewer::loadAcousticConfig(file);
        for(const auto& directory:{"weapons","ammo","items","medical"})
            for(const auto& entry:std::filesystem::directory_iterator(storage/directory)) {
                const auto name=entry.path().filename().string();
                const std::string suffix=".inventory.toml";
                if(name.size()>suffix.size() && name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0)
                    require(std::filesystem::exists(entry.path().parent_path()/(name.substr(0,name.size()-suffix.size())+".acoustics.toml")),
                            "An equippable definition is missing its acoustic sidecar");
            }
        const auto inventory=viewer::loadInventoryContents(VIEWER_ITEM_ROOT);
        require(inventory.owned.at(loadoutId("pistol_rounds_1")).inventory().acoustics=="pistol_rounds",
                "An ammo instance must retain its definition's acoustic ID");
        const auto renamed=inventory.owned.at(loadoutId("pistol_rounds_1")).withId(101);
        require(renamed.inventory().acoustics=="pistol_rounds","Transferred stacks lost their acoustic ID");
        viewer::AcousticConfig c;
        const auto low=viewer::makeImpactSound(c,1,1,1,false,{});
        const auto fast=viewer::makeImpactSound(c,1,5,1,false,{});
        const auto heavy=viewer::makeImpactSound(c,4,1,1,false,{});
        require(fast.gain>low.gain && fast.sharpness>low.sharpness && heavy.gain>low.gain,
                "Speed and mass must affect the impact sound");
        require(viewer::impactNoiseDb(c,1,5)>viewer::impactNoiseDb(c,1,1),"Stronger impacts must be heard farther away");
        auto bad=low; bad.size=std::numeric_limits<float>::quiet_NaN();
        require(!viewer::validImpactSound(bad),"Nonfinite acoustic parameters must be rejected");
        drops(true,false); drops(false,false); drops(true,true); drops(false,false,true);
        groundItemDrops(storage);
        canopyDrops(storage);
        category(viewer::ordinaryBodyCategory); category(viewer::doorBodyCategory); category(viewer::vehicleBodyCategory);
        category(viewer::zombieAttackBodyCategory);
        initialSettling();
        sleepEndsSettling();
        gameplayBypassesPlaybackBudget();
        std::cout << "Acoustic profiles, physical hit events, surface selection and stack identity passed\n";
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
