#include "bird_flock.hpp"
#include "dive.hpp"
#include "collision_world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
constexpr float birdRadius = .14f;

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
float squared(glm::vec3 value) { return glm::dot(value, value); }
bool validPlayer(const BirdFlockPlayer& player) {
    return player.targetable && finite(player.feet) && std::isfinite(player.radius) &&
        std::isfinite(player.height) && player.radius > 0 && player.height > 0 &&
        (player.collisionBox ? validCollisionBox(*player.collisionBox) : player.height >= 2 * player.radius);
}
// Closest points of two finite line segments (including degenerate segments).
float segmentDistanceSquared(glm::vec3 p, glm::vec3 q, glm::vec3 a, glm::vec3 b) {
    const auto u = q - p, v = b - a, w = p - a;
    const float uu = squared(u), vv = squared(v), uv = glm::dot(u,v);
    const float uw = glm::dot(u,w), vw = glm::dot(v,w);
    float s = 0, t = 0;
    if (uu <= 1e-12f) t = vv > 1e-12f ? std::clamp(vw / vv, 0.f, 1.f) : 0;
    else if (vv <= 1e-12f) s = std::clamp(-uw / uu, 0.f, 1.f);
    else {
        const float denominator = uu * vv - uv * uv;
        if (denominator > 1e-12f) s = std::clamp((uv * vw - uw * vv) / denominator, 0.f, 1.f);
        t = (uv * s + vw) / vv;
        if (t < 0) { t = 0; s = std::clamp(-uw / uu, 0.f, 1.f); }
        else if (t > 1) { t = 1; s = std::clamp((uv - uw) / uu, 0.f, 1.f); }
    }
    return squared(w + u * s - v * t);
}
}

bool birdHitsPlayer(glm::vec3 from, glm::vec3 to, const BirdFlockPlayer& player, float radius) {
    if (!finite(from) || !finite(to) || !validPlayer(player) || !std::isfinite(radius) || radius < 0) return false;
    if (player.collisionBox) {
        if (radius > 0)
            return collisionBoxCapsuleContact(*player.collisionBox, from, to,
                std::nextafter(radius, std::numeric_limits<float>::infinity())).has_value();
        // The public query also permits a point-sized bird. Use the closed
        // segment/box slabs to retain tangency without a zero-radius capsule.
        const auto& box = *player.collisionBox;
        const auto inverse = glm::conjugate(box.rotation);
        const auto origin = inverse * (from - box.center), delta = inverse * (to - from);
        float low = 0, high = 1;
        for (int axis = 0; axis < 3; ++axis) {
            if (delta[axis] == 0) {
                if (std::abs(origin[axis]) > box.halfExtents[axis]) return false;
                continue;
            }
            float first = (-box.halfExtents[axis] - origin[axis]) / delta[axis];
            float last = (box.halfExtents[axis] - origin[axis]) / delta[axis];
            if (first > last) std::swap(first, last);
            low = std::max(low, first); high = std::min(high, last);
            if (low > high) return false;
        }
        return true;
    }
    const auto a = player.feet + glm::vec3(0, player.radius, 0);
    const auto b = player.feet + glm::vec3(0, player.height - player.radius, 0);
    const float combined = player.radius + radius;
    return segmentDistanceSquared(from, to, a, b) <= combined * combined;
}

