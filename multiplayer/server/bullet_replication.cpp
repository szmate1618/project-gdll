#include "bullet_replication.hpp"
#include <algorithm>
#include <cmath>

namespace multiplayer {
namespace {
constexpr std::size_t nearbyLimit=128;
std::pair<int,int> cell(glm::vec3 p) {
    return {int(std::floor(p.x/viewer::bulletDistance)),int(std::floor(p.z/viewer::bulletDistance))};
}
}

void BulletHistory::retire() {
    const auto& oldest=history_.front().hole;
    const auto it=cells_.find(cell(oldest.hit.point));
    auto& ids=it->second;
    ids.pop_front();
    if (ids.empty()) cells_.erase(it);
    history_.pop_front();
}

void BulletHistory::add(viewer::BuildingHit hit,std::uint32_t shooter,std::uint64_t tick) {
    if (history_.size()==capacity) retire();
    cells_[cell(hit.point)].push_back(next_);
    history_.push_back({{hit,next_++},shooter,tick});
}

void BulletHistory::nearby(glm::vec3 feet,std::uint32_t observer,std::uint64_t tick,
                            std::vector<const viewer::BulletHole*>& out) const {
    out.clear();
    if (history_.empty()) return;
    const auto [x,z]=cell(feet);
    const auto close=[&](const auto& mark) {
        const auto d=mark.hit.point-feet;
        return glm::dot(d,d)<=viewer::bulletDistance*viewer::bulletDistance;
    };
    for (int i=x-1;i<=x+1;++i) for (int j=z-1;j<=z+1;++j) {
        const auto it=cells_.find({i,j});
        if (it==cells_.end()) continue;
        // Limit catch-up after filtering by distance. A busy far corner of
        // the same cell must not hide an older hit right beside the player.
        const auto& ids=it->second;
        const auto end=out.size()+nearbyLimit;
        for (auto id=ids.rbegin();id!=ids.rend() && out.size()<end;++id) {
            const auto& mark=history_[*id-firstId()].hole;
            if (close(mark)) out.push_back(&mark);
        }
    }
    // A shooter looking through a scope can confirm a distant hit too.
    for (auto it=history_.rbegin();it!=history_.rend() && tick-it->firedAt<120;++it)
        if (it->shooter==observer && !close(it->hole)) out.push_back(&it->hole);
    const auto newer=[](const auto* a,const auto* b) { return a->id>b->id; };
    if (out.size()>nearbyLimit) {
        std::nth_element(out.begin(),out.begin()+nearbyLimit,out.end(),newer);
        out.resize(nearbyLimit);
    }
    std::sort(out.begin(),out.end(),newer);
}

void BulletReplication::acknowledge(std::uint64_t tick) {
    while (!receipts_.empty() && receipts_.front().tick<=tick) {
        const auto& receipt=receipts_.front();
        // An exact receipt confirms the marks. A newer acknowledgement can
        // skip a lost or coalesced snapshot. Retry its IDs at most once.
        if (receipt.tick<tick) for (auto id:receipt.ids) {
            const auto it=delivery_.find(id);
            if (it!=delivery_.end()) it->second=Delivery::retry;
        }
        receipts_.pop_front();
    }
}

void BulletReplication::append(const BulletHistory& history,glm::vec3 feet,std::uint32_t observer,
                               std::size_t budget,Snapshot& snapshot) {
    if (snapshot.tick<=lastTick_) return;
    lastTick_=snapshot.tick;
    delivery_.erase(delivery_.begin(),delivery_.lower_bound(history.firstId()));
    const auto limit=std::min(maxBulletUpdates,budget/bulletUpdateBytes);
    if (!limit) return;
    std::vector<const viewer::BulletHole*> selected;
    history.nearby(feet,observer,snapshot.tick,selected);
    Receipt receipt{snapshot.tick,{}};
    // Give fresh hits priority over replays. A second send is final even if
    // both packets were lost. Gameplay never waits for a cosmetic update.
    for (const bool retry:{false,true}) {
        for (const auto* mark:selected) {
            if (snapshot.bulletHoles.size()==limit) break;
            auto it=delivery_.find(mark->id);
            if (retry) {
                if (it==delivery_.end() || it->second!=Delivery::retry) continue;
                it->second=Delivery::sent;
            } else {
                if (it!=delivery_.end()) continue;
                delivery_.emplace(mark->id,Delivery::sent);
                receipt.ids.push_back(mark->id);
            }
            snapshot.bulletHoles.push_back(*mark);
        }
    }
    if (!receipt.ids.empty()) {
        receipts_.push_back(std::move(receipt));
        if (receipts_.size()>256) receipts_.pop_front();
    }
}
} // namespace multiplayer
