#include "vehicle_physics.hpp"
#include "vehicle_collision.hpp"
#include "water_world.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
glm::vec3 vector(b3Vec3 v) { return {v.x, v.y, v.z}; }
b3Vec3 vector(glm::vec3 v) { return {v.x, v.y, v.z}; }

// The free surface stays horizontal as the cab rolls. Trucks exclude their
// cargo deck. For passenger cars, fit the compartment around the seat rows.
VehicleCabinConfig compartment(const VehicleConfig& c) {
    if (c.cabin) return *c.cabin;
    float front = c.seats.front().eyePosition.z, rear = front;
    float roof = c.dimensions.y - vehiclePivotHeight;
    for (const auto& seat : c.seats) {
        front = std::min(front, seat.eyePosition.z);
        rear = std::max(rear, seat.eyePosition.z);
        roof = std::max(roof, seat.eyePosition.y + .1f);
    }
    constexpr float floor = .32f - vehiclePivotHeight;
    return {{0, (roof+floor)*.5f, (front+rear)*.5f},
            {.44f*c.bodyWidth.value_or(c.dimensions.x), (roof-floor)*.5f, (rear-front)*.5f+.42f}};
}

float rise(glm::quat rotation, glm::vec3 half) {
    return glm::dot(glm::abs(glm::conjugate(rotation)*glm::vec3(0,1,0)), half);
}

glm::vec3 relativeVelocity(b3BodyId body, b3Pos p, const WaterSurface& surface) {
    return vector(b3Body_GetWorldPointVelocity(body,p)) - glm::vec3(surface.current.x,0,surface.current.y);
}
}

std::optional<float> vehicleCabinLevel(const VehicleConfig& config, const VehiclePose& pose) {
    if (pose.water.fill == 0) return {};
    const auto cab = compartment(config);
    const auto center = pose.chassis.center + pose.chassis.rotation*cab.center;
    return center.y + (2*pose.water.fill-1)*rise(pose.chassis.rotation,cab.halfExtents);
}