std::uint32_t BirdFlocks::randomInteger() {
    random_ ^= random_ << 13; random_ ^= random_ >> 17; random_ ^= random_ << 5;
    return random_;
}
boid::Vec3 BirdFlocks::randomOffset(std::int32_t radius, std::int32_t height) {
    const auto x=static_cast<std::int32_t>(randomInteger()%std::uint32_t(radius*2+1))-radius;
    const auto y=static_cast<std::int32_t>(randomInteger()%std::uint32_t(height*2+1))-height;
    const auto z=static_cast<std::int32_t>(randomInteger()%std::uint32_t(radius*2+1))-radius;
    const auto horizontal=boid::limited({x,0,z},radius);
    return {horizontal.x,y,horizontal.z};
}
namespace {
boid::Vec3 clamp(boid::Vec3 p, boid::Vec3 minimum, boid::Vec3 maximum, std::int32_t margin) {
    return {std::clamp(p.x,minimum.x+margin,maximum.x-margin),
            std::clamp(p.y,minimum.y+margin,maximum.y-margin),
            std::clamp(p.z,minimum.z+margin,maximum.z-margin)};
}
bool same(const boid::Control& a, const boid::Control& b) {
    return a.target==b.target && a.aim==b.aim && a.exit==b.exit && a.attackDirection==b.attackDirection &&
        a.mode==b.mode && a.remainingTicks==b.remainingTicks && a.pass==b.pass && a.player==b.player;
}
}
bool BirdFlocks::waypoint(boid::Vec3 point, std::int32_t radius) {
    ++stats_.waypointChecks;
    if (point.x<minimum_.x+radius || point.x>maximum_.x-radius ||
        point.y<minimum_.y+radius || point.y>maximum_.y-radius ||
        point.z<minimum_.z+radius || point.z>maximum_.z-radius) return false;
    return space_.clearPoint(boid::toMeters(point),float(radius)/boid::unitsPerMeter);
}
bool BirdFlocks::corridor(boid::Vec3 from, boid::Vec3 to, std::int32_t radius) {
    ++stats_.segmentChecks;
    return space_.clearSegment(boid::toMeters(from),boid::toMeters(to),float(radius)/boid::unitsPerMeter);
}
BirdFlocks::BirdFlocks(const CollisionWorld& world, const TreeLayer* trees,
                       glm::vec3 boundsMin, glm::vec3 boundsMax, glm::vec3 preferredCenter,
                       BirdFlockSettings settings)
    : space_(world,trees), random_(settings.seed?settings.seed:0x62697264u) {
    if (!finite(boundsMin) || !finite(boundsMax) || !finite(preferredCenter) ||
        glm::any(glm::lessThan(boundsMax,boundsMin)))
        throw std::invalid_argument("Bird flock bounds must be finite ordered world metres");
    if (settings.flockCount>boid::maxFlocks || settings.birdsPerFlock>4096 ||
        (settings.flockCount && settings.birdsPerFlock>boid::maxBirds/settings.flockCount))
        throw std::invalid_argument("Bird flocks are limited to 64 flocks and 65536 birds");
    if (!settings.flockCount || !settings.birdsPerFlock) return;
    if (const auto* limits = world.mapLimits()) {
        // The integer replay uses world axes. Inscribe its flight rectangle
        // in a rotated imported floor. Generated levels use the full extent.
        const auto center = limits->basis * ((limits->minimum + limits->maximum) * .5f);
        const auto half = (limits->maximum - limits->minimum) * .5f;
        const auto projected = glm::abs(limits->basis[0])*half.x + glm::abs(limits->basis[1])*half.y;
        const auto safe = half * std::min(half.x/projected.x, half.y/projected.y);
        boundsMin.x = center.x - safe.x; boundsMin.z = center.y - safe.y;
        boundsMax.x = center.x + safe.x; boundsMax.z = center.y + safe.y;
    }
    minimum_=boid::fromMeters(boundsMin); maximum_=boid::fromMeters(boundsMax+glm::vec3(0,45,0));
    const auto extent=maximum_-minimum_;
    if (extent.x<=14000 || extent.y<=14000 || extent.z<=14000) return;
    preferred_=clamp(boid::fromMeters(preferredCenter),minimum_,maximum_,0);
    boid::Checkpoint initial; initial.seed=random_;
    constexpr auto radius = static_cast<std::int32_t>(birdRadius * boid::unitsPerMeter);
    initial.minX = minimum_.x + radius; initial.maxX = maximum_.x - radius;
    initial.minZ = minimum_.z + radius; initial.maxZ = maximum_.z - radius;
    initial.birds.reserve(settings.flockCount*settings.birdsPerFlock);
    for (std::size_t index=0;index<settings.flockCount;++index) {
        boid::Vec3 center{}; bool found=false;
        for (int attempt=0;attempt<32;++attempt) {
            center=preferred_+randomOffset(35000+18000*static_cast<std::int32_t>(index),10000);
            center.y+=18000+static_cast<std::int32_t>(randomInteger()%8001);
            center=clamp(center,minimum_,maximum_,7000);
            if (waypoint(center,7000)) { found=true; break; }
        }
        if (!found) { center.y=maximum_.y-8000; found=waypoint(center,7000); }
        if (!found) continue;
        boid::Flock flock;
        flock.firstBird=static_cast<std::uint32_t>(initial.birds.size());
        flock.birdCount=static_cast<std::uint32_t>(settings.birdsPerFlock);
        flock.center=flock.control.target=center;
        flock.velocity=boid::direction(randomOffset(1000,150),8000);
        initial.flocks.push_back(flock);
        FlockData data; data.nextAttack=90+index*36; flockData_.push_back(data);
        for (std::size_t i=0;i<settings.birdsPerFlock;++i) {
            boid::Bird bird; bird.position=center+boid::birdOffset(initial.seed,static_cast<std::uint32_t>(initial.birds.size()));
            bird.velocity=flock.velocity; initial.birds.push_back(bird);
        }
    }
    simulation_.restore(initial);
    for (std::size_t i=0;i<initial.flocks.size();++i) chooseWander(i,initial.flocks[i].control);
    simulation_.restore(std::move(initial));
    plans_.resize(flockData_.size()); commands_.reserve(flockData_.size());
    refreshPresentation(); stats_={};
}
bool BirdFlocks::chooseWander(std::size_t index, boid::Control& control) {
    const auto& flock=simulation_.state().flocks[index];
    auto& data=flockData_[index]; const auto tick=simulation_.state().tick+1;
    for (int attempt=0;attempt<4;++attempt) {
        auto point=clamp(flock.center+randomOffset(65000,14000),minimum_,maximum_,7000);
        point.y=std::max(point.y,minimum_.y+12000);
        if (boid::lengthSquared(point-flock.center)<100000000) continue;
        if (waypoint(point,7000) && corridor(flock.center,point,7000)) {
            control.target=point; data.routeActive=true;
            data.nextWaypoint=tick+360+randomInteger()%241; return true;
        }
    }
    control.target=flock.center; data.routeActive=false; data.nextWaypoint=tick+60; return false;
}
void BirdFlocks::recover(std::size_t index, boid::Control& control) {
    const auto& state=simulation_.state();
    control.mode=BirdFlockMode::recovering;
    // Keep the reservation through recovery, even when another flock is nearby.
    control.remainingTicks=1200+randomInteger()%601;
    control.target=state.flocks[index].center;
    auto& data=flockData_[index];
    data.routeActive=false; data.nextWaypoint=state.tick+121;
}

