// Gödöllő window stress case. See docs/BENCHMARKS.md for the matching viewer walk.
#include "ragdoll_pose_codec.hpp"
#include "server/world.hpp"
#include "server/snapshot_schedule.hpp"
#include "file_fingerprint.hpp"
#include "floorplan_layer.hpp"
#include "ground_items.hpp"
#include "house_navigation.hpp"
#include "window_layer.hpp"
#include "window_save.hpp"
#include "window_shards.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace multiplayer;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
constexpr glm::vec3 eye{-681, 2.68153429f, -357};
constexpr int clients = 4;
constexpr int warmup = 120, measured = 240;

void fixtures(const fs::path& map, const fs::path& output) {
    auto model = viewer::loadModel(map);
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld collision(model, {}, &doors);
    collision.enableWindows(model);
    auto* windows = collision.windows();
    if (!windows) throw std::runtime_error("Map has no interactive windows");
    windows->setObservers({{eye}});

    // Both sides of a double have the same distance. The ID breaks ties.
    std::vector<std::pair<float, std::uint32_t>> order;
    for (std::uint32_t id = 0; id < 2 * windows->size(); ++id)
        if (windows->present(id)) order.emplace_back(glm::distance(eye, windows->opening(id).center), id);
    std::sort(order.begin(), order.end());
    if (order.size() < 5000 || order[4999].first > 150 || order[order.size()-5000].first < 1000)
        throw std::runtime_error("Map does not cover the Gödöllő window benchmark area");
    if (!fs::create_directories(output)) throw std::runtime_error("Choose a new fixture directory");

    viewer::FloorplanLayer floors(model, doors, collision);
    for (int count : {0, 1, 50, 500, 5000, -5000}) {
        const auto path = output / (count < 0 ? "far.sav" : std::to_string(count) + ".sav");
        viewer::WindowSave save(windows, path, map);
        windows->reset();
        std::set<std::string> buildings;
        std::size_t nearby = 0;
        for (int i = 0; i < std::abs(count); ++i) {
            const auto [distance, id] = order[count < 0 ? order.size()-1-i : i];
            viewer::WindowState state{id};
            state.u = static_cast<std::uint8_t>(24 + id*73u % 210);
            state.v = static_cast<std::uint8_t>(22 + id*43u % 210);
            state.outward = id % 3 != 0;
            windows->apply(state);
            nearby += distance <= 40;
            buildings.insert(windows->building(id).name);
        }
        save.flush();
        floors.update({eye});
        viewer::WindowShards glass;
        glass.update(collision, &floors, eye, 5);
        std::cout << path << " buildings=" << buildings.size() << " leaves_40m=" << nearby
                  << " interiors=" << floors.residentCount()
                  << " shard_triangles=" << glass.mesh().indices.size()/3 << '\n';
        floors.update({}); // Evict the previous case, including floors inside the retention radius.
    }
}

// Match the authority's 20 Hz send path with immediate reliable receipts and
// snapshot acknowledgement on the next command. No sockets or pacing sleeps.
struct Peer {
    std::uint32_t id;
    std::uint64_t received = 0;
    std::size_t phase = 0;
};
struct Traffic {
    std::size_t bytes = 0, windows = 0, largest = 0;
};
void sendState(World& world, const Scene& scene, Peer& peer, Traffic& traffic) {
    const auto id = peer.id;
    const auto snapshot = world.snapshot(id);
    peer.received = snapshot.tick;
    traffic.windows += snapshot.windows.size();
    traffic.largest = std::max(traffic.largest, snapshot.windows.size());
    traffic.bytes += encode(snapshot).size();
    for (int i = 0; i < 4; ++i) {
        const auto setups = world.nextSetups(id);
        if (!setups) break;
        traffic.bytes += encode(*setups).size();
        world.setupsSent(id, *setups);
        ZombieSetupAck ack;
        for (const auto& z : setups->zombies) ack.zombies.push_back({z.id, z.version});
        world.acknowledgeSetups(id, ack);
    }
    for (std::size_t i = 0; i < Replication::maxPoseTransfers; ++i) {
        auto pose = world.nextPose(id);
        if (!pose) break;
        pose->compact = compactRagdollPose(scene.zombies.assets.at(pose->asset), *pose);
        traffic.bytes += encode(*pose).size();
        world.poseSent(id, *pose);
        world.acknowledgePose(id, {pose->id, pose->version});
    }
}

double ms(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to-from).count();
}

// Record complete, ordered paths outside the timed interval. Graph generation
// numbers change intentionally on every reload and are excluded.
std::string navigationFingerprint(const viewer::FloorplanLayer& floors) {
    std::ostringstream data;
    data << std::hexfloat;
    for (const auto& [name, plan] : floors.resident()) {
        const auto* graph = floors.navigationGraph(name);
        if (!graph) throw std::runtime_error("Missing navigation graph for " + name);
        data << name << ' ' << plan.rooms.size() << ' ' << plan.doors.size() << '\n';
        for (std::size_t room = 0; room < plan.rooms.size(); ++room) data << graph->roomCenterNode(room) << ' ';
        data << '\n';
        for (std::size_t i = 0; i < graph->nodes().size(); ++i) {
            const auto& node = graph->nodes()[i];
            data << "n " << int(node.kind) << ' ' << node.point.x << ' ' << node.point.y << ' ' << node.point.z
                 << ' ' << node.storey << ' ' << node.door.value_or(SIZE_MAX) << '\n';
            for (const auto& edge : graph->edges()[i]) {
                data << "e " << edge.to << ' ' << edge.length;
                for (const auto p : edge.points) data << ' ' << p.x << ' ' << p.y << ' ' << p.z;
                data << '\n';
            }
        }
    }
    return viewer::dataSha256(data.str());
}

