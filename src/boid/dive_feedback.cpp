#include "dive_feedback.hpp"
#include "dive.hpp"
#include "presentation.hpp"
#include <cmath>

namespace viewer {
namespace {
const char* bearing(glm::vec3 view, glm::vec3 incoming) {
    constexpr const char* labels[] = {"FRONT", "FRONT RIGHT", "RIGHT", "BACK RIGHT",
                                      "BEHIND", "BACK LEFT", "LEFT", "FRONT LEFT"};
    const float forward = view.x * incoming.x + view.z * incoming.z;
    const float right = view.x * incoming.z - view.z * incoming.x;
    return labels[(std::lround(std::atan2(right, forward) * (4.f / 3.14159265f)) + 8) % 8];
}
}

BirdAlert BirdFeedback::update(const boid::Checkpoint& state, std::uint32_t player,
                                glm::vec3 feet, glm::vec3 view, float height) {
    BirdAlert alert;
    for (const auto& flock : state.flocks) {
        const auto& c = flock.control;
        const bool warning = c.mode == boid::Mode::gathering;
        if (!player || player != c.player || (!warning && c.mode != boid::Mode::swooping)) continue;
        const boid::Divers divers(state.seed, flock);
        const auto pass = boid::passId(flock);
        const int time = warning ? -int(c.remainingTicks) : boid::elapsedDiveTicks(c);
        if (time > divers.lastCrossing() + 5) break;
        if (pass != pass_) { pass_ = pass; beat_ = -1; }

        const auto incoming = -boid::toMeters(c.attackDirection);
        const auto aim = boid::toMeters(c.aim);
        const auto offset = feet - aim;
        const float lateral = std::abs(offset.x * incoming.z - offset.z * incoming.x);
        if (warning || (lateral < 1.f && std::abs(glm::dot(offset,incoming)) < 4.f)) {
            alert.warning = warning ? "BIRDS  /  " : "DIVE  /  ";
            alert.warning += bearing(view, incoming);
            alert.warning += height < .7f ? "  /  Stay low" :
                warning ? "  /  Get ready" : "  /  [C] Go prone or sidestep";
        }

        // Trigger from the latest received tick, independent of render interpolation.
        // Never play a backlog of flaps on a late join or after a frame hitch.
        constexpr int interval = 12, passTime = boid::firstCrossing - 3;
        const bool passing = time >= passTime;
        const int beat = warning ? 0 : passing ? 2 + passTime / interval : 1 + time / interval;
        if (beat <= beat_) break;
        beat_ = beat;
        const auto head = feet + glm::vec3(0, height, 0);
        if (passing) {
            if (glm::length(aim - head) < 3.5f) {
                alert.sound = AudioEffect::birdPass;
                alert.source = aim + .6f * incoming;
                alert.gain = .8f;
            }
        } else {
            alert.sound = warning ? AudioEffect::birdCall : AudioEffect::birdWings;
            const float progress = float(time) / boid::firstCrossing;
            alert.gain = warning ? .9f : .32f + .62f * progress;
            alert.pitch = warning ? 1.f : .88f + .27f * progress;
            const auto leader = boid::toMeters(state.birds[flock.firstBird + divers.index(0)].position);
            const auto delta = warning ? boid::toMeters(c.target) - head : leader - head;
            // Keep the call audible with the normal effect distance rolloff.
            alert.source = head + delta * (7.f / std::max(7.f, glm::length(delta)));
        }
        break;
    }
    return alert;
}
} // namespace viewer