VehiclePhysics::WaterContact VehiclePhysics::applyWater(float dt, const WaterWorld* surfaces, float gravity) {
    WaterContact result;
    if (surfaces && !surfaces->empty()) {
        const auto bounds = b3Body_ComputeAABB(body);
        // The dynamic chassis AABB omits the independently suspended tires.
        const glm::vec3 pad(1);
        if (!surfaces->overlaps(vector(bounds.lowerBound)-pad, vector(bounds.upperBound)+pad))
            surfaces = nullptr;
    } else surfaces = nullptr;
    if (!surfaces && !water.stalled && water.fill == 0) {
        intakeSeconds = 0;
        return result;
    }

    const auto transform = b3Body_GetTransform(body);
    const auto q = transform.q;
    const glm::quat rotation(q.s,q.v.x,q.v.y,q.v.z);
    const auto point = [&](glm::vec3 local) { return b3OffsetPos(transform.p, vector(rotation*local)); };
    const auto& tuning = config.water;
    const auto length = config.dimensions.z;
    const auto intake = point(tuning.intake.value_or(glm::vec3(0,.05f,-.36f*length)));
    const bool submerged = surfaces && surfaces->immersion(vector(intake)) > 0;
    const auto previous = water;
    intakeSeconds = submerged ? intakeSeconds + dt : 0;
    if (intakeSeconds >= .6f) water.stalled = true;
    const bool recovering = water.stalled && !submerged && water.fill < .1f && std::abs(throttle) < .01f;
    recoverySeconds = recovering ? recoverySeconds + dt : 0;
    if (recoverySeconds >= 5) water.stalled = false;

    float target = 0, leak = 1;
    if (surfaces) {
        const auto cab = compartment(config);
        const auto center = point(cab.center);
        const float span = 2*rise(rotation,cab.halfExtents);
        // Probe each side at both rows. A crushed door affects leakage only
        // where that side meets water. Higher water reaches the window seals.
        for (unsigned i = 0; i < 4; ++i) {
            const auto offset = cab.halfExtents * glm::vec3(i&1 ? 1 : -1, 0, i&2 ? .65f : -.65f);
            const auto side = point(cab.center + offset);
            const auto surface = surfaces->surface(side.x,side.z);
            if (!surface) continue;
            const float depth = surface->height - float(side.y);
            if (depth < -rise(rotation,{0,cab.halfExtents.y,0})) continue;
            target = std::max(target, .5f + (surface->height-float(center.y))/span);
            const float damageFactor = tuning.damageLeak*damage.level(VehicleDamage::LeftFrontDoor+i);
            const auto sill = point(cab.center + offset + glm::vec3(0,.2f*cab.halfExtents.y,0));
            leak = std::max(leak, 1 + damageFactor + 2*std::clamp(surface->height-float(sill.y),0.f,.5f));
        }
    }
    target = std::min(1.f,target);
    // Ignore small changes in equilibrium from resting suspension jitter.
    if (target == 0 || target == 1 || std::abs(target-water.fill) > .002f)
        water.fill += std::clamp(target-water.fill, -dt/tuning.drainSeconds, dt*leak/tuning.fillSeconds);
    if (water.fill != previous.fill || water.stalled != previous.stalled) ++revision;
    result.changing = water.fill != previous.fill || (submerged && !water.stalled) || recovering;
    if (result.changing) b3Body_SetAwake(body,true);
    if (!surfaces) return result;

    for (std::size_t i = 0; i < collision.tires.size(); ++i) {
        const auto p = b3Body_GetPosition(wheels[i]);
        const auto surface = surfaces->surface(p.x,p.z);
        if (!surface) continue;
        const float wet = std::clamp(.5f + (surface->height-float(p.y))/(2*config.tireRadius),0.f,1.f);
        if (wet == 0) continue;
        const auto relative = relativeVelocity(wheels[i],p,*surface);
        const float speed = glm::length(relative);
        result.grip[i] -= wet*(.5f + .3f*std::min(speed/12,1.f));
        const float area = 2*config.tireRadius*config.tireWidth;
        const float drag = wet*(35 + 350*area*speed);
        // Transmit drag at each hub without destabilising the light wheel bodies.
        const float limit = .04f*config.weightKg*collision.tires[i].share()/dt;
        b3Body_ApplyForce(body,vector(-std::min(limit,drag)*relative),p,false);
    }

    // Ten columns across the chassis. The residual displacement of the solid
    // parts remains after all trapped air has escaped. Forces at each column
    // produce pitch/roll moments and oppose rotation relative to the current.
    const float width = config.bodyWidth.value_or(config.dimensions.x);
    const float bottom = config.chassisHalfHeight ? -*config.chassisHalfHeight : .20f-vehiclePivotHeight;
    const float height = .8f*config.dimensions.y - vehiclePivotHeight - bottom;
    const float span = 2*rise(rotation,{width*.25f,height*.5f,length*.1f});
    const float air = tuning.airVolumeM3 > 0 ? tuning.airVolumeM3 : .00145f*config.weightKg;
    const float displaced = .3f*config.weightKg + 1000*air*(1-water.fill);
    const auto area = glm::vec3(height*length,width*length,width*height)/10.f;
    float support = 0;
    for (int row = -2; row <= 2; ++row) {
        // The two front rows contribute 2*(2+1) bias units. Split the
        // center row equally between the front and rear displacement.
        const float share = .1f - row*(tuning.frontFraction-.5f)/6;
        for (int side : {-1,1}) {
            const auto p = point({side*.33f*width,bottom+height*.5f,row*.2f*length});
            const auto surface = surfaces->surface(p.x,p.z);
            if (!surface) continue;
            const float wet = std::clamp(.5f + (surface->height-float(p.y))/span,0.f,1.f);
            if (wet == 0) continue;
            const auto relative = relativeVelocity(body,p,*surface);
            const float flux = glm::dot(area,glm::abs(glm::conjugate(rotation)*relative));
            const float drag = std::min(wet*(400*flux + .12f*config.weightKg),.025f*config.weightKg/dt);
            const float lift = displaced*wet*share;
            support += lift;
            const auto force = glm::vec3(0,gravity*lift,0) - drag*relative;
            b3Body_ApplyForce(body,vector(force),p,false);
        }
    }
    result.floating = support > .7f*config.weightKg;
    return result;
}
} // namespace viewer
