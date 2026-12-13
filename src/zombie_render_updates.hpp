#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace viewer {

// Single-threaded, deduplicated changes between simulation and render consumers.
// A consumer that misses an acknowledged batch receives a full refresh instead.
class ZombieRenderUpdates {
public:
    struct View {
        std::uint64_t revision;
        bool full;
        const std::vector<std::size_t>* ids;
    };
    ZombieRenderUpdates() = default;
    ZombieRenderUpdates(ZombieRenderUpdates&&) noexcept = default;
    ZombieRenderUpdates& operator=(ZombieRenderUpdates&& other) noexcept;
    // Broader changes subsume a clock update in either notification order.
    void markClock(std::size_t id) { markChange(id, Clock); }
    void markTransform(std::size_t id) { markChange(id, Transform); }
    void mark(std::size_t id, bool bounds) { markChange(id, bounds ? Bounds : Instance); }
    void invalidate();
    View since(std::uint64_t revision) const;
    bool clockOnly(std::size_t id) const { return flags_.at(id) == Clock; }
    // A transform includes the latest clock. Mixing it with an instance
    // change (clip, phase, appearance) requires both staging and bounds.
    bool transformOnly(std::size_t id) const {
        const auto flags = flags_.at(id);
        return flags == Transform || flags == (Transform | Clock);
    }
    bool boundsChanged(std::size_t id) const { return (flags_.at(id) & (Transform | Bounds)) != 0; }
    // Call only after successful processing. A newer publication is retained.
    void acknowledge(std::uint64_t revision) const;

private:
    enum Change : std::uint8_t { Clock = 1, Instance = 2, Bounds = 4, Transform = 8 };
    void markChange(std::size_t id, Change change);
    void clear() const;
    std::uint64_t revision_ = 1;
    mutable std::uint64_t acknowledged_ = 0;
    mutable bool full_ = true;
    mutable std::vector<std::size_t> ids_;
    mutable std::vector<std::uint8_t> flags_;
};

} // namespace viewer
