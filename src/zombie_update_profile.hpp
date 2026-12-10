#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ostream>

#if defined(__x86_64__) && defined(__GNUC__)
#include <cpuid.h>
#include <x86intrin.h>
#endif

namespace viewer::zombie_profile {
// Opt-in, simulation-thread wall timing. Only a Capture enables clocks; cold
// loading and queries outside the captured zombie update are excluded.
enum class Stage : std::size_t {
    ground, contacts, coverage, steering, spatial, contactCandidates,
    contactTriangles, contactTrunks, contactDoors, contactProps,
    groundStatic, groundProps, steeringCandidates, behaviorDispatch, scenarioRoutes, navigationControl,
    pathFollowing, steeringTrunks, bodyMovement, crowdSweep, locomotionPose, renderNotifications, travelerPlanning, count
};
inline constexpr std::array<const char*, std::size_t(Stage::count)> names{{
    "ground queries", "contact queries", "navmesh coverage", "Detour steering", "spatial updates",
    "contact candidates", "contact triangles", "contact trunks", "contact doors", "contact props",
    "ground static", "ground props", "steering trunk candidates", "behavior dispatch", "scenario routes", "navigation control",
    "path following", "steering trunk lookup", "body movement", "crowd sweep", "locomotion pose", "render notifications", "traveler segment refresh"
}};
struct Measurement { double seconds = 0; std::uint64_t calls = 0, dropped = 0; };
enum class TravelerFailure : std::size_t {
    zeroVelocity, targetSupport, sceneClearance, targetCoverage, sliceSupport, crowdCorrection, sliceCoverage, count
};
inline constexpr std::array<const char*, std::size_t(TravelerFailure::count)> travelerFailureNames{{
    "zero_velocity", "target_support", "scene_clearance", "target_navmesh", "slice_support", "crowd_correction", "slice_navmesh"
}};
enum class TravelerSolver : std::size_t { direct, cooldown, fallback, count };
inline constexpr std::array<const char*, std::size_t(TravelerSolver::count)> travelerSolverNames{{"direct", "cooldown", "fallback"}};
enum class TravelerSceneReject : std::size_t { invalid, door, triangleCapacity, trunkCapacity, box, vehicle, surface, wall, trunk, count };
inline constexpr std::array<const char*, std::size_t(TravelerSceneReject::count)> travelerSceneNames{{
    "invalid", "door_region", "triangle_capacity", "trunk_capacity", "box", "vehicle", "nonvertical_surface", "wall", "trunk"
}};
struct Profile {
    std::array<Measurement, std::size_t(Stage::count)> stages{};
    double seconds = 0;
    std::uint64_t steps = 0;
    std::uint64_t doorCandidates = 0, doorOverlaps = 0, walkingRegionReuses = 0, simpleTravelerClears = 0;
    std::uint64_t travelerCrowdStops = 0, travelerCrowdSlides = 0;
    std::uint64_t travelerPlans = 0, travelerFallbacks = 0, travelerInterpolations = 0;
    std::array<std::uint64_t, std::size_t(TravelerFailure::count)> travelerFailures{};
    std::array<std::uint64_t, std::size_t(TravelerSolver::count)> travelerSolverSteps{};
    std::array<std::uint64_t, std::size_t(TravelerSceneReject::count)> travelerSceneRejects{};
    double travelerFullSeconds = 0, travelerFullCoverageSeconds = 0;
    // Inclusive phase totals split gameplay pursuit from scenario travel. These
    // overlap the exclusive stages below and must not be added to them.
    double behaviorSeconds = 0, scenarioSeconds = 0;
    std::array<std::uint64_t, 9> behaviorStates{}; // ZombieState order, after each processed behavior.
    std::uint64_t chaseStarts = 0;

