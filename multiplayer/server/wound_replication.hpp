#pragma once

#include "protocol.hpp"
#include <deque>
#include <map>

namespace multiplayer {
// Per-peer full poses, independently replaceable. Missing records mean "keep".
// A receipt is specific to the snapshot and cannot cover a budget-skipped ID.
class WoundReplication {
public:
    void append(const std::vector<viewer::ZombieContentPose>& selected, std::size_t budget, Snapshot& out);
    void acknowledge(std::uint64_t tick);
private:
    struct Entry {
        viewer::ZombieContentPose pose;
        std::uint64_t changed = 0;
        bool selected = false, removed = false, pending = true;
    };
    struct Receipt {
        std::uint64_t tick;
        std::vector<std::uint32_t> ids;
    };
    std::map<std::uint32_t,Entry> entries_;
    std::deque<Receipt> receipts_;
    std::uint32_t next_ = 0;
    std::uint64_t lastTick_ = 0;
};
} // namespace multiplayer
