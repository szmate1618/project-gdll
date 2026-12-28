#include "simulation.hpp"
#include "dive.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace viewer::boid {
namespace {
void stopAtWall(std::int32_t& position, std::int32_t& velocity, std::int32_t& remainder,
                std::int32_t low, std::int32_t high) {
    if (position < low) {
        position = low;
        velocity = std::max(velocity, 0);
        remainder = 0;
    } else if (position > high) {
        position = high;
        velocity = std::min(velocity, 0);
        remainder = 0;
    }
}

Vec3 wander(std::uint32_t seed, std::size_t index, std::uint64_t tick) {
    // Smooth acceleration changes over two seconds, with a separate phase per
    // bird. It depends only on checkpoint fields, never client clocks or RNG.
    const auto identity=hash(seed ^ static_cast<std::uint32_t>(index));
    const auto time=tick+identity%120;
    const auto epoch=time/120;
    const auto sample=[&](std::uint64_t step) {
        const auto s=hash(identity ^ hash(static_cast<std::uint32_t>(step)) ^
                          hash(static_cast<std::uint32_t>(step>>32)));
        return Vec3{static_cast<std::int32_t>(hash(s+1)%4001)-2000,
                    static_cast<std::int32_t>(hash(s+2)%1201)-600,
                    static_cast<std::int32_t>(hash(s+3)%4001)-2000};
    };
    const auto from=sample(epoch), to=sample(epoch+1);
    return from+ratio(to-from,static_cast<std::int64_t>(time%120),120);
}
Vec3 cohesion(Vec3 towardCenter, bool gathering) {
    // A loose envelope, not a spring to an individual formation slot. Its
    // strongest pull remains comparable to the shared route steering.
    const auto radius=gathering?1200:3000;
    const auto distance=integerSqrt(lengthSquared(towardCenter));
    if (distance<=static_cast<std::uint64_t>(radius)) return {};
    return direction(towardCenter,static_cast<std::int32_t>(
        std::min<std::uint64_t>((distance-radius)*(gathering?3:2),7000)));
}
}
void validate(const Control& c) {
    if (static_cast<unsigned>(c.mode)>static_cast<unsigned>(Mode::recovering) ||
        !bounded(c.target,coordinateLimit) || !bounded(c.aim,coordinateLimit) ||
        !bounded(c.exit,coordinateLimit) || !bounded(c.attackDirection,1001) ||
        c.remainingTicks > 36000 ||
        (c.mode==Mode::gathering && c.remainingTicks>warningTicks) ||
        (c.mode==Mode::swooping && c.remainingTicks>diveTicks) ||
        ((c.mode==Mode::gathering || c.mode==Mode::swooping) && !c.player))
        throw std::invalid_argument("Invalid boid control");
}
void validate(const Checkpoint& c) {
    if (c.version!=simulationVersion || c.birds.size()>maxBirds || c.flocks.size()>maxFlocks || c.tick>UINT64_MAX-36000)
        throw std::invalid_argument("Invalid boid checkpoint");
    if (c.minX < -coordinateLimit || c.maxX > coordinateLimit || c.minX >= c.maxX ||
        c.minZ < -coordinateLimit || c.maxZ > coordinateLimit || c.minZ >= c.maxZ)
        throw std::invalid_argument("Invalid bird flight limits");
    std::size_t first=0;
    for (const auto& f:c.flocks) {
        validate(f.control);
        if (f.firstBird!=first || !f.birdCount || f.birdCount>4096 || f.birdCount>c.birds.size()-first ||
            !bounded(f.center,coordinateLimit) || !bounded(f.velocity,100000))
            throw std::invalid_argument("Invalid boid flock range");
        first+=f.birdCount;
    }
    if (first!=c.birds.size()) throw std::invalid_argument("Unassigned boid checkpoint birds");
    for (const auto& b:c.birds)
        if (b.position.x < c.minX || b.position.x > c.maxX || b.position.z < c.minZ || b.position.z > c.maxZ ||
            !bounded(b.position,coordinateLimit) || !bounded(b.velocity,100000) ||
            !bounded(b.positionRemainder,59) || !bounded(b.velocityRemainder,59))
            throw std::invalid_argument("Invalid boid checkpoint bird");
}
Simulation::Simulation(Checkpoint checkpoint) { restore(std::move(checkpoint)); }
void Simulation::restore(Checkpoint checkpoint) {
    validate(checkpoint); state_=std::move(checkpoint);
    accelerations_.resize(state_.birds.size());
    std::size_t largest=0;
    for (const auto& flock:state_.flocks) largest=std::max(largest,std::size_t(flock.birdCount));
    neighbors_.reserve(largest);
}
void Simulation::step(const std::vector<Command>& commands) {
    if (state_.tick>=UINT64_MAX-36000) throw std::overflow_error("Boid clock exhausted");
    for (const auto& command:commands) {
        validate(command.control);
        if (command.tick!=state_.tick+1 || command.flock>=state_.flocks.size())
            throw std::invalid_argument("Boid command has wrong tick or flock");
    }
    for (const auto& command:commands) {
        auto& flock=state_.flocks[command.flock];
        flock.control=command.control;
    }
    for (auto& flock:state_.flocks) {
        auto& c=flock.control;
        if (c.remainingTicks) --c.remainingTicks;
        const std::size_t end=flock.firstBird+flock.birdCount;
        const bool attack=c.mode==Mode::swooping || c.mode==Mode::gathering;
        const Divers divers(state_.seed,flock);
        const bool detached=attack && divers.count<flock.birdCount;
        // Wide sums preserve ordering independence of the flock average.
        std::int64_t px=0,py=0,pz=0,vx=0,vy=0,vz=0;
        for (std::size_t i=flock.firstBird;i<end;++i) {
            if (detached && divers.lane(i-flock.firstBird)<divers.count) continue;
            const auto& b=state_.birds[i];
            px+=b.position.x; py+=b.position.y; pz+=b.position.z;
            vx+=b.velocity.x; vy+=b.velocity.y; vz+=b.velocity.z;
        }
        const auto count=flock.birdCount-(detached?divers.count:0);
        flock.center={narrow(px/count),narrow(py/count),narrow(pz/count)};
        flock.velocity={narrow(vx/count),narrow(vy/count),narrow(vz/count)};
        auto desired=direction(c.target-flock.center,8000,direction(flock.velocity,1000));
        if (attack) {
            // The main flock banks overhead independently of its dive group.
            const auto v=flock.velocity;
            desired=direction({v.x-v.z/3,0,v.z+v.x/3},5200);
            desired.y=std::clamp(c.aim.y+14000-flock.center.y,0,5000);
        } else if (lengthSquared(c.target-flock.center)<9000000) desired={};
        neighbors_.rebuild(state_.birds,flock.firstBird,flock.birdCount,state_.tick);
        for (std::size_t i=flock.firstBird;i<end;++i) {
            if (attack && divers.lane(i-flock.firstBird)<divers.count) continue;
            auto& bird=state_.birds[i];
            const auto toward=flock.center-bird.position;
            const bool returning=c.mode==Mode::recovering && lengthSquared(toward)>8000*8000;
            const auto acceleration=returning ? ratio(direction(toward,16000)-bird.velocity,3,1) :
                ratio(desired-bird.velocity,3,2)+cohesion(toward,attack)+wander(state_.seed,i,state_.tick);
            accelerations_[i]=limited(acceleration+neighbors_.steering(state_.birds,i),18000);
        }
        // Every bird reacts to the same pre-tick positions and velocities.
        for (std::size_t i=flock.firstBird;i<end;++i) {
            auto& bird=state_.birds[i];
            const auto lane = attack ? divers.lane(i-flock.firstBird) : divers.count;
            if (lane < divers.count) {
                flyDive(bird,c,lane);
            } else {
                bird.velocity+=integrate(accelerations_[i],bird.velocityRemainder);
                bird.velocity=limited(bird.velocity,c.mode==Mode::recovering?16500:9600);
                bird.position+=integrate(bird.velocity,bird.positionRemainder);
            }
            stopAtWall(bird.position.x, bird.velocity.x, bird.positionRemainder.x, state_.minX, state_.maxX);
            stopAtWall(bird.position.z, bird.velocity.z, bird.positionRemainder.z, state_.minZ, state_.maxZ);
            if (!bounded(bird.position,coordinateLimit)) throw std::overflow_error("Boid left supported local frame");
        }
    }
    ++state_.tick;
}
std::uint64_t Simulation::checksum() const {
    // Canonical fields, explicit byte order, no struct padding or float bits.
    std::uint64_t result=14695981039346656037ull;
    const auto add=[&](std::uint64_t v) { for (int i=0;i<8;++i) { result^=(v>>(i*8))&255; result*=1099511628211ull; } };
    const auto vec=[&](Vec3 v) { add(static_cast<std::uint32_t>(v.x)); add(static_cast<std::uint32_t>(v.y)); add(static_cast<std::uint32_t>(v.z)); };
    add(state_.version); add(state_.seed); add(state_.tick); add(state_.birds.size()); add(state_.flocks.size());
    add(state_.minX); add(state_.maxX); add(state_.minZ); add(state_.maxZ);
    for (const auto& f:state_.flocks) {
        add(f.firstBird); add(f.birdCount); vec(f.center); vec(f.velocity);
        vec(f.control.target); vec(f.control.aim); vec(f.control.exit); vec(f.control.attackDirection);
        add(static_cast<std::uint8_t>(f.control.mode)); add(f.control.remainingTicks); add(f.control.pass); add(f.control.player);
    }
    for (const auto& b:state_.birds) { vec(b.position); vec(b.velocity); vec(b.positionRemainder); vec(b.velocityRemainder); }
    return result;
}
} // namespace viewer::boid
