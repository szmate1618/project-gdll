#pragma once

#include "ragdoll_pose_codec.hpp"
#include "server/snapshot_schedule.hpp"
#include "server/world.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>

namespace multiplayer::benchmark {

struct ServerTick {
    double inputMs, simulationMs, replicationMs, totalMs;
    std::size_t bytes = 0, peers = 0, poses = 0, windows = 0, largestWindowBatch = 0;
};

// Four stationary players facing different directions. Reliable receipts are
// immediate and each command acknowledges the last snapshot. No socket or sleep.
class ServerPeers {
public:
    ServerPeers(World& world, const Scene& scene) : posePackets_(scene.zombies.assets) {
        SnapshotSchedule::Loads loads{};
        for (auto& peer : peers_) {
            peer.id = world.join();
            peer.phase = SnapshotSchedule::leastLoaded(loads);
            ++loads[peer.phase];
        }
    }

    ServerTick step(World& world, const Scene& scene, bool batched = false) {
        ServerTick result{};
        const auto start = Clock::now();
        const auto tick = world.tick() + 1;
        for (std::size_t i = 0; i < peers_.size(); ++i) {
            const auto& peer = peers_[i];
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
        // Keep the 20 Hz send schedule independent of machine speed.
        const auto due = schedule_.poll(Clock::time_point{} + SnapshotSchedule::slot * (tick - 1), false);
        for (auto& peer : peers_) {
            if (batched ? tick % 3 != 0 : !due[peer.phase]) continue;
            sendState(world, peer, result);
            ++result.peers;
        }
        const auto end = Clock::now();
        using Ms = std::chrono::duration<double, std::milli>;
        result.inputMs = Ms(simulation - start).count();
        result.simulationMs = Ms(replication - simulation).count();
        result.replicationMs = Ms(end - replication).count();
        result.totalMs = Ms(end - start).count();
        return result;
    }

private:
    using Clock = SnapshotSchedule::Clock;
    struct Peer {
        std::uint32_t id;
        std::uint64_t received = 0;
        std::size_t phase = 0;
    };
    std::array<Peer, 4> peers_{};
    SnapshotSchedule schedule_{Clock::time_point{}};
    RagdollPosePackets posePackets_;

    void sendState(World& world, Peer& peer, ServerTick& result) {
        const auto id = peer.id;
        const auto snapshot = world.snapshot(id);
        peer.received = snapshot.tick;
        result.windows += snapshot.windows.size();
        result.largestWindowBatch = std::max(result.largestWindowBatch, snapshot.windows.size());
        result.bytes += encode(snapshot).size();
        for (int i = 0; i < 4; ++i) {
            const auto setups = world.nextSetups(id);
            if (!setups) break;
            result.bytes += encode(*setups).size();
            world.setupsSent(id, *setups);
            ZombieSetupAck ack;
            for (const auto& z : setups->zombies) ack.zombies.push_back({z.id, z.version});
            world.acknowledgeSetups(id, ack);
        }
        for (std::size_t i = 0; i < Replication::maxPoseTransfers; ++i) {
            auto pose = world.nextPose(id);
            if (!pose) break;
            const auto& packet = posePackets_.packet(*pose);
            result.bytes += packet.size();
            ++result.poses;
            world.poseSent(id, *pose);
            world.acknowledgePose(id, {pose->id, pose->version});
        }
    }
};

} // namespace multiplayer::benchmark
