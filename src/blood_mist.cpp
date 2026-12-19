#include "blood_mist.hpp"
#include "water_world.hpp"

#include <cmath>
#include <stdexcept>

namespace viewer {
void BloodMist::emit(glm::vec3 point, BloodMistSize size, double seconds, std::uint32_t excludedObserver) {
    if (!std::isfinite(seconds) || !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) return;
    entries_[slot_] = {{nextId_++,point,0,size},seconds,excludedObserver};
    if (!nextId_) nextId_ = 1;
    slot_ = (slot_+1)%capacity;
}
std::vector<BloodMistBurst> BloodMist::sample(double seconds, const WaterWorld* water) const {
    return collect(seconds, 0, water, duration, cloudSeconds);
}
std::vector<BloodMistBurst> BloodMist::recent(double seconds, std::uint32_t observer, const WaterWorld* water) const {
    return collect(seconds, observer, water, historySeconds, cloudHistorySeconds);
}
std::vector<BloodMistBurst> BloodMist::collect(double seconds, std::uint32_t observer, const WaterWorld* water,
                                               float dryLimit, float wetLimit) const {
    std::vector<BloodMistBurst> result;
    for (const auto& entry : entries_) {
        if (observer && entry.excludedObserver == observer) continue;
        const double age = seconds-entry.seconds;
        if (!entry.burst.id || !std::isfinite(age) || age < 0 || age >= wetLimit) continue;
        if (age >= dryLimit && (!water || water->immersion(entry.burst.position) <= 0)) continue;
        auto burst = entry.burst;
        burst.age = static_cast<float>(age);
        result.push_back(burst);
    }
    return result;
}
void BloodMist::replace(const std::vector<BloodMistBurst>& bursts, double snapshotSeconds) {
    if (bursts.size()>capacity) throw std::runtime_error("Too many blood mist bursts");
    entries_ = {};
    slot_ = 0;
    for (const auto& burst : bursts) {
        entries_[slot_] = {burst,snapshotSeconds-burst.age};
        slot_ = (slot_+1)%capacity;
    }
}
} // namespace viewer
