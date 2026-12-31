#pragma once

// All current builds are internal. Set this single switch to 0 for distribution
// without campaign tracing. Recording still requires a host launch opt-in.
#ifndef GD_CAMPAIGN_TRACE
#define GD_CAMPAIGN_TRACE 1
#endif

#include "noise.hpp"
#include "zombie_behavior.hpp"

namespace viewer {

// Borrowed on the simulation thread for one authority step. No additions to
// actor storage, saves or snapshots. The disabled hooks fold to no-ops.
struct ZombieTrace {
    enum class Event { sight, chase, state, position, heard, follow, radio, removed, damage };
    struct Probe {
        const char* reason = "range";
        std::array<SightBarrier, 4> rays{};
        std::size_t count = 0;
    };

    virtual ~ZombieTrace() = default;
    virtual void record(const ZombieBehavior&, Event, const ZombiePlayer* = nullptr,
                        const Probe* = nullptr, const NoiseEvent* = nullptr) = 0;

    bool samplePositions = false;
    Probe probe, selected; // One ray test and the current best candidate.
#if GD_CAMPAIGN_TRACE
    inline static thread_local ZombieTrace* active = nullptr;

    struct Scope {
        explicit Scope(ZombieTrace* trace) : previous(active) { active = trace; }
        ~Scope() { active = previous; }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    private:
        ZombieTrace* previous;
    };
#else
    inline static constexpr ZombieTrace* active = nullptr;
#endif
};
} // namespace viewer
