#include "doorway_guidance.hpp"

#include "collision_world.hpp"
#include "character_step.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace viewer {
namespace {
constexpr float queryRange = 4.f;
// Generated landings extend 1.2 m forwards, with a 2 m ramp on either
// side of a 1.5 m platform. Keep the approach clear of the front skirt.
constexpr float rampOutside=1.95f, rampCenter=.65f, rampEnd=2.95f;
bool clearOpening(const CollisionWorld& world,glm::vec3 center,glm::vec3 outward,float bottom) {
    for (float height : {.35f,1.45f}) {
        center.y=bottom+height;
        if (world.staticSurface(center-outward*.32f,center+outward*.32f)) return false;
    }
    return true;
}
constexpr float clearedDistance = .8f, stallSeconds = 2.f;
constexpr double stalledPushSeconds = 8.; // Give the group several swings to move a barricade.
constexpr std::size_t participantLimit = 64;

float horizontalSquared(glm::vec3 offset) { return offset.x * offset.x + offset.z * offset.z; }
bool finite(glm::vec3 point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}
float entryDistance(glm::vec3 feet, const DoorwayAperture& door, float side) {
    return glm::dot(feet - door.center, door.outward) * side;
}
float progress(glm::vec3 feet, const DoorwayAperture& door, float side) {
    return entryDistance(feet, door, side) + std::abs(glm::dot(feet - door.center, door.right));
}
}

DoorwayApproach streetDoorwayApproach(const CollisionWorld& world,glm::vec3 center,
                                      glm::vec3 outward,float bottom, std::vector<glm::vec3>* waypoints) {
    if (waypoints) waypoints->clear();
    if (!clearOpening(world,center,outward,bottom)) return DoorwayApproach::blocked;
    const auto right=glm::cross(glm::vec3(0,1,0),outward);
    const auto ground=[&](float out,float along) {
        const auto p=center+outward*out+right*along;
        return world.walkingGroundAt(p.x,p.z,bottom-2.f,bottom+.3f);
    };
    const CharacterStepConfig step;
    const auto add = [&](float out, float along, float height) {
        if (!waypoints) return;
        auto p = center + outward * out + right * along;
        p.y = height + .004f;
        waypoints->push_back(p);
    };
    auto front=ground(rampOutside,0);
    const auto landing=ground(rampCenter,0);
    if (!front || !landing) return DoorwayApproach::blocked;
    // Some authored entrances slope down from the sill itself. Check each
    // step along the normal so a sheer platform edge cannot count as a ramp.
    float previousHeight = bottom;
    bool direct = true;
    for (int i = 0; i <= 10; ++i) {
        const auto hit = ground(rampOutside * float(i) / 10, 0);
        if (!hit || hit->normal.y < step.minNormalY || std::abs(hit->height - previousHeight) > step.maxRise + step.skin) {
            direct = false;
            break;
        }
        previousHeight = hit->height;
    }
    // A long front ramp must be approached from its foot. Aiming halfway
    // up from the side can strand the walker on terrain below the ramp.
    float end = rampOutside;
    while (direct && !front->terrain && front->normal.y < .99f) {
        end += .2f;
        if (end > 10.f) return DoorwayApproach::blocked;
        const auto p = center + outward * end;
        const auto next = world.walkingGroundAt(p.x, p.z, previousHeight - 1.f, previousHeight + 1.f);
        if (!next || next->normal.y < step.minNormalY || std::abs(next->height - previousHeight) > step.maxRise + step.skin)
            return DoorwayApproach::blocked;
        previousHeight = next->height;
        front = next;
    }
    if (direct) {
        add(rampCenter, 0, landing->height);
        add(end, 0, front->height);
        return DoorwayApproach::direct;
    }
    if (std::abs(landing->height-bottom)>step.maxRise+step.skin) return DoorwayApproach::blocked;
    // A guarded balcony also has a flat landing. Only accept a continuous,
    // supported way up from street level. Never infer a ramp from rise alone.
    for (float side : {1.f,-1.f}) {
        auto previous=ground(rampOutside,side*rampEnd);
        if (!previous) continue;
        const float base = previous->height;
        float turn = base;
        bool clear=true;
        for (int i=1;i<=21;++i) {
            const float out=i<=6 ? glm::mix(rampOutside,rampCenter,float(i)/6) : rampCenter;
            const float along=side*rampEnd*(i<=6 ? 1.f : float(21-i)/15);
            const auto hit=ground(out,along);
            if (!hit || hit->normal.y<step.minNormalY || std::abs(hit->height-previous->height)>step.maxRise+step.skin) {
                clear=false; break;
            }
            previous=hit;
            if (i == 6) turn = hit->height;
        }
        if (clear) {
            add(rampCenter, 0, landing->height);
            add(rampCenter, side*rampEnd, turn);
            add(rampOutside, side*rampEnd, base);
            return side>0 ? DoorwayApproach::rightRamp : DoorwayApproach::leftRamp;
        }
    }
    return DoorwayApproach::blocked;
}