bool BirdFlocks::planDive(boid::Control& control, const BirdFlockPlayer& player) {
    // Lock just once after the warning. Aim relative to the ground even when
    // the player has already started dropping, never at the lowered head.
    const auto aim=boid::fromMeters(player.feet)+boid::Vec3{0,boid::laneHeight,0};
    const auto toward=aim-control.target;
    const auto run=boid::lengthSquared({toward.x,0,toward.z});
    if (run<7000ull*7000 || run>34000ull*34000 || toward.y > -3000 || toward.y < -25000) return false;
    const auto horizontal=boid::direction({toward.x,0,toward.z},1000);
    const auto exit=aim+boid::ratio(horizontal,18,1)+boid::Vec3{0,13000,0};
    const auto approach=aim-boid::ratio(horizontal,3,1), departure=aim+boid::ratio(horizontal,3,1);
    if (!waypoint(aim,600) || !waypoint(exit,1000) ||
        !corridor(control.target,approach,600) || !corridor(approach,departure,600) ||
        !corridor(departure,exit,600)) return false;
    control.aim=aim; control.exit=exit; control.attackDirection=horizontal;
    return true;
}

void BirdFlocks::detectPlayer(const BirdFlockPlayer& player, std::uint32_t id) {
    if (birds_.empty() || !validPlayer(player) || player.height<=.451f) return;
    for (const auto& plan:plans_) if (plan.player==id) return;
    const auto chosen=static_cast<std::size_t>(randomInteger())%birds_.size();
    std::size_t index=0;
    const auto& state=simulation_.state();
    while (index+1<state.flocks.size() && chosen>=state.flocks[index].firstBird+state.flocks[index].birdCount) ++index;
    auto control=plans_[index]; auto& data=flockData_[index];
    if (control.mode!=BirdFlockMode::wandering || state.tick+1<data.nextAttack) return;
    const auto aim=boid::fromMeters(player.feet)+boid::Vec3{0,boid::laneHeight,0};
    const auto distance=boid::lengthSquared(aim-state.birds[chosen].position);
    if (distance>85000ull*85000 || distance<3000ull*3000) return;
    ++stats_.sightChecks;
    if (!space_.lineOfSight(birds_[chosen].position,boid::toMeters(aim))) return;
    const auto center=state.flocks[index].center;
    const auto toward=aim-center;
    const auto horizontal=boid::direction({toward.x,0,toward.z},1000);
    // Gather at a common launch height so a close flock cannot shorten the dodge window.
    control.target=aim-boid::ratio(horizontal,20,1)+boid::Vec3{0,14000,0};
    if (boid::lengthSquared(control.target-center)>43000ull*43000 ||
        !waypoint(control.target,2000) || !corridor(center,control.target,1500) || !planDive(control,player)) {
        data.nextAttack=state.tick+61; return;
    }
    control.player=id; ++control.pass; control.mode=BirdFlockMode::gathering;
    control.remainingTicks=boid::warningTicks;
    data.hitMask=data.hits=0;
    plans_[index]=control;
}

