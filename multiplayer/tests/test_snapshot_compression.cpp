#include "snapshot_compression.hpp"
#include "fragments.hpp"
#include "outgoing_snapshots.hpp"
#include <zstd.h>
#include <algorithm>
#include <iostream>
#include <memory>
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

// Build a wire frame independently of the sender so malformed inner messages
// still have valid framing and reach the normal protocol checks.
CompressedSnapshot frameOf(const std::vector<std::uint8_t>& bytes, bool checksum = true) {
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context(ZSTD_createCCtx(), ZSTD_freeCCtx);
    require(context && !ZSTD_isError(ZSTD_CCtx_setParameter(context.get(), ZSTD_c_checksumFlag, checksum)),
            "Cannot configure validation fixture");
    CompressedSnapshot packet;
    packet.frame.resize(ZSTD_compressBound(bytes.size()));
    const auto n = ZSTD_compress2(context.get(), packet.frame.data(), packet.frame.size(), bytes.data(), bytes.size());
    require(!ZSTD_isError(n), "Cannot construct validation fixture");
    packet.frame.resize(n);
    return packet;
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

void queuedLoss() {
    SnapshotCompression sender, receiver;
    OutgoingSnapshots queue;
    Fragments incoming;
    queue.enqueue(sender.pack(crowd(3)));
    std::vector<Fragment> fragments;
    std::vector<std::uint8_t> blocked;
    // Send one fragment, then hit backpressure. Two more snapshots are
    // generated before the transport is ready for the second fragment.
    queue.pump(maxMessageBytes, [&](const auto& bytes) {
        if (!fragments.empty()) {
            blocked = bytes;
            return false;
        }
        fragments.push_back(std::get<Fragment>(decode(bytes.data(), bytes.size())));
        return true;
    });
    require(!blocked.empty(), "Expected an interrupted multi-fragment transfer");
    queue.enqueue(sender.pack(crowd(6)));
    queue.enqueue(sender.pack(crowd(9)));
    queue.pump(maxMessageBytes, [&](const auto& bytes) {
        if (fragments.size() == 1) require(bytes == blocked, "Queue skipped a blocked fragment");
        fragments.push_back(std::get<Fragment>(decode(bytes.data(), bytes.size())));
        return true;
    });
    require(queue.empty(), "Queue did not drain");

    // Hold back the first fragment of tick 3. Complete the newer transfer
    // in reverse order, then deliver that held fragment after the receipt.
    const auto& held = fragments.front();
    const auto& newest = fragments.back();
    require(held.message != newest.message, "Missing replacement transfer");
    for (const auto& f : fragments) {
        if (f.message == held.message) {
            if (f.index) require(!incoming.add(f), "Incomplete update was published");
        } else require(f.message == newest.message, "Superseded update was transmitted");
    }
    for (auto it = fragments.rbegin(); it != fragments.rend() && it->message == newest.message; ++it) {
        const auto bytes = incoming.add(*it);
        if (!bytes) continue;
        const auto packet = std::get<CompressedSnapshot>(decode(bytes->data(), bytes->size()));
        require(!packet.referenceTick, "First complete update used unconfirmed history");
        const auto accepted = receiver.unpack(packet).value();
        require(encode(accepted) == encode(crowd(9)), "Queue delivered obsolete state");
        sender.acknowledge(accepted.tick);
    }
    require(!incoming.add(held), "Delayed fragment revived the older update");

    // Each lost tick would win the 60-tick preference if a receipt for
    // tick 9 were accidentally interpreted as cumulative.
    for (const auto tick : {63, 66}) {
        auto state = crowd(tick);
        state.zombies[17].root[3].x += 2;
        const auto packet = pack(sender, state);
        require(packet.referenceTick == 9 && encode(receiver.unpack(packet).value()) == encode(state),
                "Dropped or superseded snapshot became a dictionary");
    }
}

void historyLimits() {
    SnapshotCompression sender, receiver;
    auto state = crowd(0);
    state.zombies.resize(32);
    const auto deliver = [&](std::uint64_t tick) {
        state.tick = tick;
        auto packet = pack(sender, state);
        require(encode(receiver.unpack(packet).value()) == encode(state), "History boundary changed state");
        return packet;
    };
    deliver(0);
    sender.acknowledge(0);
    require(!deliver(3).referenceTick, "Tick zero became a dictionary");
    constexpr std::uint64_t start = (1ULL << 32) + 1;
    deliver(start);
    sender.acknowledge(start);
    const auto oldest = deliver(start + 180);
    require(oldest.referenceTick == start, "Full-width reference expired at the age limit");
    require(!deliver(start + 181).referenceTick && !receiver.unpack(oldest),
            "Reference survived past the age limit");

    // A burst of small updates reaches the frame limit before either other limit.
    const auto first = start + 400;
    deliver(first);
    sender.acknowledge(first);
    for (auto tick = first + 1; tick < first + 64; ++tick) deliver(tick);
    const auto last = deliver(first + 64);
    require(last.referenceTick == first, "Oldest of 64 frames was evicted early");
    sender.acknowledge(first);
    require(!deliver(first + 65).referenceTick && !receiver.unpack(last),
            "A delayed receipt revived an evicted frame");
}

void delayedAndInvalidReferences() {
    SnapshotCompression sender, receiver;
    auto state = crowd(60);
    state.missionAttempt = 1;
    const auto delayed = pack(sender, state);
    state.missionAttempt = 2;
    state.tick = 63;
    const auto current = pack(sender, state);
    require(receiver.unpack(current).value().tick == 63, "Mission restart failed");
    sender.acknowledge(63, 0);
    state.tick = 64;
    require(!pack(sender, state).referenceTick, "An untagged receipt selected a mission dictionary");
    sender.acknowledge(63, 2);

    // An old independent update can arrive after a retry. Neither it nor a
    // duplicate of the new frame should displace the acknowledged dictionary.
    receiver.unpack(delayed);
    receiver.unpack(current);
    receiver.unpack(delayed);
    const auto invalid = [&](std::uint64_t tick, std::uint32_t attempt, const char* message) {
        auto wrong = crowd(tick);
        wrong.missionAttempt = attempt;
        auto packet = frameOf(encode(wrong));
        packet.referenceTick = 63;
        rejects([&] { receiver.unpack(packet); }, message);
    };
    invalid(63, 2, "Self-reference accepted");
    invalid(62, 2, "Forward reference accepted");
    invalid(244, 2, "Reference older than 180 ticks accepted");
    invalid(66, 1, "Cross-mission reference accepted");

    state.tick = 66;
    const auto next = pack(sender, state);
    require(next.referenceTick == 63 && encode(receiver.unpack(next).value()) == encode(state),
            "Reordered or invalid data poisoned the current dictionary");

    // A reference tick alone cannot establish that the receiver has the
    // right bytes. Use a second peer with different actor IDs at that tick.
    SnapshotCompression other;
    state.tick = 63;
    for (auto& zombie : state.zombies) ++zombie.id;
    require(other.unpack(frameOf(encode(state))).has_value(), "Cannot seed alternate dictionary");
    rejects([&] { other.unpack(next); }, "Mismatched dictionary silently changed a snapshot");
}

void byteLimits() {
    SnapshotCompression sender, receiver;
    auto state = crowd(1);
    for (std::uint32_t id : {1u, 2u}) {
        auto& player = state.players.emplace_back();
        player.id = id;
        player.inventoryPlacements.resize(1024);
    }
    // Fill the last bytes with storage names, using the real wire size so
    // other player fields can change without shifting the test boundary.
    auto remaining = maxMessageBytes - encode(state).size();
    for (auto& player : state.players)
        for (auto& item : player.inventoryPlacements) {
            item.storage.assign(std::min<std::size_t>(remaining, 192), 'x');
            remaining -= item.storage.size();
        }
    require(encode(state).size() == maxMessageBytes, "Fixture must fill the 256 KiB message limit");
    auto packet = pack(sender, state);
    require(encode(receiver.unpack(packet).value()) == encode(state), "Maximum snapshot changed in transit");
    sender.acknowledge(1);
    // Exactly eight maximum-sized payloads fit the 2 MiB history.
    for (state.tick = 2; state.tick <= 9; ++state.tick) {
        packet = pack(sender, state);
        require(packet.referenceTick == 1 && receiver.unpack(packet).value().tick == state.tick,
                "Reference evicted before exceeding the byte budget");
    }
    require(!receiver.unpack(packet) && !pack(sender, state).referenceTick,
            "Reference retained beyond the byte budget");
    state.players.back().inventoryPlacements.back().storage.push_back('x');
    rejects([&] { sender.pack(state); }, "One excess byte bypassed the uncompressed limit");
}

void validation() {
    SnapshotCompression sender, receiver;
    Snapshot tiny;
    require(sender.pack(tiny) == encode(tiny), "Small standalone snapshot unnecessarily wrapped");
    auto empty = encode(CompressedSnapshot{0, {1}});
    empty.pop_back();
    rejects([&] { decode(empty.data(), empty.size()); }, "Empty snapshot envelope accepted");
    auto request = encode(SnapshotResync{});
    request.push_back(1);
    rejects([&] { decode(request.data(), request.size()); }, "Trailing resync data accepted");
    auto packet = pack(sender, crowd(101));
    packet.frame.back() ^= 1;
    rejects([&] { receiver.unpack(packet); }, "Corrupt frame checksum accepted");
    packet.frame.back() ^= 1;
    packet.frame.push_back(0);
    rejects([&] { receiver.unpack(packet); }, "Trailing compressed data accepted");
    packet.frame.resize(5);
    rejects([&] { receiver.unpack(packet); }, "Truncated frame accepted");
    const auto raw = encode(crowd(102));
    const auto unchecked = frameOf(raw, false);
    rejects([&] { receiver.unpack(unchecked); }, "Snapshot without a content checksum accepted");
    auto checked = frameOf(raw);
    require(encode(receiver.unpack(checked).value()) == raw, "Valid checked frame rejected");
    const auto extra = frameOf(raw);
    checked.frame.insert(checked.frame.end(), extra.frame.begin(), extra.frame.end());
    rejects([&] { receiver.unpack(checked); }, "Concatenated frames accepted");
    auto malformed = raw;
    malformed.pop_back();
    const auto truncated = frameOf(malformed);
    rejects([&] { receiver.unpack(truncated); }, "Truncated snapshot inside a valid frame accepted");
    const auto oversized = frameOf(std::vector<std::uint8_t>(maxMessageBytes + 1));
    rejects([&] { receiver.unpack(oversized); }, "Oversized compressed payload accepted");
    const auto fragment = frameOf(encode(Fragment{1, 1800, 0, std::vector<std::uint8_t>(900)}));
    rejects([&] { receiver.unpack(fragment); }, "Compressed fragment accepted");
    const auto nested = frameOf(encode(pack(sender, crowd(102))));
    rejects([&] { receiver.unpack(nested); }, "Nested compression accepted");
}
} // namespace

int main() {
    try {
        schedulesAndLoss();
        queuedLoss();
        historyLimits();
        delayedAndInvalidReferences();
        byteLimits();
        validation();
        std::cout << "Snapshot compression, receipt selection, recovery and wire limits passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