    void print(std::ostream& out) const {
        if (!steps) return;
        const double scale = 1000.0 / steps;
        out << "Zombie update breakdown: " << seconds * scale << " ms/step (" << steps << " steps; exclusive stages)\n";
        out << "  inclusive phases: gameplay behavior " << behaviorSeconds * scale
            << " ms; scenario travel " << scenarioSeconds * scale << " ms/step\n";
        out << "  processed behavior states/step: idle " << double(behaviorStates[0])/steps
            << "; looking " << double(behaviorStates[1])/steps
            << "; investigating " << double(behaviorStates[2])/steps
            << "; chasing " << double(behaviorStates[3])/steps
            << "; attacking " << double(behaviorStates[4])/steps
            << "; hiding " << double(behaviorStates[5])/steps
            << "; midnight " << double(behaviorStates[6])/steps
            << "; house investigating " << double(behaviorStates[7])/steps
            << "; searching " << double(behaviorStates[8])/steps
            << "; chase starts " << double(chaseStarts)/steps << '\n';
        double measured = 0;
        for (std::size_t i = 0; i < stages.size(); ++i) {
            measured += stages[i].seconds;
            out << "  " << names[i] << ": " << stages[i].seconds * scale << " ms; "
                << double(stages[i].calls) / steps << " calls/step; "
                << stages[i].dropped << " migrated samples omitted\n";
        }
        out << "  door detail: " << double(doorCandidates)/steps << " collider candidates, "
            << double(doorOverlaps)/steps << " overlaps/step\n";
        out << "  walking contact region reuses: " << double(walkingRegionReuses)/steps << "/step\n";
        out << "  traveler detail: " << double(travelerPlans)/steps << " segment refreshes, "
            << double(travelerFallbacks)/steps << " fallbacks, " << double(travelerInterpolations)/steps
            << " smooth steps, " << double(simpleTravelerClears)/steps << " simple clear sweeps, "
            << double(travelerCrowdStops)/steps << " crowd stops, "
            << double(travelerCrowdSlides)/steps << " crowd slides/step\n";
        out << "  traveler full solver/step:";
        for (std::size_t i=0;i<travelerSolverSteps.size();++i)
            out << ' ' << travelerSolverNames[i] << ' ' << double(travelerSolverSteps[i])/steps;
        out << "; inclusive " << travelerFullSeconds*scale << " ms; coverage within full solver "
            << travelerFullCoverageSeconds*scale << " ms\n";
        out << "  traveler fallback causes/step:";
        for (std::size_t i=0;i<travelerFailures.size();++i)
            out << ' ' << travelerFailureNames[i] << ' ' << double(travelerFailures[i])/steps;
        out << '\n';
        out << "  traveler scene rejection causes/step:";
        for (std::size_t i=0;i<travelerSceneRejects.size();++i)
            out << ' ' << travelerSceneNames[i] << ' ' << double(travelerSceneRejects[i])/steps;
        out << '\n';
        out << "  other update work + timer overhead: " << (seconds - measured) * scale << " ms\n";
    }
};
using Clock = std::chrono::steady_clock;
namespace detail {
// Fine-grained wall-clock reads can dominate tiny queries. Use a calibrated
// invariant TSC when available. Calibration must stay on one CPU; query scopes
// that migrate are omitted and counted. Other platforms retain
// steady_clock. Calibration is cold and independent of CPU turbo frequency.
inline bool hardwareCounter = false;
inline double secondsPerTick = double(Clock::period::num) / Clock::period::den;
inline std::uint64_t ticks(unsigned& cpu) {
#if defined(__x86_64__) && defined(__GNUC__)
    if (hardwareCounter) {
        _mm_lfence();
        const auto value = __rdtscp(&cpu);
        _mm_lfence();
        return value;
    }
#endif
    cpu = 0;
    return std::uint64_t(Clock::now().time_since_epoch().count());
}
} // namespace detail
inline void initializeClock() {
    static const bool initialized = [] {
#if defined(__x86_64__) && defined(__GNUC__)
        unsigned a, b, c, d;
        const bool rdtscp = __get_cpuid(0x80000001, &a, &b, &c, &d) && (d & (1u << 27));
        const bool invariant = __get_cpuid(0x80000007, &a, &b, &c, &d) && (d & (1u << 8));
        if (rdtscp && invariant) {
            detail::hardwareCounter = true;
            bool calibrated = false;
            for (int attempt = 0; attempt < 5 && !calibrated; ++attempt) {
                unsigned firstCpu, lastCpu;
                const auto start = Clock::now();
                const auto first = detail::ticks(firstCpu);
                while (std::chrono::duration<double>(Clock::now() - start).count() < .025) {}
                const auto last = detail::ticks(lastCpu);
                const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
                if (firstCpu == lastCpu && last > first) {
                    detail::secondsPerTick = elapsed / double(last - first);
                    calibrated = true;
                }
            }
            if (!calibrated) detail::hardwareCounter = false;
        }
#endif
        return true;
    }();
    (void)initialized;
}
inline const char* timerName() {
    initializeClock();
    return detail::hardwareCounter ? "calibrated invariant TSC" : "steady_clock";
}
class Timer;
inline thread_local Profile* activeProfile = nullptr;
inline thread_local Timer* activeTimer = nullptr;

// A few coarse steady-clock scopes retain whole-phase timing even when a
// thread migrates. They are independent of exclusive stage accounting.
class PhaseTimer {
public:
    explicit PhaseTimer(double Profile::* seconds) : profile_(activeProfile), seconds_(seconds) {
        if (profile_) start_ = Clock::now();
    }
    ~PhaseTimer() { finish(); }
    void finish() {
        if (!profile_) return;
        profile_->*seconds_ += std::chrono::duration<double>(Clock::now() - start_).count();
        profile_ = nullptr;
    }
    PhaseTimer(const PhaseTimer&) = delete;
    PhaseTimer& operator=(const PhaseTimer&) = delete;
private:
    Profile* profile_;
    double Profile::* seconds_;
    Clock::time_point start_{};
};

// Capture exactly one updateBehavior call. A null target performs no timing.
class Capture {
public:
    explicit Capture(Profile* profile) : profile_(profile), previous_(activeProfile), parent_(activeTimer) {
        activeProfile = profile;
        activeTimer = nullptr;
        if (profile_) { initializeClock(); start_ = Clock::now(); }
    }
    ~Capture() {
        if (profile_) {
            profile_->seconds += std::chrono::duration<double>(Clock::now() - start_).count();
            ++profile_->steps;
        }
        activeProfile = previous_;
        activeTimer = parent_;
    }
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;
private:
    Profile* profile_;
    Profile* previous_;
    Timer* parent_;
    Clock::time_point start_{};
};

// Exclusive stage time: nested measured work belongs to its own stage, so the
// reported stages can be added without double counting.
class Timer {
public:
    explicit Timer(Stage stage) : profile_(activeProfile) {
        if (!profile_) return;
        stage_ = stage;
        children_ = 0;
        parent_ = activeTimer;
        activeTimer = this;
        start_ = detail::ticks(cpu_);
    }
    ~Timer() {
        if (!profile_) return;
        unsigned cpu;
        const auto end = detail::ticks(cpu);
        auto& measurement = profile_->stages[std::size_t(stage_)];
        ++measurement.calls;
        if (cpu == cpu_ && end >= start_) {
            const double elapsed = double(end - start_) * detail::secondsPerTick;
            measurement.seconds += elapsed - children_;
            if (parent_) parent_->children_ += elapsed;
        } else ++measurement.dropped;
        activeTimer = parent_;
    }
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;
private:
    Profile* profile_;
    Stage stage_;
    Timer* parent_;
    std::uint64_t start_;
    unsigned cpu_;
    double children_;
};
} // namespace viewer::zombie_profile