void interiors(const fs::path& map, const fs::path& savePath, const fs::path& csv) {
    if (!fs::is_regular_file(savePath)) throw std::runtime_error("Missing window fixture");
    if (fs::exists(csv)) throw std::runtime_error("Choose a new output file");
    auto model = viewer::loadModel(map);
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld collision(model, {}, &doors);
    collision.enableWindows(model);
    auto* windows = collision.windows();
    if (!windows) throw std::runtime_error("Map has no interactive windows");
    windows->setObservers({{eye}});
    viewer::WindowSave save(windows, savePath, map);
    viewer::FloorplanLayer floors(model, doors, collision);
    std::ofstream out(csv);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << "load,interiors,update_ms,graph_sha256\n" << std::setprecision(9);
    std::string first;
    for (int load = 0; load < 6; ++load) {
        const auto start = Clock::now();
        floors.update({eye});
        const double elapsed = ms(start, Clock::now());
        if (!floors.residentCount()) throw std::runtime_error("Use a fixture with broken windows near the observer");
        const auto fingerprint = navigationFingerprint(floors);
        if (load == 0) first = fingerprint;
        if (first != fingerprint) throw std::runtime_error("Navigation changed after eviction");
        out << load << ',' << floors.residentCount() << ',' << elapsed << ',' << fingerprint << '\n';
        floors.update({});
        if (floors.residentCount()) throw std::runtime_error("Incomplete floorplan eviction");
    }
}

void server(const fs::path& map, const fs::path& savePath, const std::string& population, const fs::path& csv,
            bool batched) {
    if (population != "100" && population != "100000") throw std::runtime_error("Expected 100 or 100000 zombies");
    if (!fs::is_regular_file(savePath)) throw std::runtime_error("Missing window fixture");
    if (fs::exists(csv)) throw std::runtime_error("Choose a new output file");
    std::ofstream out(csv);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << "tick,input_ms,simulation_ms,replication_ms,total_ms,bytes,window_updates,largest_window_batch,"
           "interiors,boxes,ground_items,peers_sent\n"
        << std::setprecision(9);
    Options options;
    options.map = map;
    options.spawn = glm::vec2(eye.x, eye.z);
    options.zombieCount = std::stoul(population);
    options.zombieRadius = options.zombieCount == 100 ? 100 : 1000;
    Scene scene(options);
    viewer::WindowSave save(scene.collision->windows(), savePath, scene.mapPath);
    World world(scene);
    std::array<Peer, clients> peers{};
    SnapshotSchedule schedule(Clock::time_point{});
    SnapshotSchedule::Loads loads{};
    for (auto& peer : peers) {
        peer.id = world.join();
        peer.phase = SnapshotSchedule::leastLoaded(loads);
        ++loads[peer.phase];
    }
    double total = 0;
    for (int tick = 1; tick <= warmup + measured; ++tick) {
        Traffic traffic;
        const auto start = Clock::now();
        for (int i = 0; i < clients; ++i) {
            const auto& peer = peers[i];
            Command command;
            command.sequence = tick;
            command.slot = static_cast<std::uint8_t>(scene.initialWeapons.slot());
            command.movement.yawDegrees = -50.f + i*90.f;
            command.pitch = -4;
            Commands packet;
            packet.commands.push_back(command);
            packet.snapshotTick = peer.received;
            packet.view = ReplicationView{world.players().at(peer.id).controller.eyePosition(),
                                          command.movement.yawDegrees, command.pitch};
            world.submit(peer.id, packet);
        }
        const auto simulation = Clock::now();
        world.step();
        const auto replication = Clock::now();
        // Use the runtime schedule with a fixed clock, independent of CPU speed.
        const auto due = schedule.poll(Clock::time_point{} + SnapshotSchedule::slot * (tick - 1), false);
        int sent = 0;
        for (auto& peer : peers) {
            if (batched ? tick % 3 != 0 : !due[peer.phase]) continue;
            sendState(world, scene, peer, traffic);
            ++sent;
        }
        const auto end = Clock::now();
        if (tick > warmup) total += ms(start, end);
        out << tick << ',' << ms(start, simulation) << ',' << ms(simulation, replication) << ','
            << ms(replication, end) << ',' << ms(start, end) << ',' << traffic.bytes << ','
            << traffic.windows << ',' << traffic.largest << ',' << scene.floorplans->residentCount()
            << ',' << scene.boxes->count() << ',' << scene.groundItems->count() << ',' << sent << '\n';
    }
    out.close();
    std::cout << "Mean server ms/tick after " << warmup << " warmup ticks = " << total/measured << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 4 && std::string(argv[1]) == "fixtures") fixtures(argv[2], argv[3]);
        else if (argc == 5 && std::string(argv[1]) == "interiors") interiors(argv[2], argv[3], argv[4]);
        else if (argc == 6 && (std::string(argv[1]) == "server" || std::string(argv[1]) == "server-batched"))
            server(argv[2], argv[3], argv[4], argv[5], std::string(argv[1]) == "server-batched");
        else throw std::runtime_error("Usage: benchmark_windows fixtures MAP NEW_DIR\n"
                                      "       benchmark_windows interiors MAP SAVE NEW_CSV\n"
                                      "       benchmark_windows server|server-batched MAP SAVE 100|100000 NEW_CSV");
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