std::size_t DoorwayGuidance::Hash::operator()(const Key& key) const {
    const auto a = std::hash<std::uint64_t>{}(key.source), b = std::hash<std::size_t>{}(key.door);
    return a ^ (b + 0x9e3779b9u + (a << 6) + (a >> 2));
}

void DoorwayGuidance::reset() {
    requests_.clear(); passages_.clear(); step_ = 0; seconds_ = 0;
}

void DoorwayGuidance::erase(std::size_t id) {
    const auto found = requests_.find(id);
    if (found == requests_.end()) return;
    auto passage = passages_.find(found->second.key);
    if (passage != passages_.end()) {
        auto& members = passage->second.members;
        members[found->second.slot] = members.back();
        requests_.at(members.back()).slot = found->second.slot;
        members.pop_back();
        if (passage->second.owner == id) passage->second.owner.reset();
        if (members.empty()) passages_.erase(passage);
    }
    requests_.erase(found);
}

void DoorwayGuidance::beginStep(float seconds) {
    ++step_;
    if (std::isfinite(seconds) && seconds > 0) seconds_ += seconds;
    for (auto it = requests_.begin(); it != requests_.end();) {
        const auto id = it->first;
        const bool stale = it->second.step + 1 < step_;
        ++it;
        if (stale) erase(id);
    }
}

void DoorwayGuidance::reserve(Passage& passage, std::size_t owner) {
    passage.owner = owner;
    passage.committed = false;
    const auto& request = requests_.at(owner);
    passage.bestProgress = progress(request.feet, passage.opening, request.entrySide);
    passage.progressSeconds = seconds_;
}

