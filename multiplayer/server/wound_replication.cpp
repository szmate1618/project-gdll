#include "wound_replication.hpp"
#include "wound_codec.hpp"
#include <stdexcept>

namespace multiplayer {
void WoundReplication::append(const std::vector<viewer::ZombieContentPose>& selected,
                              std::size_t budget, Snapshot& out) {
    if (out.tick<lastTick_ || selected.size()>maxWoundContents)
        throw std::logic_error("Invalid wound replication batch");
    // Two different snapshots at the same tick are indistinguishable to the
    // receiver. Defer confirmation of that tick to the next distinct sample.
    const bool repeated=out.tick==lastTick_;
    lastTick_=out.tick;
    if (repeated && !receipts_.empty() && receipts_.back().tick==out.tick)
        receipts_.pop_back();

    for (auto& item : entries_) item.second.selected=false;
    for (const auto& pose : selected) {
        auto it=entries_.find(pose.id);
        if (it==entries_.end()) {
            // Keep space bounded even if interest churns during a long loss.
            if (entries_.size()==maxTrackedContents) continue;
            it=entries_.emplace(pose.id,Entry{pose,out.tick}).first;
        }
        auto& entry=it->second;
        if (entry.removed || !(entry.pose==pose)) entry=Entry{pose,out.tick};
        entry.selected=true;
    }
    for (auto& item : entries_) {
        auto& entry=item.second;
        if (entry.selected || entry.removed) continue;
        entry.changed=out.tick;
        entry.removed=entry.pending=true;
    }

    // Rotate the starting key on overflow. A rope always fits as one record
    // or waits intact, even when other world updates leave very little room.
    Receipt receipt{out.tick,{}};
    auto it=entries_.lower_bound(next_);
    bool deferred=false;
    for (std::size_t n=0; n<entries_.size(); ++n,++it) {
        if (it==entries_.end()) it=entries_.begin();
        const auto& [id,entry]=*it;
        if (!entry.pending) continue;
        const auto cost=entry.removed ? 4 : woundPoseBytes(entry.pose);
        if (budget<cost) {
            if (!deferred) next_=id;
            deferred=true;
            continue;
        }
        budget-=cost;
        if (entry.removed) out.removedWoundContents.push_back(id);
        else out.woundContents.push_back(entry.pose);
        receipt.ids.push_back(id);
    }
    if (!repeated && !receipt.ids.empty()) {
        receipts_.push_back(std::move(receipt));
        if (receipts_.size()>128) receipts_.pop_front();
    }
}

void WoundReplication::acknowledge(std::uint64_t tick) {
    if (!tick || tick>lastTick_) return;
    while (!receipts_.empty() && receipts_.front().tick<=tick) {
        const auto& receipt=receipts_.front();
        if (receipt.tick==tick) for (const auto id : receipt.ids) {
            const auto it=entries_.find(id);
            if (it==entries_.end() || it->second.changed>tick) continue;
            if (it->second.removed) entries_.erase(it);
            else it->second.pending=false;
        }
        receipts_.pop_front();
    }
}
} // namespace multiplayer
