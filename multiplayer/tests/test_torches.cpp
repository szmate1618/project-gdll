#include "server/world.hpp"
#include "client/flashlights.hpp"
#include "inventory/item_config.hpp"
#include "inventory/crafted_item.hpp"
#include "torch_item.hpp"
#include "water_interaction.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
Snapshot wire(const Snapshot& snapshot) {
    const auto bytes=encode(snapshot);
    return std::get<Snapshot>(decode(bytes.data(),bytes.size()));
}
const PlayerState& state(const Snapshot& snapshot,std::uint32_t id) {
    const auto found=std::find_if(snapshot.players.begin(),snapshot.players.end(),[&](const auto& player) { return player.id==id; });
    if (found==snapshot.players.end()) throw std::runtime_error("Torch holder is missing from its observer snapshot");
    return *found;
}
viewer::Item clothTorch(const std::filesystem::path& root,const std::string& liquid) {
    const auto broom=viewer::loadItem(root/"storage/items","broom");
    auto model=broom.inventory().model;
    const auto rag=viewer::loadItem(root/"storage/items","rag");
    auto cloth=rag.inventory().model.parts.front();
    cloth.name="rag_binding"; cloth.center={0,.55f,0}; cloth.tags.push_back("soaked_"+liquid);
    model.massKg+=rag.inventory().model.massKg;
    model.parts.push_back(cloth);
    return broom.withCrafting(std::move(model),{{{0,.25f,0},{1,0,0,0}}});
}
void authoritativeTorchPolicy(const std::filesystem::path& asset) {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    Options options; options.map=asset; options.zombieCount=0; options.dogCount=0;
    options.trees=options.forests=options.cars=options.birds=false;
    Scene scene(options);
    World world(scene);
    const auto holder=world.join(),observer=world.join();
    auto& player=const_cast<ServerPlayer&>(world.players().at(holder));
    player.held.flashlight=true;

    const auto gasoline=scene.groundItems->instances().create(clothTorch(root,"gasoline"));
    const auto& items=player.inventory.items();
    const auto broom=std::find_if(items.begin(),items.end(),[](const auto& item) { return item.second.prototype()=="broom"; });
    require(broom!=items.end(),"Missing broom fixture");
    const auto placement=player.inventory.placements().at(broom->first);
    require(player.inventoryDrag.pickUp(broom->first) && player.inventoryDrag.release() &&
            player.inventory.insert(gasoline,0,placement) && player.weapons.equipCrafted(player.inventory,gasoline.id()),
            "Could not equip the fuel-soaked crafted torch");
    const auto own=wire(world.snapshot(holder));
    require(state(own,holder).equippedCrafted() && !state(own,holder).visibleCrafted,
        "An owner with a full inventory record must use the stored model");
    require(player.inventoryDrag.pickUp(gasoline.id()),"Could not move the lit torch");
    const auto moving=wire(world.snapshot(holder));
    require(!state(moving,holder).inventoryState && state(moving,holder).visibleCrafted &&
            state(moving,holder).visibleCrafted->id==gasoline.id(),"A drag must keep the active torch visible");
    player.inventoryDrag.cancel();
    const auto lit=wire(world.snapshot(observer));
    const auto& torchState=state(lit,holder);
    require(!torchState.flashlight && player.held.flashlight && torchState.visibleCrafted.has_value(),
        "Equipped fuel-soaked cloth must suppress the published beam while retaining the player's toggle preference");
    const auto restored=viewer::restoreCraftedItem(*torchState.equippedCrafted());
    require(viewer::itemHasTorchParts(restored) &&
            restored.inventory().model.parts.back().tags==gasoline.inventory().model.parts.back().tags &&
            remoteFlashlights(lit.players,observer).empty(),
        "Wire transfer must retain soaked component identity and prevent an observer from drawing a torch holder's flashlight");

    require(viewer::soakCarriedCloth(player.inventory),"Could not soak the stored torch");
    player.weapons.syncAmmo(player.inventory);
    const auto wet=wire(world.snapshot(observer));
    const auto& wetState=state(wet,holder);
    require(wetState.flashlight && wetState.equippedCrafted() && wetState.equippedItem==gasoline.id() &&
            !viewer::itemHasTorchParts(viewer::restoreCraftedItem(*wetState.equippedCrafted())) &&
            remoteFlashlights(wet.players,observer).size()==1,
        "Water-soaked cloth must preserve its metadata without suppressing the normal flashlight");

    require(player.inventory.setItemTags(gasoline) && player.weapons.equipCrafted(player.inventory,gasoline.id()) &&
            player.weapons.equip(0),"Could not switch from torch to pistol");
    const auto pistol=wire(world.snapshot(observer));
    require(state(pistol,holder).flashlight && !state(pistol,holder).visibleCrafted &&
            remoteFlashlights(pistol.players,observer).size()==1,
        "Switching away must restore the flashlight preference and stop transmitting the torch");
    player.held.flashlight=false;
    require(player.weapons.equipCrafted(player.inventory,gasoline.id()) && player.weapons.equip(0),"Could not repeat the torch switch with the light disabled");
    const auto disabled=wire(world.snapshot(observer));
    require(!state(disabled,holder).flashlight && !player.held.flashlight && remoteFlashlights(disabled.players,observer).empty(),
        "Leaving a torch must not turn on a flashlight that the player had disabled");
}
}
int main(int argc,char** argv) {
    try {
        if (argc!=2) throw std::runtime_error("Test asset argument missing");
        authoritativeTorchPolicy(argv[1]);
        std::cout<<"Multiplayer torch state checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
