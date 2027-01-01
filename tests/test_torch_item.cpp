#include "torch_item.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "weapons.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
void near(glm::vec3 actual,glm::vec3 expected,const char* message) {
    require(glm::distance(actual,expected)<1e-5f,message);
}
viewer::Item clothOnStick(const std::string& liquid) {
    viewer::ItemInventoryConfig config; config.name="Cloth-bound stick"; config.type="equipment";
    config.width=1; config.height=3;
    viewer::ItemModelConfig model; model.massKg=.24f;
    viewer::ItemModelPart stick; stick.name="handle"; stick.material="wood";
    stick.center={0,.2f,0}; stick.size={.03f,.5f,.03f}; stick.massKg=.2f;
    model.parts.push_back(stick);
    viewer::ItemModelPart rag; rag.name="binding"; rag.material="fiber";
    rag.center={.1f,.4f,-.2f}; rag.size={.1f,.02f,.08f}; rag.massKg=.04f;
    rag.tags={"rag","absorbent", "binding_marker"};
    if (!liquid.empty()) rag.tags.push_back("soaked_"+liquid);
    model.parts.push_back(rag);
    return viewer::Item("cloth_stick",config,{}, {"crafting"}).withCrafting(model,{{}});
}
void fuelAndComponentSelection() {
    require(!viewer::itemHasTorchParts(clothOnStick("")),"A dry rag must not burn");
    require(!viewer::itemHasTorchParts(clothOnStick("water")),"A water-soaked rag must stay wet without acting as a torch");
    for (const auto* liquid:{"gasoline","alcohol","ethanol","isopropyl_alcohol"}) {
        const auto item=clothOnStick(liquid);
        require(viewer::itemHasTorchParts(item) && viewer::itemTorchFlames(item,glm::mat4(1)).size()==1,
            "A flammable-soaked rag binding must produce one flame on its actual part");
    }
    const auto water=clothOnStick("water").withTag("absorbent").withTag("soaked_gasoline");
    require(viewer::itemTorchFlames(water,glm::mat4(1)).empty(),
        "Whole-item fuel metadata must not ignite dry or water-soaked parts of a multipart assembly");
    auto steelModel=clothOnStick("gasoline").inventory().model;
    steelModel.parts[1].tags={"steel","soaked_gasoline"};
    const auto steel=clothOnStick("").withCrafting(steelModel,{{}});
    require(!viewer::itemHasTorchParts(steel),"A fuel-tagged solid steel part must not substitute for absorbent cloth");
    const auto bandage=viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/medical","bandage");
    require(!viewer::itemHasTorchParts(bandage.withTag("soaked_gasoline")),
        "A whole-item tag alone cannot ignite a dry bandage");
    const auto fueled = bandage.withPartTag(0,"soaked_gasoline");
    require(viewer::itemHasTorchParts(fueled) && !viewer::itemHasTorchParts(fueled.withPartTag(0,"soaked_water")),
        "Soaking and dousing a single bandage must use the same part as a composite torch");
}
void transformedFlameAnchor() {
    const auto item=clothOnStick("gasoline");
    const auto identity=viewer::itemTorchFlames(item,glm::mat4(1));
    require(identity.size()==1,"The fixture must contain one burning cloth part");
    near(identity[0].point,{.1f,.413f,-.2f},"A flame must begin just above the soaked cloth's top surface");
    const auto frame=glm::rotate(glm::translate(glm::mat4(1),glm::vec3(2,3,4)),glm::radians(90.f),glm::vec3(0,0,1));
    const auto tilted=viewer::itemTorchFlames(item,frame);
    near(tilted[0].point,{1.6f,3.153f,3.8f},
        "Tilting must move the real binding and use its new world-up extent, not rotate a fixed flame offset");
    const auto sideways=viewer::itemTorchFlames(item,glm::mat4(1),{0,0,1});
    near(sideways[0].point,{.1f,.4f,-.157f},
        "A tilted eye frame must place the fire above the cloth along the supplied world-up direction");
    require(tilted[0].seed==identity[0].seed && tilted[0].size>=.16f && tilted[0].size<=.35f,
        "The same burning part must keep its identity and a bounded flame size while rotating");
}
void equippedSelectionAndPersistentLight() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    viewer::PlayerInventory inventory(viewer::loadStorageLoadout(root/"storage"),{});
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    require(!viewer::equippedTorchItem(weapons,inventory),"A selected dry firearm must retain its ordinary lighting");
    const auto torch=clothOnStick("gasoline").withId(101);
    require(inventory.insert(torch,0,{viewer::backpackStorageReference(inventory.storage().backpack->id),0,0}) &&
            weapons.equipCrafted(inventory,torch.id()) && viewer::equippedTorchItem(weapons,inventory),
        "An equipped saved item with a soaked binding must select torch lighting");
    const auto flames=viewer::itemTorchFlames(torch,glm::translate(glm::mat4(1),glm::vec3(0,2,0)));
    for (const double seconds:{0.,100.,10000.}) {
        const auto lights=viewer::torchLights(flames,seconds);
        require(lights.size()==1 && lights[0].color.r>lights[0].color.g && lights[0].color.g>lights[0].color.b &&
            lights[0].color.b>0 && lights[0].range>=4 && lights[0].range<=10,
            "An equipped torch must keep a warm nearby light after the Molotov effect lifetime has elapsed");
        near(lights[0].position,flames[0].point+glm::vec3(0,.08f,0),"Torch light must remain attached to the cloth flame");
    }
    require(weapons.equip(0) && !viewer::equippedTorchItem(weapons,inventory),
        "Switching away from a torch must immediately restore ordinary equipment lighting eligibility");
}
}
int main() {
    try {
        fuelAndComponentSelection(); transformedFlameAnchor(); equippedSelectionAndPersistentLight();
        std::cout<<"Torch part and equipped-light checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
