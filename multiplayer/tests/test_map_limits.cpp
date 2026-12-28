#include "client/prediction.hpp"
#include "client/snapshots.hpp"
#include "server/world.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class T> T roundTrip(const T& packet) {
    const auto bytes = encode(packet);
    return std::get<T>(decode(bytes.data(), bytes.size()));
}

void checkMap(const char* path) {
    // The test GLB has a 14 x 12 m checker floor under a rotated parent.
    // Moving along local +Z crosses the true edge well before the world AABB.
    const auto frame = glm::rotate(glm::translate(glm::mat4(1),{120,0,-75}),glm::radians(15.f),{0,1,0});
    const auto local = glm::inverse(frame);
    const auto spawn = frame * glm::vec4(-3,0,3,1);
    const auto forward = glm::vec3(frame[2]);
    Options options;
    options.map=path; options.trees=options.forests=options.cars=options.birds=false;
    options.zombieCount=0; options.spawn=glm::vec2(spawn.x,spawn.z);
    Scene server(options), client(options,{},std::nullopt,SceneRole::Replica);
    require(server.fingerprint==client.fingerprint && server.collision->mapLimits() && client.collision->mapLimits(),
            "Server and replica did not load the same enclosed map");
    World world(server);
    const auto id=world.join();
    Prediction prediction;
    prediction.reconcile(roundTrip(world.snapshot(id)).players.at(0),*client.collision);
    viewer::BoxSpawnMotion motion;
    motion.continuous=true; motion.velocity=forward*22.f;
    const auto box=server.boxes->add(glm::vec3(frame*glm::vec4(0,1,4,1)),glm::vec3(.4f),motion);
    const auto localZ = [&](glm::vec3 p) { return (local*glm::vec4(p,1)).z; };
    for (int i=0;i<150;++i) {
        Command command;
        command.movement.yawDegrees=75; command.movement.forward=1; command.movement.run=true;
        command.movement.jump=i==16;
        command.preserveEquippedSlot=true;
        prediction.advance(command,*client.collision);
        world.submit(id,roundTrip(prediction.commandsToSend()));
        world.step();
        const auto predicted=prediction.controller().feet();
        const auto actual=world.players().at(id).controller.feet();
        require(localZ(predicted)<5.71f && localZ(actual)<5.71f && actual.y>-.01f && predicted.y>-.01f,
                "Predicted or authoritative player left the rotated floor");
        const auto prop=server.boxes->pose(box);
        require(localZ(prop.center)<5.85f && prop.center.y>0, "Server prop crossed the rotated wall");
        if (i%6==5) {
            const auto update=roundTrip(world.snapshot(id));
            prediction.reconcile(update.players.at(0),*client.collision);
        }
    }
    const auto& player=world.players().at(id).controller;
    require(player.grounded() && localZ(player.feet())>5.5f && localZ(prediction.controller().feet())>5.5f,
            "Players did not reach the wall and land");

    // Let a snapshot go missing while actors approach the same edge. Client
    // extrapolation must stop the car, seats and walking actors at the wall.
    Snapshots playback;
    client.zombies.assets.emplace_back();
    client.zombies.instances.resize(1);
    client.dogs.instances.resize(1);
    ZombieSetup setup;
    setup.version=1;
    playback.pushSetups(client, ZombieSetups{{setup}});
    const auto motionFrame = [&](std::uint64_t tick, float z) {
        Snapshot frameState;
        frameState.tick=tick;
        auto& zombie=frameState.zombies.emplace_back();
        zombie.walking=true;
        zombie.root[3]=frame*glm::vec4(-2,0,z,1);
        auto& dog=frameState.dogs.emplace_back();
        dog.walking=true;
        dog.feet=glm::vec3(frame*glm::vec4(2,0,z,1));
        return frameState;
    };
    playback.push(motionFrame(1,4.9f),0);
    auto update=motionFrame(7,5.4f);
    auto& car=update.vehicles.emplace_back();
    car.chassis.center=glm::vec3(frame*glm::vec4(0,1,2,1));
    car.chassis.rotation=glm::quat_cast(glm::mat3(frame));
    car.velocity=forward*40.f;
    for (auto& wheel:car.wheels) wheel.center=car.chassis.center;
    playback.push(update,.1);
    playback.apply(client,.35);
    const auto zombieZ=localZ(glm::vec3(client.zombies.instances[0].restRoot[3]));
    const auto dogZ=localZ(glm::vec3(client.dogs.instances[0].root[3]));
    require(zombieZ>5.4f && zombieZ<5.8f && dogZ>5.4f && dogZ<5.8f,
            "Zombie or dog prediction crossed the edge or stopped short");
    const auto pose=client.vehicles->pose(0);
    require(localZ(pose.chassis.center)>2 && localZ(pose.chassis.center)<5 &&
            glm::distance(glm::vec3(pose.wheels[0][3]),pose.chassis.center)<.01f,
            "Client extrapolation separated the wheels or drove off the map");
}
}

int main(int argc, char** argv) {
    try {
        if (argc!=2) throw std::runtime_error("Expected the checker-floor GLB");
        checkMap(argv[1]);
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