void BirdFlocks::contacts(std::size_t index, const BirdFlockPlayer& player, BirdContacts& hits) {
    const auto& state=simulation_.state();
    const auto& flock=state.flocks[index];
    const auto& control=flock.control;
    auto& data=flockData_[index];
    if (!validPlayer(player) || data.hits>=boid::maxContacts) return;
    const boid::Divers divers(state.seed,flock);
    const int time=boid::elapsedDiveTicks(control);
    for (unsigned lane=0;lane<divers.count && data.hits<boid::maxContacts;++lane) {
        if ((data.hitMask & (1u<<lane)) || std::abs(time-boid::crossingTick(lane))>boid::levelTicks) continue;
        const auto i=flock.firstBird+divers.index(lane);
        auto from=birds_[i].position, to=boid::toMeters(state.birds[i].position);
        ++stats_.contactChecks;
        if (!birdHitsPlayer(from,to,player,birdRadius)) continue;
        const auto torso=player.feet+glm::vec3(0,player.height*.5f,0);
        // Shelter or an obstruction that arrived after commitment can still block a hit.
        const auto entry=control.aim+boid::laneOffset(control.attackDirection,lane)
            -boid::ratio(control.attackDirection,3,1);
        if (!space_.clearPoint(torso,.01f) || !space_.lineOfSight(boid::toMeters(entry),to) ||
            !space_.lineOfSight(from,torso)) continue;
        // Only confirmed impacts need the first overlap for wound placement.
        for (int step=0;step<10;++step) {
            const auto mid=(from+to)*.5f;
            if (birdHitsPlayer(from,mid,player,birdRadius)) to=mid;
            else from=mid;
        }
        data.hitMask|=1u<<lane; ++data.hits; ++stats_.hits;
        hits.push_back({to,boid::passId(flock)});
    }
}
void BirdFlocks::refreshPresentation() {
    const auto& state=simulation_.state(); boid::present(state,birds_);
    flocks_.resize(state.flocks.size());
    for (std::size_t i=0;i<flocks_.size();++i) {
        const auto& f=state.flocks[i];
        flocks_[i]={f.firstBird,f.birdCount,boid::toMeters(f.center),boid::toMeters(f.velocity),
            boid::toMeters(f.control.target),f.control.mode,float(f.control.remainingTicks)/boid::ticksPerSecond};
    }
}
std::vector<BirdContacts> BirdFlocks::step(const std::vector<BirdFlockPlayer>& players) {
    stats_={}; commands_.clear(); std::vector<BirdContacts> hits(players.size());
    if (birds_.empty()) { simulation_.step(); return hits; }
    const auto& state=simulation_.state(); const auto tick=state.tick+1;
    for (std::size_t i=0;i<plans_.size();++i) plans_[i]=state.flocks[i].control;
    const auto id=[&](std::size_t p) { return players[p].id ? players[p].id : static_cast<std::uint32_t>(p+1); };
    const auto findPlayer=[&](std::uint32_t target) {
        std::size_t p=0;
        while (p<players.size() && id(p)!=target) ++p;
        return p;
    };
    if (!players.empty()) {
        const auto p=state.tick%players.size();
        detectPlayer(players[p],id(p));
    }
    for (std::size_t i=0;i<plans_.size();++i) {
        auto& control=plans_[i]; auto& data=flockData_[i];
        if (control.mode!=BirdFlockMode::wandering && control.remainingTicks==0) {
            if (control.mode==BirdFlockMode::gathering) {
                const auto p=findPlayer(control.player);
                if (p<players.size() && validPlayer(players[p]) && planDive(control,players[p])) {
                    control.mode=BirdFlockMode::swooping;
                    control.remainingTicks=boid::diveTicks;
                } else recover(i,control);
            } else if (control.mode==BirdFlockMode::swooping) recover(i,control);
            else { control.mode=BirdFlockMode::wandering; control.player=0; data.nextWaypoint=tick; }
        }
        if ((control.mode==BirdFlockMode::wandering || control.mode==BirdFlockMode::recovering) &&
            (tick>=data.nextWaypoint || (data.routeActive && boid::lengthSquared(control.target-state.flocks[i].center)<16000000)))
            chooseWander(i,control);
        if (!same(control,state.flocks[i].control)) commands_.push_back({tick,static_cast<std::uint32_t>(i),control});
    }
    simulation_.step(commands_);
    const auto& after=simulation_.state();
    for (std::size_t f=0;f<after.flocks.size();++f) {
        const auto& control=after.flocks[f].control;
        if (control.mode!=BirdFlockMode::swooping) continue;
        const auto time=boid::elapsedDiveTicks(control);
        if (time<boid::firstCrossing-boid::levelTicks ||
            time>boid::firstCrossing+(boid::maxDivers-1)*boid::spacingTicks+boid::levelTicks) continue;
        const auto p=findPlayer(control.player);
        if (p<players.size()) contacts(f,players[p],hits[p]);
    }
    refreshPresentation(); return hits;
}
BirdContacts BirdFlocks::update(float dt, const BirdFlockPlayer& player) {
    stats_={};
    if (!std::isfinite(dt) || dt<=0 || birds_.empty()) return {};
    pendingSeconds_+=std::min(double(dt),.1);
    BirdContacts hits;
    BirdFlockStats total;
    while (pendingSeconds_>=1./boid::ticksPerSecond) {
        const auto contacts = step({player});
        hits.insert(hits.end(), contacts.front().begin(), contacts.front().end());
        pendingSeconds_-=1./boid::ticksPerSecond;
        total.sightChecks+=stats_.sightChecks; total.waypointChecks+=stats_.waypointChecks;
        total.segmentChecks+=stats_.segmentChecks; total.hits+=stats_.hits; total.contactChecks+=stats_.contactChecks;
    }
    stats_=total; return hits;
}
} // namespace viewer
