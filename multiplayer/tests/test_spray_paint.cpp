#include "client/snapshots.hpp"
#include "client/spray_prediction.hpp"
#include "inventory_state.hpp"
#include "server/world.hpp"
#include "action_selection.hpp"
#include "paint_geometry.hpp"
#include "window_layer.hpp"
#include "../../tests/window_fixture.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
using namespace viewer;
void check(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}
Snapshot wire(const Snapshot& snapshot) {
    const auto bytes=encode(snapshot);
    return std::get<Snapshot>(decode(bytes.data(),bytes.size()));
}

void surfaces() {
    auto house=window_fixture::house();
    auto physics=std::make_shared<PhysicsWorld>();
    DoorLayer doors(prepareDoorPanels(house),physics);
    CollisionWorld world(house,{},&doors);
    world.enableWindows(house);
    world.windows()->setObservers({{{2,1.5f,7}}});
    SprayBrush brush;
    const auto aim=[&](float x,float z) { return brush.sample(world,{x,1.5f,z},{0,0,-1},0,tickSeconds); };
    check(!aim(1,8.1f),"Out-of-reach paint");
    check(!aim(0,7),"Closed door took paint");
    check(!brush.sample(world,{1,7,1},{0,-1,0},0,tickSeconds),"Roof took paint");
    check(brush.sample(world,{1,1,7},{0,-1,0},0,tickSeconds).has_value(),"Ground rejected paint");
    Model interior;
    interior_fixture::quad(interior,{-2,3,-2},{-2,3,2},{2,3,2},{2,3,-2},"house_interior");
    interior_fixture::quad(interior,{-2,3,2},{2,3,2},{2,5,2},{-2,5,2},"house_interior");
    world.setRuntimeGeometry(interior);
    check(!brush.sample(world,{0,2,0},{0,1,0},1,tickSeconds),"Ceiling took paint");
    const auto floor=brush.sample(world,{0,4,0},{0,-1,0},1,tickSeconds);
    check(floor && std::abs(floor->to.y-3)<.001f,"Streamed floor rejected paint");
    check(brush.sample(world,{0,4,1},{0,0,1},1,tickSeconds).has_value(),"Interior wall rejected paint");
    std::vector<PaintVertex> slab;
    world.setRuntimeGeometry({});
    appendPaintGeometry(world,*floor,0,slab);
    check(slab.empty(),"Unloaded floor left a floating mark");
    world.setRuntimeGeometry(interior);
    appendPaintGeometry(world,*floor,0,slab);
    check(!slab.empty(),"Reloaded floor lost its mark");
    const auto close=aim(1,6.3f);
    const auto far=aim(1.4f,7.9f);
    check(close && far && close->radius<far->radius && far->from==close->to && far->normal.z>.99f,
          "Brush must widen at range and bridge motion across a wall");
    check(!aim(2.4f,7),"Closed window received paint");
    const auto edge=aim(1.99f,7.8f);
    check(edge && edge->from==edge->to,"A miss must lift the brush");
    std::vector<PaintVertex> mesh;
    appendPaintGeometry(world,*edge,1,mesh);
    check(!mesh.empty() && std::all_of(mesh.begin(),mesh.end(),[](auto v){return v.position.x<=2.001f;}),
          "Decal must clip at the intact window edge");
    BoxLayer boxes(std::make_shared<PhysicsWorld>());
    boxes.add({1,1.5f,6.5f},{.4f,.4f,.2f});
    world.setBoxes(&boxes);
    check(!aim(1,7),"A movable box must block the nozzle");
    const auto left=aim(.7f,7), right=aim(1.3f,7);
    check(left && right && right->from==right->to,"Fast sweep crossed an intervening prop");
}

