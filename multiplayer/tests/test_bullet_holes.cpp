#include "server/world.hpp"
#include "client/snapshots.hpp"
#include "pellet_impacts.hpp"
#include "paint_geometry.hpp"
#include "window_layer.hpp"
#include "../../tests/window_fixture.hpp"
#include <iostream>
#include <stdexcept>
#include <algorithm>
#include <set>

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
    const glm::vec3 eye(1,1.5f,7),forward(0,0,-1);
    const auto wall=world.tracePellet(eye,forward,1.73f);
    check(wall.building && glm::distance(wall.building->point,{1,1.5f,6})<.001f &&
          wall.building->normal.z>.99f,"Wall hit needs no window layer");
    check(!world.tracePellet(eye,{0,-1,0},1.73f).building,"Terrain received a mark");
    check(!world.tracePellet({0,1.5f,7},forward,1.73f).building,"Closed door took a mark");
    const auto roof=world.tracePellet({0,8,0},{0,-1,0},1.73f);
    check(roof.building && roof.building->normal.y>.99f,"Missing building roof");
    world.enableWindows(house);
    auto& windows=*world.windows();
    windows.setObservers({{{2,1.5f,7}}});
    const auto seam=windows.opening(4).center;
    check(!world.tracePellet(seam-forward,forward,1.73f).building,"Closed window frame received a masonry mark");
    const auto pane=windows.leaf(4).center;
    const auto preview=world.tracePellet(pane-forward,forward,1.73f);
    check(!preview.building && !windows.state(4).broken(),"Preview damaged or marked glass");
    const auto shot=world.tracePellet(pane-forward,forward,1.73f,1);
    check(!shot.building && shot.shattered && windows.state(4).broken(),"Bullet through intact glass");
    const auto edge=world.tracePellet({1.995f,1.5f,7},forward,1.73f);
    check(edge.building.has_value(),"Missing masonry at pane edge");
    std::vector<PaintVertex> mesh;
    appendBulletGeometry(world,*edge.building,1,mesh);
    check(!mesh.empty() && std::all_of(mesh.begin(),mesh.end(),[](auto v){return v.position.x<=2.0001f;}),
          "Impact crosses window aperture");
    Model room;
    interior_fixture::quad(room,{-4,0,2},{4,0,2},{4,3,2},{-4,3,2},"house_interior");
    world.setRuntimeGeometry(room);
    const auto through=world.tracePellet(pane-forward,forward,1.73f);
    check(through.building && std::abs(through.building->point.z-2)<.001f,"Missed nearer interior through broken glass");
    windows.setAngle(4,90);
    windows.setAngle(5,90);
    const auto middle=world.tracePellet(seam-forward,forward,1.73f);
    check(middle.building && std::abs(middle.building->point.z-2)<.001f,"Shot stopped between two open leaves");
    windows.setAngle(4,0);
    windows.setAngle(5,0);
    check(world.shootWindow(windows.leaf(5).center-forward,forward,1.73f,2),"Could not shatter other pane");
    const auto broken=world.tracePellet(seam-forward,forward,1.73f);
    check(broken.building && std::abs(broken.building->point.z-2)<.001f,"Shot stopped between two broken leaves");
    world.setRuntimeGeometry({});
    mesh.clear();
    appendBulletGeometry(world,*through.building,2,mesh);
    check(mesh.empty(),"Floating mark on unloaded room");
    FirearmShot report;
    report.hits.resize(1); report.hits.front().pellet=0;
    report.dogHits.push_back({1,0});
    unsigned count=0;
    tracePelletImpacts(world,eye,{forward,forward,forward},report,{},[&](BuildingHit){++count;});
    check(count==1,"Actor pellets also damaged wall");
    BoxLayer boxes(physics);
    boxes.add({1,1.5f,6.5f},{.4f,.4f,.2f});
    world.setBoxes(&boxes);
    check(!world.tracePellet(eye,forward,1.73f).building,"Prop received or leaked a mark");
}

