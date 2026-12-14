#include "dive.hpp"

namespace viewer::boid {
namespace {
// Evaluate the next 1/60 s of a cubic Hermite arc to an endpoint with a
// specified tangent. Rebuilding the remaining arc from the current pose
// lets a mid-dive checkpoint continue without storing extra start poses.
void approach(Bird& bird, Vec3 finish, Vec3 velocity, int ticks) {
    const std::int64_t n = std::clamp(ticks, 1, diveTicks);
    const auto offset = finish - bird.position;
    const auto step = [&](int distance, int start, int end) {
        return narrow((std::int64_t(distance) * 60 * (3*n-2) + n*(n-1)*((n-1)*start-end)) / (60*n*n*n));
    };
    const auto tangent = [&](int distance, int start, int end) {
        return narrow((std::int64_t(distance) * 360 * (n-1) + n*((n-1)*(n-3)*start+(3-2*n)*end)) / (n*n*n));
    };
    const auto v = bird.velocity;
    // Limit deltas before evaluation too: even an unrelated, distant control
    // must not teleport a bird or overflow the integer velocity range.
    const auto d = limited(offset, n * 1000);
    bird.position += limited({step(d.x,v.x,velocity.x), step(d.y,v.y,velocity.y), step(d.z,v.z,velocity.z)}, 950);
    bird.velocity = limited({tangent(d.x,v.x,velocity.x), tangent(d.y,v.y,velocity.y), tangent(d.z,v.z,velocity.z)}, 57000);
    bird.positionRemainder = bird.velocityRemainder = {};
}
}

void flyDive(Bird& bird, const Control& c, int lane) {
    const auto forward = c.attackDirection;
    const auto side = laneOffset(forward,lane);
    if (c.mode == Mode::gathering) {
        // Peel away and spread out before pitching down into the dive.
        const auto gate = c.target + ratio(side,5,1) - ratio(forward,lane,1);
        approach(bird,gate,ratio(forward,10,1)+Vec3{0,-5000,0},static_cast<int>(c.remainingTicks)+1);
        return;
    }
    const int time = elapsedDiveTicks(c) - crossingTick(lane);
    const auto speed = ratio(forward,18,1);
    const auto aim = c.aim + side;
    if (time <= -levelTicks) {
        approach(bird,aim-ratio(speed,levelTicks,60),speed,1-time-levelTicks);
    } else if (time <= levelTicks) {
        bird.position += limited(aim + ratio(speed,time,60) - bird.position,950);
        bird.velocity = speed;
    } else {
        approach(bird,c.exit+ratio(side,7,1),ratio(forward,6,1)+Vec3{0,8000,0},static_cast<int>(c.remainingTicks)+1);
    }
}
} // namespace viewer::boid
