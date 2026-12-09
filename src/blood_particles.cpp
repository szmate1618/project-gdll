#include "blood_particles.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
float BloodParticles::random() {
    seed_ = seed_*1664525u+1013904223u;
    return float(seed_>>8)*(1.0f/16777216);
}
void BloodParticles::spawn(glm::vec3 point, glm::vec3 direction, double seconds, const BloodFloor& floor, bool drip) {
    for (std::size_t n=0; n<particleCapacity; ++n) {
        auto& p = particles_[particleSlot_];
        particleSlot_ = (particleSlot_+1)%particleCapacity;
        if (p.lifetime>0) continue; // Saturation drops new droplets, never allocates.
        const glm::vec3 scatter(random()-.5f,random()-.5f,random()-.5f);
        p = {point,direction*(1.5f+2*random())+scatter*2.5f+glm::vec3(0,.7f,0),
             seconds,1.5f,-1,.025f+.02f*random(),random()*6.2831853f,floor};
        if (drip) {
            p.velocity = direction * .55f + scatter * .17f;
            p.size *= .72f;
        }
        if (floor.valid) {
            const float separation = glm::dot(point-floor.point,floor.normal);
            const float height = std::max(.002f,separation);
            p.start += floor.normal*(height-separation);
            const float speed = glm::dot(p.velocity,floor.normal);
            const float acceleration = gravity*floor.normal.y;
            p.landing = (speed+std::sqrt(speed*speed+2*acceleration*height))/acceleration;
            p.lifetime = std::min(p.lifetime,p.landing);
        }
        return;
    }
}
void BloodParticles::hit(glm::vec3 point, glm::vec3 direction, double seconds, const BloodFloor& floor,
                         const BloodAttachment& attachment) {
    if (!std::isfinite(seconds) || !std::isfinite(glm::length(point)) || !std::isfinite(glm::length(direction))) return;
    direction = glm::length(direction)>.001f ? glm::normalize(direction) : glm::vec3(0,1,0);
    // Only upward-facing, finite static planes can receive stains.
    auto surface = floor;
    surface.valid = floor.valid && std::isfinite(glm::length(floor.point)) &&
                    std::isfinite(glm::length(floor.normal)) && floor.normal.y>.3f;
    if (surface.valid) surface.normal = glm::normalize(surface.normal);
    update(seconds);
    for (int i=0; i<10; ++i) spawn(point,direction,seconds,surface);
    if (attachment.bone<0) return;
    for (auto& emitter : emitters_) if (emitter.end<=seconds) {
        emitter = {attachment,point,direction,surface,seconds+1.0/60,seconds+1};
        break;
    }
}
void BloodParticles::moveEmitter(std::size_t slot, glm::vec3 point, glm::vec3 direction) {
    auto& emitter = emitters_.at(slot);
    emitter.attachmentResolved = true;
    emitter.point = point;
    emitter.direction = glm::length(direction)>.001f ? glm::normalize(direction) : glm::vec3(0,1,0);
}
void BloodParticles::addMark(const BloodMark& mark) {
    marks_[markSlot_++ % markCapacity] = mark;
}

void BloodParticles::splatter(glm::vec3 point, glm::vec3 normal, double seconds) {
    if (!std::isfinite(seconds) || !std::isfinite(glm::length(point)) ||
        !std::isfinite(glm::length(normal)) || glm::length(normal) < .001f) return;
    normal = glm::normalize(normal);
    if (std::abs(normal.y) > .45f) return;
    // Keep the drips upright with only a small rotation around the wall normal.
    const float size = .32f + .27f * random();
    addMark({point + normal * .005f, normal, seconds, size, size * 1.18f,
             (random() - .5f) * .32f, BloodMarkKind::splatter});
}