void protocol() {
    Snapshot s; s.tick=10000;
    const auto base=encode(s).size();
    const auto normal=glm::normalize(glm::vec3(-.25f,.31f,-.89f));
    const BuildingHit hit{{-1012.35f,43.53f,2500.f},normal};
    for (unsigned i=1;i<=maxBulletUpdates;++i) s.bulletHoles.push_back({hit,i});
    check(encode(s).size()==base+16*19,"Building impact wire budget");
    const auto decoded=wire(s);
    check(decoded.bulletHoles.size()==16 && decoded.bulletHoles.front().id==1 &&
          decoded.bulletHoles.front().hit.point==hit.point &&
          glm::distance(decoded.bulletHoles.front().hit.normal,normal)<.008f,"Impact wire precision or ID");
    const auto rejects=[](Snapshot invalid) {
        try { encode(invalid); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    auto bad=s; bad.bulletHoles.push_back({hit,17});
    check(rejects(bad),"Excess impacts");
    bad=s; bad.bulletHoles[0].id=2;
    check(rejects(bad),"Duplicate impact");
    bad=s; bad.bulletHoles[0].hit.normal={};
    check(rejects(bad),"Degenerate normal");
    bad=s; bad.bulletHoles[0].id=0;
    check(rejects(bad),"Invalid zero impact ID");
}

constexpr std::uint64_t oneDay=24*60*60*60;

void capacity() {
    const BuildingHit wall{{0,1,1},{0,0,-1}},far{{200,1,1},{0,0,-1}};
    BulletHoles cache;
    for (unsigned i=1;i<=BulletHoles::capacity;++i) cache.insert({wall,i});
    check(cache.marks().size()==1024 && cache.marks().front().id==1,"Local capacity");
    cache.insert({far,42});
    check(cache.marks().front().id==1 && cache.marks()[41].hit.point==wall.point,
          "Duplicate evicted or overwrote an impact");
    cache.insert({wall,1026});
    check(cache.marks().size()==1024 && cache.marks().front().id==2,"Local oldest-first eviction");
    cache.insert({wall,1});
    cache.insert({wall,1025});
    check(cache.marks().size()==1024 && cache.marks().front().id==3 &&
          cache.marks()[1022].id==1025 && cache.marks().back().id==1026,
          "Reordered delivery must keep the newest impact IDs");

    // Both positions share a 60 m grid cell. Only the first impact is
    // within 60 m of the origin, even after the opposite corner fills up.
    BulletHistory history;
    const BuildingHit corner{{59,1,59},{0,0,-1}};
    history.add(wall,1,1);
    for (unsigned i=2;i<=BulletHistory::capacity;++i) history.add(corner,1,i);
    const auto join=[&](glm::vec3 feet) {
        BulletReplication peer;
        Snapshot batch; batch.tick=oneDay;
        peer.append(history,feet,2,4096,batch);
        return wire(batch).bulletHoles;
    };
    const auto full=join({});
    check(history.firstId()==1 && full.size()==1 && full.front().id==1,
          "One-day-old mark missing before server overflow");
    history.add(corner,1,oneDay);
    check(history.firstId()==2 && join({}).empty(),"Server failed to evict the oldest mark");
    const auto recent=join(corner.point);
    check(recent.size()==16 && recent.front().id==4097,"Eviction corrupted spatial index");
}

void replication() {
    const BuildingHit hit{{-1,2,-1},{0,0,-1}};
    BulletHistory history;
    BulletReplication peer;
    Snapshots client;
    const auto send=[&](std::uint64_t tick,glm::vec3 feet=glm::vec3(0),std::size_t budget=4096) {
        Snapshot s; s.tick=tick;
        peer.append(history,feet,2,budget,s);
        return wire(s);
    };
    history.add(hit,1,1);
    check(send(1,{},18).bulletHoles.empty(),"Marks exceeded leftover budget");
    const auto dropped=send(4);
    check(dropped.bulletHoles.size()==1,"Unsent mark lost to byte budget");
    check(send(7).bulletHoles.empty(),"Repeated while awaiting acknowledgement");
    peer.acknowledge(7);
    history.add(hit,1,8);
    const auto fresh=send(10,{},19);
    check(fresh.bulletHoles.size()==1 && fresh.bulletHoles[0].id==2,"Fresh impact delayed by retry");
    peer.acknowledge(10);
    check(client.push(fresh,.2),"Missing live impact");
    const auto retry=send(13);
    check(retry.bulletHoles.size()==1 && retry.bulletHoles.front().id==1 &&
          client.push(retry,.3),"Skipped snapshot did not retry");
    const auto idle=send(16);
    peer.acknowledge(16);
    check(idle.bulletHoles.empty() && send(19).bulletHoles.empty(),"Old impacts on idle link");
    // Simulate a skipped acknowledgement of an update the client did receive.
    auto duplicate=retry; duplicate.tick=22;
    check(client.push(duplicate,.4) && client.paint().bullets.marks().size()==2 &&
          client.paint().bullets.marks()[0].id==1,"Duplicate mark or reordered impact");
    const glm::vec3 far(200,2,0);
    history.add({far,{1,0,0}},1,23);
    check(send(25).bulletHoles.empty(),"Distant player received impact");
    BulletReplication shooter;
    Snapshot confirmation; confirmation.tick=25;
    shooter.append(history,{},1,4096,confirmation);
    check(!confirmation.bulletHoles.empty() && confirmation.bulletHoles.front().id==3,
          "Distant shooter did not receive confirmation");
    const auto entry=send(28,far);
    check(entry.bulletHoles.size()==1 && entry.bulletHoles[0].id==3,"Area entry missed older mark");
    peer.acknowledge(28);
    check(send(31).bulletHoles.empty() && send(34,far).bulletHoles.empty(),"Resent on unchanged re-entry");
    const auto later=send(oneDay);
    check(later.bulletHoles.empty() && client.push(later,86400) &&
          client.paint().bullets.marks().size()==2,"Idle time removed or resent confirmed marks");
    BulletReplication visitor;
    Snapshot old; old.tick=oneDay;
    visitor.append(history,{},4,4096,old);
    const auto replay=wire(old);
    check(replay.bulletHoles.size()==2 && replay.bulletHoles.back().id==1,
          "Very late join lost older marks");
    Snapshot retryOld; retryOld.tick=oneDay*2;
    visitor.acknowledge(oneDay+3);
    visitor.append(history,{},4,4096,retryOld);
    check(wire(retryOld).bulletHoles.size()==2,"Retry lost old impacts");
    client.bulletHoles().previews.push_back({hit,33});
    auto reset=send(oneDay+3); reset.missionAttempt=1;
    check(client.push(reset,86401) && client.paint().bullets.marks().empty() &&
          client.paint().bullets.previews.empty(),"Mission change left stale marks");
    for (unsigned i=0;i<5000;++i) history.add(hit,1,oneDay+4);
    BulletReplication late;
    std::set<std::uint32_t> ids;
    for (unsigned i=0;i<9;++i) {
        Snapshot batch; batch.tick=oneDay*2+i*3;
        late.append(history,{},4,4096,batch);
        check(batch.bulletHoles.size()==(i<8?16:0),"Late join batch bound");
        for (const auto& hole:wire(batch).bulletHoles) ids.insert(hole.id);
        late.acknowledge(batch.tick);
    }
    check(ids.size()==128 && *ids.begin()==4876 && *ids.rbegin()==5003,"Late join did not receive newest 128");
}

void gameplay(const char* map) {
    Options options; options.map=map; options.trees=options.forests=options.cars=false; options.zombieCount=0;
    Scene scene(options);
    scene.floorplans.reset();
    scene.collision.reset();
    scene.model=window_fixture::house();
    scene.doors=std::make_unique<DoorLayer>(prepareDoorPanels(scene.model),scene.physics);
    scene.collision=std::make_unique<CollisionWorld>(scene.model,std::vector<TrunkCollider>{},scene.doors.get());
    scene.collision->enableWindows(scene.model);
    scene.floorplans=std::make_unique<FloorplanLayer>(scene.model,*scene.doors,*scene.collision);
    scene.spawnEye={1,1.7f,7.5f};
    World world(scene);
    const auto shooter=world.join(),observer=world.join();
    for (int i=0;i<5;++i) world.step();
    Command command; command.movement.yawDegrees=-90;
    command.left=true; command.sequence=1; command.firearmShot=FirearmShot{0,{}};
    world.submit(shooter,Commands{{command}});
    world.step();
    const auto own=wire(world.snapshot(shooter));
    const auto first=wire(world.snapshot(observer));
    check(own.bulletHoles.size()==1 && first.bulletHoles.size()==1 &&
          first.bulletHoles[0].id==own.bulletHoles[0].id &&
          std::abs(first.bulletHoles[0].hit.point.z-6)<.001f,"One accepted shot must replicate to both players");
    Commands ack; ack.snapshotTick=first.tick;
    world.submit(observer,ack);
    world.submit(shooter,Commands{{command}});
    world.step();
    check(world.snapshot(observer).bulletHoles.empty() && world.snapshot(shooter).bulletHoles.empty(),
          "Repeated input or unconfirmed shot duplicated the mark");
    const auto late=world.join();
    const auto replay=wire(world.snapshot(late));
    check(replay.bulletHoles.size()==1 && replay.bulletHoles[0].id==own.bulletHoles[0].id,
          "Late join lost original impact ID");
    Snapshots playback;
    playback.bulletHoles().previews.push_back({own.bulletHoles[0].hit,1});
    check(playback.push(own,.1),"Shooter playback rejected");
    playback.bulletHoles().acknowledge(own.players.at(0).resolved);
    check(playback.bulletHoles().previews.empty() && playback.bulletHoles().marks().size()==1,
          "Authoritative mark should replace preview");
    playback.resetConnection(scene);
    check(playback.bulletHoles().marks().empty(),"Stale mark on disconnect");
}
}
int main(int argc,char** argv) {
    try {
        check(argc==2,"Expected a synthetic map");
        surfaces(); protocol(); capacity(); replication(); gameplay(argv[1]);
        std::cout<<"Building impacts, wire size, area replay, retries and buffer eviction passed\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
