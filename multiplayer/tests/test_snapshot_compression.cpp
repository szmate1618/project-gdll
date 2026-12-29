#include "snapshot_compression.hpp"
#include "fragments.hpp"
#include "outgoing_snapshots.hpp"
#include <zstd.h>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class F> void rejects(F run, const char* message) {
    try { run(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error(message);
}

Snapshot crowd(std::uint64_t tick) {
    Snapshot state;
    state.tick = tick;
    for (std::uint32_t i = 0; i < maxZombieUpdatesPerSnapshot; ++i) {
        auto& z = state.zombies.emplace_back();
        z.id = i * 31;
        z.root[3] = {float(i % 97), 0.f, float(i / 97), 1.f};
        z.updatePeriodTicks = i < 256 ? 3 : i < 448 ? 12 : 60;
    }
    return state;
}

CompressedSnapshot pack(SnapshotCompression& sender, const Snapshot& state) {
    const auto bytes = sender.pack(state);
    require(bytes.size() < encode(state).size(), "Compression increased the wire size");
    return std::get<CompressedSnapshot>(decode(bytes.data(), bytes.size()));
}

void schedulesAndLoss() {
    SnapshotCompression sender, receiver;
    auto state = crowd(3);
    const auto first = pack(sender, state);
    require(!first.referenceTick && first.frame.size() > fragmentBytes, "Expected fragmented initial state");
    OutgoingSnapshots outgoing;
    outgoing.enqueue(encode(first));
    Fragments fragments;
    std::vector<Fragment> packets;
    outgoing.pump(maxMessageBytes, [&](const auto& bytes) {
        packets.push_back(std::get<Fragment>(decode(bytes.data(), bytes.size())));
        return true;
    });
    for (auto it = packets.rbegin(); it != packets.rend(); ++it) {
        auto complete = fragments.add(*it);
        if (!complete) continue;
        const auto packet = std::get<CompressedSnapshot>(decode(complete->data(), complete->size()));
        require(encode(receiver.unpack(packet).value()) == encode(state), "Initial state changed in transit");
    }
    sender.acknowledge(900); // Not an exact receipt.
    state.tick = 6;
    require(!pack(sender, state).referenceTick, "An unsent tick enabled dictionary compression");
    sender.acknowledge(3);
    state.tick = 51;
    auto middle = pack(sender, state);
    require(middle.referenceTick == 3 && receiver.unpack(middle).value().tick == 51,
            "Loss of tick 6 broke recovery from the last receipt");
    sender.acknowledge(51);
    state.tick = 60;
    auto newest = pack(sender, state);
    require(newest.referenceTick == 51 && receiver.unpack(newest).value().tick == 60, "Latest receipt not used");
    sender.acknowledge(60);
    state.tick = 63;
    state.zombies[17].walking = true;
    state.zombies[17].walkSeconds = 12.5f;
    state.zombies[233].activeAttackRevision = 42;
    state.zombies[233].fallPhase = viewer::ZombieFallPhase::down;
    const auto aligned = pack(sender, state);
    require(aligned.referenceTick == 3 && aligned.frame.size() < first.frame.size() / 4,
            "Matching the distant update schedule did not reuse the crowd");
    require(encode(receiver.unpack(aligned).value()) == encode(state), "Changed poses failed to round-trip");
    state.tick = 75;
    require(pack(sender, state).referenceTick == 51, "Matching the middle schedule lost to a newer receipt");

    SnapshotCompression reconnected;
    require(!reconnected.unpack(aligned), "A new peer decoded against another peer's history");
    sender = {}; // SnapshotResync clears this peer's history.
    sender.acknowledge(60);
    const auto independent = pack(sender, state);
    require(!independent.referenceTick && reconnected.unpack(independent).value().tick == 75,
            "Delayed receipt prevented independent recovery");
    sender.acknowledge(75);
    state.tick = 78;
    state.missionAttempt = 2;
    const auto restarted = pack(sender, state);
    require(!restarted.referenceTick && reconnected.unpack(restarted).value().missionAttempt == 2,
            "Mission retry reused a previous mission's state");
    sender.acknowledge(78);
    state.tick = 300;
    require(!pack(sender, state).referenceTick, "Stale dictionary survived a long gap");
}

void boundsAndValidation() {
    SnapshotCompression sender, receiver;
    Snapshot tiny;
    require(sender.pack(tiny) == encode(tiny), "Small standalone snapshot unnecessarily wrapped");
    auto state = crowd(1);
    auto& p = state.players.emplace_back();
    p.id = 1;
    p.inventoryPlacements.resize(1024, viewer::ItemPlacement{std::string(192, 'x')});
    receiver.unpack(pack(sender, state)).value();
    sender.acknowledge(1);
    state.tick = 2;
    const auto dependent = pack(sender, state);
    require(dependent.referenceTick == 1, "Large snapshot did not use a reference");
    for (state.tick = 3; state.tick <= 15; ++state.tick)
        receiver.unpack(pack(sender, state)).value();
    require(!receiver.unpack(dependent) && !pack(sender, state).referenceTick,
            "Byte budget did not evict an old reference");
    state.players.push_back(state.players.front());
    state.players.back().id = 2;
    rejects([&] { sender.pack(state); }, "Compressible state bypassed the full message limit");

    auto packet = pack(sender, crowd(101));
    packet.frame.back() ^= 1;
    rejects([&] { receiver.unpack(packet); }, "Corrupt frame checksum accepted");
    packet.frame.back() ^= 1;
    packet.frame.push_back(0);
    rejects([&] { receiver.unpack(packet); }, "Trailing compressed data accepted");
    packet.frame.resize(5);
    rejects([&] { receiver.unpack(packet); }, "Truncated frame accepted");
    const auto invalid = [&](const std::vector<std::uint8_t>& raw) {
        CompressedSnapshot bad;
        bad.frame.resize(ZSTD_compressBound(raw.size()));
        const auto n = ZSTD_compress(bad.frame.data(), bad.frame.size(), raw.data(), raw.size(), 1);
        require(!ZSTD_isError(n), "Cannot construct validation fixture");
        bad.frame.resize(n);
        rejects([&] { receiver.unpack(bad); }, "Invalid compressed payload accepted");
    };
    invalid(std::vector<std::uint8_t>(maxMessageBytes + 1));
    invalid(encode(Fragment{1, 1800, 0, std::vector<std::uint8_t>(900)}));
    invalid(encode(pack(sender, crowd(102))));
}
} // namespace

int main() {
    try {
        schedulesAndLoss();
        boundsAndValidation();
        std::cout << "Snapshot compression, receipt selection, recovery and wire limits passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