void BloodParticles::trail(BloodTrail& track, glm::vec3 point, const BloodFloor& floor,
                           double seconds, bool limb) {
    if (!floor.valid || floor.normal.y < .45f) { track = {}; return; }
    const float height = glm::dot(point - floor.point, floor.normal);
    if (height > .06f && seconds >= track.nextDrip) {
        // Sparse downward drops, independent of the short initial spray.
        spawn(point, {0,-1,0}, seconds, floor, true);
        track.nextDrip = seconds + .28 + .54 * random();
    }
    if (height > (limb ? .17f : .32f)) { track.previous.valid = false; return; }
    const auto delta = floor.point - track.previous.point;
    const auto distance = glm::length(delta);
    if (!track.previous.valid || distance > .85f || std::abs(glm::dot(delta, floor.normal)) > .055f ||
        glm::dot(track.previous.normal, floor.normal) < .96f) {
        track.restingSince = seconds;
        track.pooled = false;
        track.stroke = 0;
    } else if (distance > .045f) {
        // Match the projected axes used by blood_mist.vert.
        const auto n = floor.normal;
        const auto tangent = glm::normalize(glm::cross(n, std::abs(n.y) > .9f ?
            glm::vec3(1,0,0) : glm::vec3(0,1,0)));
        const auto angle = std::atan2(glm::dot(delta, glm::cross(n, tangent)), glm::dot(delta, tangent));
        // Lengthen one continuous stroke until the path turns or crosses
        // a slope change. The ring may have wrapped while this body rested.
        bool extended = false;
        if (track.stroke && markSlot_ - track.stroke < markCapacity) {
            auto& m = marks_[(track.stroke-1) % markCapacity];
            if (m.length + distance < 1.35f && seconds - m.born < 1.8 &&
                std::cos(angle - m.angle) > .993f && glm::dot(n,m.normal) > .999f &&
                std::abs(glm::dot(floor.point - m.point, m.normal)) < .018f) {
                m.length += distance;
                m.point += delta * .5f;
                extended = true;
            }
        }
        if (!extended) {
            const float width = (limb ? .105f : .26f) * (.8f + .38f * random());
            addMark({floor.point - delta * .5f + n * .008f, n, seconds,
                     distance + .14f, width, angle, BloodMarkKind::smear});
            track.stroke = markSlot_;
        }
        track.restingSince = seconds;
        track.pooled = false;
    } else {
        if (!track.pooled && seconds - track.restingSince >= .55) {
            track.pooled = true;
            track.stroke = 0;
            const auto center = floor.point + floor.normal * .008f;
            // Do not stack transparent pools on the same patch of floor.
            for (auto& m : marks_) {
                if (m.length <= 0 || m.kind != BloodMarkKind::pool ||
                    seconds < m.born || seconds - m.born >= markDuration - 10 || glm::dot(m.normal, floor.normal) < .97f ||
                    std::abs(glm::dot(center - m.point, floor.normal)) > .045f ||
                    glm::distance(m.point, center) > .36f) continue;
                m.length = std::min(1.45f, m.length + (limb ? .12f : .38f));
                m.width = .8f * m.length;
                return;
            }
            const float size = limb ? .38f : .85f + .27f * random();
            addMark({center, floor.normal, seconds, size, size * .8f, random() * 6.2831853f, BloodMarkKind::pool});
        }
        return; // Accumulate short displacements until they make a visible streak.
    }
    track.previous = floor;
}

bool BloodParticles::hasEffects(double seconds) const {
    for (const auto& m : marks_)
        if (m.length > 0 && seconds >= m.born && seconds < m.born + markDuration) return true;
    for (const auto& p : particles_)
        if (p.lifetime>0 && seconds>=p.born && seconds<p.born+p.lifetime) return true;
    for (const auto& s : stains_)
        if (s.size>0 && seconds>=s.born && seconds<s.born+stainDuration) return true;
    return false;
}
void BloodParticles::update(double seconds) {
    if (!std::isfinite(seconds)) return;
    for (auto& p : particles_) {
        if (p.lifetime<=0 || seconds<p.born+p.lifetime) continue;
        if (p.floor.valid && p.landing>=0 && p.landing<=p.lifetime && seconds<p.born+p.landing+stainDuration) {
            const auto point = p.start+p.velocity*p.landing-glm::vec3(0,.5f*gravity*p.landing*p.landing,0);
            stains_[stainSlot_] = {point+p.floor.normal*.008f,p.floor.normal,p.born+p.landing,
                                  p.size*(3+3*random()),p.angle};
            stainSlot_ = (stainSlot_+1)%stainCapacity;
        }
        p.lifetime = 0;
    }
    for (auto& e : emitters_) {
        // Bound catch-up after stalls, and never replay old emission positions.
        const double until = std::min(seconds,e.end);
        if (e.end<=0 || e.next>until) continue;
        e.next = std::max(e.next,seconds-.1);
        for (; e.next<=until; e.next+=1.0/60) spawn(e.point,e.direction,e.next,e.floor);
    }
}
} // namespace viewer