std::optional<glm::vec3> DoorwayGuidance::destination(
        std::size_t id, glm::vec3 feet, glm::vec3 target, const CollisionWorld& world) {
    if (!finite(feet) || !finite(target)) { erase(id); return std::nullopt; }
    const auto doors = world.nearbyDoorways(feet, queryRange);
    std::optional<DoorwayAperture> selected;
    auto approach=DoorwayApproach::direct;
    float side = 0, best = std::numeric_limits<float>::max();
    const auto previous = requests_.find(id);
    for (auto door : doors) {
        if (door.width < bodyRadius_ * 2 + .12f ||
            feet.y < door.bottom - 1.2f || feet.y + bodyHeight_ > door.top + .02f) continue;
        const float from = glm::dot(feet - door.center, door.outward);
        const float to = glm::dot(target - door.center, door.outward);
        const Key key{door.source, door.door};
        const bool retained = previous != requests_.end() && previous->second.key == key;
        if (canPushDoors_ && door.releasedAngle) {
            // Track partly open panels before asking the crowd to yield.
            // A loose panel that closes needs everyone pushing again.
            if (*door.releasedAngle < glm::radians(15.f)) continue;
            door.open = *door.releasedAngle >= glm::radians(40.f);
        } else if (!door.open && !retained && passages_.find(key) == passages_.end()) continue;
        const float approachSide = retained ? previous->second.entrySide : (from >= 0 ? 1.f : -1.f);
        if (to * approachSide >= -.05f || from * approachSide < -clearedDistance) continue;
        const float across = std::abs(glm::dot(feet - door.center, door.right));
        // This is a local funnel for a nearby aperture along the intended
        // approach, not a search for entrances around the rest of a building.
        const float fraction = std::abs(from - to) > 1e-5f ? from / (from - to) : 0;
        const auto crossing = feet + (target - feet) * fraction;
        const bool onRamp=retained && previous->second.approach!=DoorwayApproach::direct;
        if (!onRamp && (std::abs(glm::dot(crossing - door.center, door.right)) > door.width * .5f + 1.f ||
            across > door.width * .5f + 1.5f)) continue;
        const float score = horizontalSquared(feet - door.center);
        if (score>queryRange*queryRange) continue;
        auto access=DoorwayApproach::direct;
        if (onRamp) access=previous->second.approach;
        else if (feet.y<door.bottom-.3f) {
            if (approachSide<0) continue;
            access=streetDoorwayApproach(world,door.center,door.outward,door.bottom);
            if (access==DoorwayApproach::blocked) continue;
        } else if (!retained && !clearOpening(world,door.center,door.outward,door.bottom)) continue;
        if (retained || score < best || (score == best && selected &&
                std::make_pair(door.source, door.door) < std::make_pair(selected->source, selected->door))) {
            selected = door; side = approachSide; best = score; approach=access;
            if (retained) break;
        }
    }
    if (!selected) { erase(id); return std::nullopt; }
    const Key key{selected->source, selected->door};
    if (previous != requests_.end() && !(previous->second.key == key)) erase(id);
    auto [passageIt, inserted] = passages_.try_emplace(key);
    auto& passage = passageIt->second;
    if (inserted) {
        passage.opening = *selected;
        passage.progressSeconds = seconds_;
    }
    // Streamed slots can acquire new geometry without changing the door ID.
    if (passage.opening.center != selected->center || passage.opening.outward != selected->outward ||
        passage.opening.width != selected->width) {
        const auto members = passage.members;
        for (const auto member : members) erase(member);
        return std::nullopt;
    }
    auto requestIt = requests_.find(id);
    if (requestIt == requests_.end()) {
        if (passage.members.size() == participantLimit) return std::nullopt;
        const float across = glm::dot(feet - selected->center, selected->right);
        const float yieldSide = std::abs(across) > .05f ? (across > 0 ? 1.f : -1.f) : (id % 2 ? 1.f : -1.f);
        requestIt = requests_.emplace(id, Request{key, feet, side, yieldSide, step_, 0, passage.members.size(), approach}).first;
        passage.members.push_back(id);
    }
    auto& request = requestIt->second;
    request.feet = feet; request.step = step_; request.approach=approach;
    if (canPushDoors_ && selected->releasedAngle) {
        // Until the first reservation, measure progress by panel angle.
        // Preserve pressure while the box moves. If the front rank wedges,
        // make space for one attacker to get within reach. Small rebounds
        // must not send the whole queue back to waiting outside.
        if (!selected->open && !passage.opening.open) {
            if (*selected->releasedAngle > passage.opening.releasedAngle.value_or(0.f) + glm::radians(2.f)) {
                passage.opening.releasedAngle = selected->releasedAngle;
                passage.progressSeconds = seconds_;
            }
            if (seconds_ - passage.progressSeconds < stalledPushSeconds) return std::nullopt;
        }
        passage.opening.open = selected->open = true;
    }
    if (!selected->open) passage.owner.reset();

    const bool ramp=request.approach!=DoorwayApproach::direct;
    const auto rampTarget=[&] {
        const float across=request.approach==DoorwayApproach::rightRamp ? rampEnd : -rampEnd;
        return selected->center+selected->right*(request.rampPoint<2 ? across : 0.f)+
            selected->outward*(request.rampPoint==0 ? rampOutside : rampCenter);
    };
    if (passage.owner == id) {
        const float current = ramp && request.rampPoint<3 ?
            std::sqrt(horizontalSquared(feet-rampTarget())) : progress(feet, *selected, side);
        if (current < passage.bestProgress - .02f) {
            passage.bestProgress = current;
            passage.progressSeconds = seconds_;
        } else if (seconds_ - passage.progressSeconds >= stallSeconds) {
            request.yieldUntil = seconds_ + 1.;
            request.rampPoint=0;
            passage.owner.reset();
        }
    }
    std::optional<std::size_t> nearest;
    float nearestScore = std::numeric_limits<float>::max();
    for (const auto member : passage.members) {
        const auto& candidate = requests_.at(member);
        if (candidate.yieldUntil > seconds_) continue;
        const float score = horizontalSquared(candidate.feet - selected->center);
        if (score < nearestScore || (score == nearestScore && (!nearest || member < *nearest))) {
            nearest = member; nearestScore = score;
        }
    }
    if (selected->open && nearest && (!passage.owner || (!passage.committed && nearestScore + .01f <
            horizontalSquared(requests_.at(*passage.owner).feet - selected->center)))) reserve(passage, *nearest);

    // Center outside the entire panel sweep before entering. This works for
    // both swing directions and avoids cutting diagonally across the free edge.
    const float approachDistance = std::max(1.f, selected->width + bodyRadius_ + .2f);
    const float exitDistance = approachDistance;
    glm::vec3 destination;
    if (passage.owner == id) {
        if (ramp) {
            passage.committed=true;
            while (request.rampPoint<3) {
                auto p=rampTarget();
                if (horizontalSquared(feet-p)>.01f) { p.y=feet.y; return p; }
                ++request.rampPoint;
                passage.bestProgress=std::numeric_limits<float>::max();
                passage.progressSeconds=seconds_;
            }
        }
        const float along = entryDistance(feet, *selected, side);
        const float across = std::abs(glm::dot(feet - selected->center, selected->right));
        const float laneHalfWidth = std::max(.02f, selected->width * .5f - bodyRadius_ - .06f);
        const bool aligned = across <= laneHalfWidth && along <= approachDistance + .05f;
        if (aligned) passage.committed = true;
        // In a packed queue the leader cannot retreat to the far approach
        // point. Align laterally at the current depth, leaving room to swing.
        const bool pushing = canPushDoors_ && selected->releasedAngle && along >= 0;
        const float alignDistance = pushing ? std::clamp(along, .85f, approachDistance) : approachDistance;
        destination = selected->center + selected->outward * side * (passage.committed ? -exitDistance : alignDistance);
        if (passage.committed && std::abs(glm::dot(target - selected->center, selected->right)) <= laneHalfWidth &&
            -glm::dot(target - selected->center, selected->outward) * side < exitDistance)
            destination = target; // A close remembered goal must not be overshot by the exit hint.
    } else {
        // Yield away from the center line, including backing out if already
        // beside the winner at the threshold. Bodies never overlap or teleport.
        std::size_t rank = 0;
        const float score = horizontalSquared(feet - selected->center);
        for (const auto member : passage.members) {
            if (passage.owner == member || member == id) continue;
            const auto& other = requests_.at(member);
            if (other.entrySide != side) continue;
            const float otherScore = horizontalSquared(other.feet - selected->center);
            if (otherScore < score || (otherScore == score && member < id)) ++rank;
        }
        const float back = std::min(3.5f, approachDistance + .7f + float(rank) * .7f);
        const float lateral = selected->width * .5f + bodyRadius_ + .15f;
        if (ramp) request.yieldSide=request.approach==DoorwayApproach::rightRamp ? -1.f : 1.f;
        destination = selected->center + selected->outward * side * back + selected->right * request.yieldSide * lateral;
    }
    destination.y = feet.y;
    return destination;
}

} // namespace viewer
