#include "inventory/crafted_item.hpp"
#include "inventory/item_config.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class Action> void rejects(Action action,const char* message) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
}
int main() {
    const auto directory=std::filesystem::temp_directory_path()/
        ("gd-crafted-item-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        const std::filesystem::path root(VIEWER_ITEM_ROOT);
        const auto base=viewer::loadItem(root/"storage/items","broom");
        require(!base.custom(),"A catalog definition must not require per-instance transfer data");
        auto model=base.inventory().model;
        model.parts[0].rotation=glm::angleAxis(.4f,glm::normalize(glm::vec3(1,2,0)));
        model.parts[0].tags={"rag","absorbent","soaked_gasoline"};
        const std::vector<viewer::ItemGrip> grips{{{.025f,.35f,-.03f},glm::angleAxis(.7f,glm::vec3(0,1,0))},
            {{0,.7f,.01f},glm::quat(1,0,0,0)}};
        const auto item=base.withCrafting(model,grips).withId(std::numeric_limits<viewer::ItemId>::max());
        require(item.custom() && item.crafted() && !item.inventory().stackable && item.prototype()=="broom" && item.grips().size()==2,
            "Crafting must retain provenance and both local grip frames as one nonstackable item");
        require(item.grips()[0].position==grips[0].position && std::abs(glm::dot(item.inventory().model.parts[0].rotation,model.parts[0].rotation))>.999999f,
            "Crafting must retain the exact authored grip and rotated part");
        require(item.withId(104).grips().size()==2,"Assigning an instance ID discarded grip metadata");
        rejects([&] { item.withId(0); },"Zero must remain reserved for unissued definitions");
        for (const auto* invalid : {"0", "012", "1a", "-1", "18446744073709551616"})
            require(!viewer::parseItemId(invalid),"Invalid instance number accepted");
        const auto resized=item.withFootprint(3,4);
        require(resized.inventory().width==3 && resized.inventory().height==4 && item.inventory().width==base.inventory().width &&
                resized.id()==item.id() && resized.prototype()==item.prototype() && resized.tags()==item.tags() && resized.custom() &&
                resized.grips().size()==2 && resized.grips()[0].position==item.grips()[0].position &&
                resized.inventory().model.parts[0].center==item.inventory().model.parts[0].center,
            "Changing an immutable footprint must retain the item's model, provenance, tags and grips");
        rejects([&] { item.withFootprint(17,1); },"Footprints exceeding the inventory format limit must be rejected");
        const auto path=directory/(std::to_string(item.id())+".toml");
        viewer::saveCraftedItem(path,item);
        const auto loaded=viewer::loadCraftedItem(path);
        require(loaded.id()==item.id() && loaded.prototype()==item.prototype() && loaded.grips().size()==2 &&
                glm::distance(loaded.grips()[0].position,grips[0].position)<1e-7f &&
                std::abs(glm::dot(loaded.grips()[0].rotation,grips[0].rotation))>.999999f &&
                std::abs(glm::dot(loaded.inventory().model.parts[0].rotation,model.parts[0].rotation))>.999999f,
            "Durable save/reload discarded the grip or rotated model part");
        require(loaded.inventory().model.parts[0].tags==model.parts[0].tags &&
                loaded.withModel(model).inventory().model.parts[0].tags==model.parts[0].tags,
            "Model replacement, crafting and durable saves must preserve soaked component identity");
        require(viewer::craftedItemPrototype(path)=="broom","Saved provenance could not be inspected");
        std::ifstream input(path,std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(input),{}};
        require(bytes.find('\r')==std::string::npos,"Crafted save must use LF on every platform");
        require(loaded.inventory().model.parts[0].massKg==.12f && loaded.inventory().model.parts[1].massKg==.11f &&
                loaded.inventory().model.parts[2].massKg==.40f && !loaded.inventory().meleeDamage,
            "Saving must preserve each component mass without inventing a damage override");
        auto updated=grips; updated[0].position.x=.1f;
        viewer::saveCraftedItem(path,base.withCrafting(model,updated).withId(item.id()));
        require(viewer::loadCraftedItem(path).grips()[0].position.x==.1f,"Atomic replacement retained an obsolete grip");
        for (const auto& entry:std::filesystem::directory_iterator(directory))
            require(entry.path()==path,"Saving left a temporary definition behind");
        require(bytes.find("schema_version = 6")!=std::string::npos,"New custom saves must explicitly declare schema 6");
        auto legacyModel=model;
        for (auto& part:legacyModel.parts) { part.massKg.reset(); part.tags.clear(); }
        const auto legacyPath=directory/"legacy.toml";
        viewer::saveCraftedItem(legacyPath,base.withCrafting(legacyModel,grips).withId(106));
        std::ifstream legacyInput(legacyPath,std::ios::binary);
        const std::string legacyBytes{std::istreambuf_iterator<char>(legacyInput),{}};
        legacyInput.close();
        const auto inferred=viewer::loadCraftedItem(legacyPath);
        require(inferred.grips().size()==2 && !inferred.inventory().model.parts[0].massKg && !inferred.inventory().meleeDamage &&
                inferred.inventory().model.parts[0].bladeEdges.empty() && !inferred.inventory().model.parts[0].thrustPoint,
            "Current definitions must support inferred masses and damage without inventing colliders");
        for (const auto* schema : {"1", "2", "3", "4", "5"}) {
            auto legacy=legacyBytes;
            legacy.replace(legacy.find("schema_version = 6"),std::string("schema_version = 6").size(),
                std::string("schema_version = ")+schema);
            { std::ofstream output(legacyPath); output<<legacy; }
            rejects([&] { viewer::loadCraftedItem(legacyPath); },"Obsolete crafted item schema accepted");
        }
        for (const float amount : {0.f,.35f}) {
            auto config=base.inventory(); config.meleeDamage=amount;
            const auto overridden=viewer::Item("override",config,{},base.tags()).withCrafting(model,grips).withId(107);
            viewer::saveCraftedItem(directory/"override.toml",overridden);
            require(viewer::loadCraftedItem(directory/"override.toml").inventory().meleeDamage==amount &&
                    overridden.withModel(model).inventory().meleeDamage==amount,
                "Explicit damage, including harmless zero, must survive crafting, model replacement and persistence");
        }
        auto invalid=viewer::captureCraftedItem(item);
        invalid.grips[0].rotation={0,0,0,0};
        rejects([&] { viewer::restoreCraftedItem(invalid); },"A zero grip orientation was accepted");
        invalid=viewer::captureCraftedItem(item); invalid.grips.resize(9);
        rejects([&] { viewer::restoreCraftedItem(invalid); },"An unbounded number of grips was accepted");
        invalid=viewer::captureCraftedItem(item); invalid.model.parts[0].center.x=std::numeric_limits<float>::quiet_NaN();
        rejects([&] { viewer::restoreCraftedItem(invalid); },"A nonfinite part was accepted");
        invalid=viewer::captureCraftedItem(item); invalid.model.parts[0].size.x=5;
        rejects([&] { viewer::restoreCraftedItem(invalid); },"An oversized model was accepted");
        invalid=viewer::captureCraftedItem(item); invalid.model.parts[0].massKg.reset();
        rejects([&] { viewer::restoreCraftedItem(invalid); },"Partial explicit part masses were accepted");
        invalid=viewer::captureCraftedItem(item); invalid.model.parts[0].massKg=.2f;
        rejects([&] { viewer::restoreCraftedItem(invalid); },"Part masses disagreeing with the total were accepted");
        invalid=viewer::captureCraftedItem(item); invalid.model.parts[0].massKg=-.12f;
        rejects([&] { viewer::restoreCraftedItem(invalid); },"A negative component mass was accepted");
        invalid=viewer::captureCraftedItem(item); invalid.model.parts[0].tags={"rag","rag"};
        rejects([&] { viewer::restoreCraftedItem(invalid); },"Duplicate component tags were accepted");
        invalid=viewer::captureCraftedItem(item);
        invalid.model.parts[0].thrustPoint=glm::vec3(.12f,.06f,0);
        rejects([&] { viewer::restoreCraftedItem(invalid); },"The narrower top of a frustum must constrain the point");
        invalid=viewer::captureCraftedItem(item);
        invalid.model.parts[0].bladeEdges.resize(viewer::maxBladeEdgesPerPart+1,{glm::vec3(0),glm::vec3(0,.01f,0)});
        rejects([&] { viewer::restoreCraftedItem(invalid); },"An excessive number of cutting lines was accepted");
        invalid=viewer::captureCraftedItem(item); invalid.meleeDamage=std::numeric_limits<float>::quiet_NaN();
        rejects([&] { viewer::restoreCraftedItem(invalid); },"A nonfinite damage override was accepted");
        const auto nail=viewer::loadItem(root/"storage/items","nail").withCrafting(model,grips);
        const auto tape=viewer::loadItem(root/"storage/items","duct_tape").withCrafting(model,grips);
        require(!nail.hasTag("nail") && !tape.hasTag("bind") && tape.hasTag("crafting") && tape.hasTag("melee"),
            "A completed custom assembly must not retain special nail or binding tool behavior");
        viewer::ItemInventoryConfig generic; generic.name="Crate assembly"; generic.type="equipment"; generic.width=2; generic.height=2;
        const auto worldItem=viewer::Item("world_crate",generic,{}, {"wood"}).withCrafting(model,grips).withId(102);
        viewer::saveCraftedItem(directory/"crate.toml",worldItem);
        require(viewer::loadCraftedItem(directory/"crate.toml").prototype()=="world_crate",
            "A generated world object must reload without a catalog definition");
        model.mesh={{{-.05f,0,.05f},{0,0,1},{.2f,.3f,.4f}},{{.05f,0,.05f},{0,0,1},{.4f,.5f,.6f}},{{0,.1f,.05f},{0,0,1},{.6f,.7f,.8f}}};
        const auto ungripped=viewer::Item("world_box",generic,{}, {"wood","crafting"}).withModel(model).withId(103);
        require(ungripped.custom() && !ungripped.crafted() && ungripped.grips().empty() && ungripped.inventory().width==2 &&
                ungripped.inventory().height==2 && ungripped.tags()==std::vector<std::string>{"wood","crafting"} &&
                ungripped.withId(105).custom(),
            "An imported model must preserve its footprint and tags without inventing a combat grip");
        const auto ungrippedPath=directory/"ungripped.toml";
        viewer::saveCraftedItem(ungrippedPath,ungripped);
        const auto imported=viewer::loadCraftedItem(ungrippedPath);
        require(imported.custom() && !imported.crafted() && imported.prototype()=="world_box" && imported.grips().empty() &&
                imported.tags()==ungripped.tags() && imported.inventory().model.mesh.size()==3 &&
                imported.inventory().model.mesh[2].position==model.mesh[2].position && imported.inventory().model.mesh[1].color==model.mesh[1].color,
            "Saving an ungripped item must preserve exact visual triangles, provenance, materials and physical parts");
        require(item.withModel(model).grips().size()==2,"Replacing a complete model must retain its existing grips");
        const auto flattened=viewer::Item("world_canopy",generic,{}, {"canopy","wood"}).withModel(model);
        require(!flattened.hasTag("canopy") && flattened.hasTag("wood"),"A flattened custom model must not redeploy its original canopy structure");
        rejects([&] { base.withCrafting(model,{}); },"Authored combat items must retain at least one grip");
        rejects([&] { viewer::captureCraftedItem(base); },"A plain catalog definition must not masquerade as a custom item");
        invalid=viewer::captureCraftedItem(ungripped); invalid.model.mesh.pop_back();
        rejects([&] { viewer::restoreCraftedItem(invalid); },"An incomplete visual triangle was accepted");
        invalid=viewer::captureCraftedItem(ungripped); invalid.model.mesh.resize(4096);
        rejects([&] { viewer::restoreCraftedItem(invalid); },"An unbounded visual mesh was accepted");
        invalid=viewer::captureCraftedItem(ungripped); invalid.model.mesh[0].normal={0,0,0};
        rejects([&] { viewer::restoreCraftedItem(invalid); },"A zero visual normal was accepted");
        invalid=viewer::captureCraftedItem(ungripped); invalid.model.mesh[1].position=invalid.model.mesh[0].position;
        rejects([&] { viewer::restoreCraftedItem(invalid); },"A degenerate visual triangle was accepted");
        std::ofstream(directory/"invalid.toml")<<"schema_version=4\n";
        rejects([&] { viewer::loadCraftedItem(directory/"invalid.toml"); },"An incompatible crafted save schema was accepted");
        std::filesystem::remove_all(directory);
        std::cout<<"Crafted item persistence checks passed\n";
    } catch (const std::exception& error) {
        std::error_code ignored; std::filesystem::remove_all(directory,ignored);
        std::cerr<<error.what()<<'\n'; return 1;
    }
}
