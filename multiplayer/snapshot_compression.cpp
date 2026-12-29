#include "snapshot_compression.hpp"
#define ZSTD_STATIC_LINKING_ONLY // Read the checksum flag from the frame header.
#include <zstd.h>
#include <memory>
#include <stdexcept>

namespace multiplayer {
namespace {
constexpr std::size_t maxFrames = 64, historyBytes = 2 * 1024 * 1024;
constexpr std::uint64_t maxAgeTicks = 3 * 60;
constexpr std::size_t envelopeBytes = 9 + sizeof(std::uint64_t); // Protocol header and reference tick.
}

void SnapshotCompression::acknowledge(std::uint64_t tick, std::uint32_t missionAttempt) {
    // Match World::submit. A zero attempt is an unscoped receipt.
    if (missionAttempt && missionAttempt != missionAttempt_) return;
    // Partial updates have different contents. A later receipt says nothing
    // about which intervening snapshots survived loss or queue replacement.
    const auto it = frames_.find(tick);
    if (it != frames_.end()) it->second.acknowledged = true;
}

std::uint64_t SnapshotCompression::reference(const Snapshot& snapshot) const {
    if (missionAttempt_ != snapshot.missionAttempt) return 0;
    // Replication staggers distant and middle ranks over 60 and 12 ticks.
    // Matching that schedule often puts the same records in the same order.
    std::uint64_t middle = 0, newest = 0;
    for (auto it = frames_.rbegin(); it != frames_.rend(); ++it) {
        if (it->first >= snapshot.tick) continue;
        const auto age = snapshot.tick - it->first;
        if (age > maxAgeTicks) break;
        if (!it->second.acknowledged) continue;
        if (age % 60 == 0) return it->first;
        if (!middle && age % 12 == 0) middle = it->first;
        if (!newest) newest = it->first;
    }
    return middle ? middle : newest;
}

void SnapshotCompression::remember(const Snapshot& snapshot, std::vector<std::uint8_t> bytes) {
    if (retired(snapshot.tick)) return; // Also reserves tick zero for independent frames.
    if (missionAttempt_ != snapshot.missionAttempt) {
        if (!frames_.empty()) {
            if (snapshot.tick <= frames_.rbegin()->first) return;
            retiredThrough_ = frames_.rbegin()->first;
        }
        frames_.clear();
        storedBytes_ = 0;
        missionAttempt_ = snapshot.missionAttempt;
    }
    const auto size = bytes.size();
    if (!frames_.emplace(snapshot.tick, Frame{std::move(bytes)}).second) return;
    storedBytes_ += size;
    while (frames_.size() > maxFrames || storedBytes_ > historyBytes ||
           frames_.rbegin()->first - frames_.begin()->first > maxAgeTicks) {
        // The sender also retained every subsequent frame we received, or
        // reset its history. It cannot still use this tick for a new update.
        retiredThrough_ = frames_.begin()->first;
        storedBytes_ -= frames_.begin()->second.bytes.size();
        frames_.erase(frames_.begin());
    }
}

std::vector<std::uint8_t> SnapshotCompression::pack(const Message& message) {
    const auto& snapshot = std::get<Snapshot>(message);
    auto bytes = encode(message); // Enforce the full size limit before compression.
    if (bytes.size() < 256) return bytes;

    CompressedSnapshot packet;
    packet.referenceTick = reference(snapshot);
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context(ZSTD_createCCtx(), ZSTD_freeCCtx);
    if (!context || ZSTD_isError(ZSTD_CCtx_setParameter(context.get(), ZSTD_c_compressionLevel, 1)) ||
        ZSTD_isError(ZSTD_CCtx_setParameter(context.get(), ZSTD_c_checksumFlag, 1))) return bytes;
    if (packet.referenceTick) {
        const auto& dictionary = frames_.at(packet.referenceTick).bytes;
        if (ZSTD_isError(ZSTD_CCtx_loadDictionary(context.get(), dictionary.data(), dictionary.size()))) return bytes;
    }
    // A compressed update must be strictly smaller even with the envelope.
    packet.frame.resize(bytes.size() - envelopeBytes - 1);
    const auto size = ZSTD_compress2(context.get(), packet.frame.data(), packet.frame.size(),
                                     bytes.data(), bytes.size());
    if (ZSTD_isError(size)) return bytes;
    packet.frame.resize(size);
    auto result = encode(std::move(packet));
    remember(snapshot, std::move(bytes));
    return result;
}

std::optional<Snapshot> SnapshotCompression::unpack(const CompressedSnapshot& packet) {
    const auto& frame = packet.frame;
    ZSTD_frameHeader header{};
    if (ZSTD_getFrameHeader(&header, frame.data(), frame.size()) != 0 || !header.checksumFlag)
        throw std::runtime_error("Invalid compressed snapshot header or missing checksum");
    const auto size = header.frameContentSize;
    if (size > maxMessageBytes || size <= envelopeBytes + frame.size() ||
        ZSTD_findFrameCompressedSize(frame.data(), frame.size()) != frame.size())
        throw std::runtime_error("Invalid compressed snapshot size");
    const auto dictionary = frames_.find(packet.referenceTick);
    if (packet.referenceTick && dictionary == frames_.end()) return std::nullopt;
    const auto* base = packet.referenceTick ? &dictionary->second.bytes : nullptr;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> context(ZSTD_createDCtx(), ZSTD_freeDCtx);
    if (!context || ZSTD_decompress_usingDict(context.get(), bytes.data(), bytes.size(),
            frame.data(), frame.size(), base ? base->data() : nullptr, base ? base->size() : 0) != size)
        throw std::runtime_error("Invalid compressed snapshot");

    auto message = decode(bytes.data(), bytes.size());
    auto* snapshot = std::get_if<Snapshot>(&message);
    if (!snapshot || (base && (snapshot->tick <= packet.referenceTick ||
            snapshot->tick - packet.referenceTick > maxAgeTicks || snapshot->missionAttempt != missionAttempt_)))
        throw std::runtime_error("Invalid snapshot reference or payload");
    remember(*snapshot, std::move(bytes));
    return std::move(*snapshot);
}
} // namespace multiplayer
