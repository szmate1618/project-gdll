#pragma once
#include "protocol.hpp"
#include <map>

namespace multiplayer {
// One direction on one connection. Only compressed snapshots enter the
// history. Keep their exact pre-compression bytes, never re-encode a replica.
class SnapshotCompression {
public:
    // Server. The result is a complete wire message, ready for fragmentation.
    std::vector<std::uint8_t> pack(const Message& snapshot);
    void acknowledge(std::uint64_t tick, std::uint32_t missionAttempt = 0);

    // Client. A missing reference is recoverable. Malformed input throws.
    std::optional<Snapshot> unpack(const CompressedSnapshot& packet);
    // A delayed update can name a dictionary we intentionally discarded.
    bool retired(std::uint64_t tick) const { return tick <= retiredThrough_; }

private:
    struct Frame {
        std::vector<std::uint8_t> bytes;
        bool acknowledged = false;
    };
    std::uint64_t reference(const Snapshot& snapshot) const;
    void remember(const Snapshot& snapshot, std::vector<std::uint8_t> bytes);

    std::map<std::uint64_t, Frame> frames_;
    std::size_t storedBytes_ = 0;
    std::uint64_t retiredThrough_ = 0;
    std::uint32_t missionAttempt_ = 0;
};
} // namespace multiplayer
