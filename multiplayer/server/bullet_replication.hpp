#pragma once

#include "protocol.hpp"
#include <deque>
#include <map>

namespace multiplayer {
// Authority owns a bounded chronological log. Cells index it by serial number,
// so pruning a crowded cell never renumbers another player's pending marks.
class BulletHistory {
public:
    static constexpr std::size_t capacity=4096;
    void add(viewer::BuildingHit hit,std::uint32_t shooter,std::uint64_t tick);
    void nearby(glm::vec3 feet,std::uint32_t observer,std::uint64_t tick,
                std::vector<const viewer::BulletHole*>& out) const;
    std::uint32_t firstId() const { return next_-static_cast<std::uint32_t>(history_.size()); }
private:
    struct Entry {
        viewer::BulletHole hole;
        std::uint32_t shooter;
        std::uint64_t firedAt; // Only for the shooter's distant confirmation.
    };
    void retire();
    std::uint32_t next_=1;
    std::deque<Entry> history_;
    std::map<std::pair<int,int>,std::deque<std::uint32_t>> cells_;
};

class BulletReplication {
public:
    void append(const BulletHistory& history,glm::vec3 feet,std::uint32_t observer,
                std::size_t budget,Snapshot& snapshot);
    void acknowledge(std::uint64_t tick);
private:
    enum class Delivery { sent, retry };
    struct Receipt {
        std::uint64_t tick;
        std::vector<std::uint32_t> ids;
    };
    std::map<std::uint32_t,Delivery> delivery_;
    std::deque<Receipt> receipts_;
    std::uint64_t lastTick_=0;
};
} // namespace multiplayer
