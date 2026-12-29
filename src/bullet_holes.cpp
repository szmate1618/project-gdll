#include "bullet_holes.hpp"
#include <algorithm>

namespace viewer {
void BulletHoles::insert(const BulletHole& hole) {
    // Retries and area catch-up can arrive out of order. Keep the newest
    // marks by original impact time, independent of packet arrival.
    const auto at=std::lower_bound(marks_.begin(),marks_.end(),hole.id,
        [](const auto& a,std::uint32_t id) { return a.id<id; });
    if (at!=marks_.end() && at->id==hole.id) return;
    marks_.insert(at,hole);
    if (marks_.size()>1024) marks_.erase(marks_.begin());
}
void BulletHoles::advance(std::uint64_t tick) {
    marks_.erase(marks_.begin(),std::find_if(marks_.begin(),marks_.end(),[&](const auto& mark) {
        return tick<mark.tick || tick-mark.tick<bulletLifetimeTicks;
    }));
}
void BulletHoles::acknowledge(std::uint64_t command) {
    previews.erase(previews.begin(),std::find_if(previews.begin(),previews.end(),[&](const Preview& p) {
        return p.command>command;
    }));
}
void BulletHoles::clear() {
    marks_.clear();
    previews.clear();
}
} // namespace viewer