void gameplay(const char* map) {
    Options options; options.map=map; options.trees=options.forests=false; options.zombieCount=0;
    Scene scene(options);
    const auto& catalog=scene.initialInventory;
    const auto can=scene.groundItems->instances().create(*catalog.definition("spray_beige"));
    const auto poses=scene.groundItems->poses();
    Camera start;
    start.setPosition(scene.spawnEye);
    for (const auto& color:sprayColors) {
        const auto found=std::find_if(poses.begin(),poses.end(),[&](const auto& pose) {
            return pose.entry.item.prototype()==color.id && pose.entry.item.liquidFillLitres()==.4f;
        });
        if (can.prototype()==color.id) {
            check(found==poses.end(),"Campaign paint leaked into free play");
            continue;
        }
        check(found!=poses.end(),"Missing starting spray can");
        auto pack=catalog;
        auto equipped=scene.initialWeapons;
        const auto aim=start.aimed(found->body.center-start.position());
        if (!scene.groundItems->equip(equipped,pack,aim,*scene.collision,{}) ||
            equipped.equipped().itemId!=found->entry.item.id() || !pack.owns(found->entry.item.id()))
            throw std::runtime_error(std::string("Cannot equip starter ")+color.id+" at "+
                                     std::to_string(glm::distance(start.position(),found->body.center))+" m");
    }
    for (const auto& pose:scene.groundItems->poses()) scene.groundItems->erase(pose.entry.id);
    const auto slot=firstSpraySlot+can.sprayColor();
    auto inventory=catalog;
    auto weapons=scene.initialWeapons;
    const ItemPlacement pocket{"backpack/tactical_backpack/main",3,8};
    check(inventory.insert(can,0,pocket) && inventory.assignShortcut(9,can.id()) &&
          actionShortcuts(inventory)[9].equipment==slot,"Cannot assign the can");
    WeaponSwitch selection;
    check(!selection.begin(weapons,inventory,firstSpraySlot,0,can.id()) &&
          selection.begin(weapons,inventory,slot,0,can.id()) && !selection.update(weapons,inventory,0) &&
          selection.update(weapons,inventory,10) && weapons.slot()==slot,"Timed spray selection");
    PaintLayer paint;
    SprayEmitter emitter;
    weapons.trigger(true);
    check(!weapons.fire(0),"Spray triggered a firearm");
    const auto eye=scene.spawnEye;
    const auto noise=emitter.update(weapons,inventory,*scene.collision,paint,eye,{0,-1,0},tickSeconds);
    check(noise && noiseLevelAt(*noise,eye+glm::vec3(3,0,0))>zombieHearingThresholdDecibels &&
          noiseLevelAt(*noise,eye+glm::vec3(20,0,0))<zombieHearingThresholdDecibels,"Local hiss hearing range");
    for (int i=1;i<1350;++i) emitter.update(weapons,inventory,*scene.collision,paint,eye,{0,1,0},tickSeconds);
    const float remaining=inventory.find(can.id())->liquidFillLitres();
    check(std::abs(remaining-.2f)<.0001f && paint.strokes.size()==1,"Time-based fill and miss consumption");
    Camera camera; camera.setPosition(eye); camera.setOrientation(-90,0);
    check(scene.groundItems->discard(weapons,inventory,camera,*scene.collision,{}) && !inventory.owns(can.id()) &&
          !spraySlot(weapons.slot()),"Discard must unequip the can");
    Snapshot ground; ground.groundItems=captureGround(*scene.groundItems,eye);
    const auto dropped=wire(ground).groundItems.at(0);
    check(dropped.liquidFillLitres==remaining,"Ground snapshot lost paint");
    check(scene.groundItems->take(dropped.id,inventory,weapons,pocket,eye) &&
          inventory.find(can.id())->liquidFillLitres()==remaining,"Pickup refilled the can");
    check(weapons.equipSpray(*inventory.find(can.id())),"Cannot re-equip");
    weapons.trigger(true);
    for (int i=0;i<1352;++i) emitter.update(weapons,inventory,*scene.collision,paint,eye,{0,1,0},tickSeconds);
    check(!emitter.active() && inventory.find(can.id())->liquidFillLitres()==0,"Empty can did not stop");
    World world(scene);
    const auto painter=world.join();
    const auto& player=world.players().at(painter);
    const auto origin=player.camera.position();
    const auto body = scene.groundItems->add(can,0,{},origin+glm::vec3(0,-1.5f,-1));
    const auto canId = scene.groundItems->rootBody(body)->item.id();
    Command pickup;
    pickup.sequence=1; pickup.preserveEquippedSlot=true;
    pickup.movement.yawDegrees=-90; pickup.pitch=-56.31f;
    pickup.inventoryActions={{InventoryDragActionKind::EquipGround,0,""}};
    world.submit(painter,Commands{{pickup}});
    for (int i=0;i<6;++i) world.step();
    check(player.weapons.slot()==slot && player.inventory.owns(canId),"H failed to equip a ground can");
    const auto observer=world.join();
    Command command; command.slot=slot; command.left=true; command.pitch=-85;
    for (int i=2;i<=13;++i) {
        command.sequence=i;
        world.submit(painter,Commands{{command}});
        world.step();
    }
    const auto first=wire(world.snapshot(observer));
    check(!first.paint.empty() && first.paint.front().color==can.sprayColor() && first.paintOffset==0,
          "Missing authoritative stroke");
    const auto own=wire(world.snapshot(painter));
    const auto& state=own.players.front();
    check(state.spraying && state.shots==0 && state.inventoryState,"Nozzle state or gunfire counters");
    auto replica=catalog;
    check(applyInventory(replica,catalog,*state.inventoryState) && replica.find(canId)->liquidFillLitres()<.4f,
          "Missing replicated paint consumption");
    auto replicaWeapons=scene.initialWeapons;
    applyCarriedWeapons(replicaWeapons,replica,state);
    check(replicaWeapons.equipped().itemId==canId && replicaWeapons.slot()==slot,
        "Client did not restore the equipped spray can");
    SprayPrediction preview;
    preview.advance(command,state,replica,*scene.collision,eye);
    check(preview.strokes.size()==1,"No local paint preview");
    preview.acknowledge(command.sequence);
    check(preview.strokes.empty(),"Authoritative paint must retire its preview");
    Snapshots playback;
    check(playback.push(first,1),"Rejected initial paint");
    world.step();
    const auto retry=wire(world.snapshot(observer));
    check(retry.paintOffset==0 && playback.push(retry,2) && playback.paint().strokes.size()==retry.paint.size(),
          "Unacknowledged paint must retry without doubling opacity");
    Commands ack; ack.snapshotTick=retry.tick; world.submit(observer,ack);
    command.left=false; ++command.sequence; world.submit(painter,Commands{{command}});
    for (int i=0;i<8;++i) world.step();
    const auto tail=wire(world.snapshot(observer));
    check((tail.paint.empty() || tail.paintOffset==retry.paint.size()) && playback.push(tail,3) &&
          !world.players().at(painter).spray.active(),"Ack or release did not take effect");
    const auto count=playback.paint().strokes.size();
    world.leave(painter);
    const auto late=world.join();
    auto initial=wire(world.snapshot(late));
    check(count && initial.paint.size()==count,"Late join lost another player's paint");
    Snapshots catchup;
    check(catchup.push(initial,1),"Late join rejected paint");
    ack.snapshotTick=initial.tick;
    world.submit(late,ack);
    scene.paint.strokes.insert(scene.paint.strokes.end(),maxPaintUpdates+3,initial.paint.front());
    scene.paint.strokes.back().color=1;
    world.step();
    const auto batch=wire(world.snapshot(late));
    check(batch.paintOffset==count && batch.paint.size()==maxPaintUpdates && catchup.push(batch,2),
          "Large paint layer must catch up in bounded batches");
    ack.snapshotTick=batch.tick;
    world.submit(late,ack);
    world.step();
    const auto last=wire(world.snapshot(late));
    check(last.paintOffset==count+maxPaintUpdates && last.paint.size()==3 && catchup.push(last,3) &&
          catchup.paint().strokes.size()==scene.paint.strokes.size() && catchup.paint().strokes.back().color==1,
          "Paint catch-up lost or reordered the final batch");
    initial.paint.front().radius=-1;
    bool rejected=false;
    try { encode(initial); } catch (const std::runtime_error&) { rejected=true; }
    check(rejected,"Invalid brush dimensions accepted");
}
}
int main(int argc,char** argv) {
    try {
        check(argc==2,"Expected a synthetic map");
        surfaces(); gameplay(argv[1]);
        std::cout<<"Freehand paint, fill, occlusion, prediction and replication passed\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
