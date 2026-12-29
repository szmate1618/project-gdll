#include "bullet_holes.hpp"
#include <algorithm>

namespace viewer {
void BulletHoles::insert(const BulletHole& hole) {
    // A late join or retry can deliver old hits after the newest ones.
    if (marks_.size()==capacity && hole.id<=marks_.front().id) return;
    const auto at=std::lower_bound(marks_.begin(),marks_.end(),hole.id,
        [](const auto& a,std::uint32_t id) { return a.id<id; });
    if (at!=marks_.end() && at->id==hole.id) return;
    marks_.insert(at,hole);
    if (marks_.size()>capacity) marks_.erase(marks_.begin());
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
