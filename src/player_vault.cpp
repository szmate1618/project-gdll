#include "fps_controller.hpp"
#include "collision_world.hpp"
#include "vehicle_layer.hpp"
#include "box_layer.hpp"
#include "window_layer.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace viewer {
namespace {
using glm::vec3;
constexpr vec3 up{0, 1, 0};
constexpr float reach = 1.2f, maxHeight = 1.f, maxDepth = .65f;
constexpr float propInset = .39f, facingLimit = .9063078f; // 25 degrees.
constexpr float minClimb = .55f, maxClimb = 1.55f, maxLedge = 2.25f;
constexpr float platformInset = .60f;
// Cross far enough for the trailing end of a prone body to clear the board.
constexpr float gateInset = 1.15f;
constexpr float bedInset = .58f;
// A 55 cm opening leaves 2.5 cm per shoulder, including the 1.4 cm of
// sash that projects into the opening even at full swing.
constexpr float minWindowWidth = .55f, windowTuckWidth = .50f;
constexpr float maxWindowShift = .12f;
constexpr float sillClearance = .02f;
constexpr float maxLandingChange = .18f;
// Allow the height of a jump above the far side when catching a vault.
constexpr float maxCatchDrop = .95f;
constexpr float maxArmImpairment = .6f;
constexpr float runOutDistance = .24f, runOutStart = .60f;
constexpr int pathSamples = 72;
vec3 horizontal(vec3 v) { return {v.x, 0, v.z}; }

struct VaultSample {
    vec3 feet;
    float posture;
};

VaultSample sample(const PlayerVault& path, float t, float radius, float tuckHeight) {
    // Cover any open approach during the lift. Delay crossing the near face
    // until the capsule clears it, and keep moving through touchdown.
    const auto travel = horizontal(path.landing - path.start);
    if (path.foldsFlat()) {
        // The narrow opening only fits a prone torso. Fold before lifting
        // into the opening and stay flat until fully clear of the board.
        const float fold = glm::smoothstep(0.f,.22f,t) - glm::smoothstep(.78f,1.f,t);
        const float lift = glm::smoothstep(.06f,.33f,t);
        const float lower = glm::smoothstep(.67f,.94f,t);
        const float slide = glm::smoothstep(.33f,.67f,t);
        auto feet = path.start + travel * slide;
        if (path.surface == PlayerVault::Surface::window) {
            // Tuck before shifting towards an inward-swinging sash.
            const auto axis = glm::normalize(path.crossingVector());
            const auto shift = travel - axis * glm::dot(travel,axis);
            // A rounded shoulder can stand beside the end of a bottom rail
            // that would catch the corner of the box as the torso folds.
            const float distance = glm::dot(path.ledge-path.start,axis);
            const float back = std::max(0.f,radius+sillClearance-distance);
            feet -= axis * back * (glm::smoothstep(0.f,.10f,t) - slide);
            feet += shift * (glm::smoothstep(.17f,.33f,t) - slide);
        }
        feet.y = glm::mix(glm::mix(path.start.y,path.ledge.y+sillClearance,lift),path.landing.y,lower);
        const float base = path.style() == PlayerVault::Style::window ? 0.f : 1.f;
        return {feet,glm::mix(base,2.f,fold)};
    }
    const float distance = glm::length(travel);
    const float runUp = std::max(0.f, glm::length(horizontal(path.ledge - path.start)) - radius - .045f);
    if (path.style() == PlayerVault::Style::straddle || (path.surface == PlayerVault::Surface::vehicle && !path.climb)) {
        const float lift = glm::smoothstep(.02f,.38f,t);
        const float lower = glm::smoothstep(.65f,.98f,t);
        const float along = runUp * glm::smoothstep(0.f,.30f,t) +
            (distance-runUp) * glm::smoothstep(.36f,.68f,t);
        auto feet = path.start + travel * (along/distance);
        feet.y = glm::mix(glm::mix(path.start.y,path.ledge.y+.07f,lift),path.landing.y,lower);
        return {feet,lift-lower};
    }
    if (path.climb) {
        // Pull up outside the face, bring the tucked capsule over the lip,
        // then stand over the planted feet. The eye follows the same tuck.
        const bool ledge = path.style() == PlayerVault::Style::ledge;
        const float lift = ledge ? glm::smoothstep(PlayerVault::hangProgress, .60f, t) : glm::smoothstep(.08f, .51f, t);
        const float stand = glm::smoothstep(ledge ? .72f : .63f, 1.f, t);
        const float approach = glm::smoothstep(0.f, PlayerVault::hangProgress, t);
        const float along = runUp * approach + (distance - runUp) *
            (ledge ? glm::smoothstep(.55f, .87f, t) : glm::smoothstep(.44f, .84f, t));
        auto feet = path.start + travel * (along / distance);
        const float hold = ledge ? glm::mix(path.start.y, path.ledge.y - 1.50f, approach) : path.start.y;
        feet.y = glm::mix(hold, path.landing.y, lift) + .065f * lift * (1 - stand);
        const float tuck = std::min(1.f, (path.landing.y - path.start.y) / tuckHeight);
        return {feet, (path.fromWater ? 1.f : tuck * lift) * (1 - stand)};
    }
    const float approach = std::min(1.f, t / .52f);
    // Leave some forward velocity for the first stride on landing. Releasing
    // the input lets normal braking absorb that momentum.
    const float runOut = std::max(0.f, (t - runOutStart) / (1 - runOutStart));
    const float along = runUp * approach * (2 - approach) +
        (distance - runUp - runOutDistance) * glm::smoothstep(.24f, .76f, t) + runOutDistance * runOut * runOut;
    auto feet = glm::mix(path.start, path.landing, along / distance);
    const float lift = glm::smoothstep(0.f, .31f, t) * (1 - glm::smoothstep(.67f, 1.f, t));
    const float rise = path.ledge.y + .07f - feet.y;
    feet.y += lift * (rise + .09f * std::sin(glm::pi<float>() * t));
    // Fold the legs under the torso. The camera follows the smaller rise
    // of the head, using the same continuous height as ordinary crouching.
    return {feet, lift * std::clamp(.83f * rise / tuckHeight, 0.f, 1.f)};
}

bool clearPose(const std::vector<Contact>& contacts) {
    return std::none_of(contacts.begin(),contacts.end(),[](const Contact& c) { return c.depth > .0001f; });
}
} // namespace

bool FPSController::vaultPoseClear(const CollisionWorld& world, vec3 feet, float posture) const {
    return clearPose(contactsAt(feet, posture, world));
}

float FPSController::proneWidth(const PlayerVault* plan) const {
    // The box needs to clear the sash from the moment it replaces the
    // rounded capsule, both in the planned path and during the climb.
    if (!plan && vault_) plan = &*vault_;
    if (!plan || plan->surface != PlayerVault::Surface::window) return config_.proneWidth;
    return std::min(config_.proneWidth,windowTuckWidth);
}

vec3 PlayerVault::crossingVector() const {
    return horizontal(landing - (surface == Surface::window ? ledge : start));
}

PlayerVault::Style PlayerVault::style() const {
    const float rise = ledge.y - start.y;
    if (surface == Surface::window) return Style::window;
    if (climb && ledge.y - landing.y > .5f) return Style::tailgate;
    if (climb) return caught || rise > maxClimb ? Style::ledge : Style::climb;
    if (rise > maxHeight || (caught && ledge.y-landing.y > maxHeight)) return Style::straddle;
    return rise < .65f ? Style::hurdle : rise < .72f ? Style::speed : Style::twoHand;
}

bool PlayerVault::valid() const {
    if (surface > Surface::vehicle || hands > Hands::right ||
        !(effort >= 0 && effort <= 1 && approachSpeed >= 0 && approachSpeed <= 12)) return false;
    if (fromWater && (!climb || surface != Surface::solid || foldsFlat() || caught)) return false;
    if (caught && foldsFlat()) return false;
    const auto travel = crossingVector();
    const float distance = glm::length(travel);
    if (!(distance > .4f && distance < 2.55f)) return false;
    const auto axis = travel / distance;
    const auto offset = horizontal(ledge - start);
    const float approach = glm::dot(offset, axis);
    const float alignment = surface == Surface::window ? maxWindowShift + .002f : .005f;
    if (!(progress >= 0 && progress < 1 && approach > 0 && approach <= reach + .002f &&
          glm::length(offset - approach * axis) < alignment)) return false;
    const float rise = ledge.y - start.y;
    const float beyond = surface == Surface::window ? distance : distance - approach;
    if (foldsFlat()) {
        const float drop = ledge.y - landing.y;
        if (std::abs(beyond - gateInset) > .005f) return false;
        // The crossing can end in midair. Only the descent controlled by
        // the climb animation is bounded. The subsequent fall can be any height.
        if (surface == Surface::window)
            return !climb && rise >= .25f && rise <= maxClimb &&
                landing.y <= ledge.y + sillClearance && drop <= maxClimb;
        return surface == Surface::solid && rise >= minClimb && rise <= 2.45f &&
               drop >= minClimb && drop <= 2.45f && std::min(rise,drop) <= 1.1f;
    }
    if (climb) {
        const float inset = surface == Surface::solid ? platformInset : propInset;
        return !fence() && rise >= minClimb && rise <= maxLedge && std::abs(beyond - inset) < .005f &&
            std::abs(landing.y - ledge.y) <= .045f;
    }
    if (surface == Surface::vehicle) {
        const float rail = ledge.y-landing.y;
        return !caught && rise >= minClimb && rise <= maxHeight && rail > .1f && rail < .35f &&
               std::abs(beyond-bedInset) < .005f;
    }
    const float limit = surface == Surface::wire ? 2.f : maxClimb;
    return beyond > .4f && beyond < 1.55f && rise > 0 && rise <= limit &&
           (!caught || ledge.y - landing.y <= limit) &&
           landing.y - start.y <= maxLandingChange &&
           start.y - landing.y <= (caught ? maxCatchDrop : maxLandingChange);
}

namespace {
using Surface = PlayerVault::Surface;
using Hands = PlayerVault::Hands;

bool stable(const BoxLayer& boxes, const BoxRayHit& hit) {
    return boxes.mass(hit.box) >= 10.f && glm::length(boxes.pointState(hit.box,hit.localPoint).velocity) < .35f;
}

// Probe through actual collider parts. Legs leave a gap below a table,
// and the seat, arms and back of a chair can all be at different heights.
std::optional<BoxRayHit> propFace(const BoxLayer& boxes, vec3 feet, vec3 forward, float range,
                                  float low, float high) {
    auto end = feet + range * forward;
    auto lo = glm::min(feet,end), hi = glm::max(feet,end);
    lo.y = low;
    hi.y = high;
    std::optional<BoxRayHit> result;
    for (const auto& body : boxes.query(lo,hi)) {
        for (const auto& part : boxes.colliders(body.index)) {
            if (part.shape != PropColliderShape::Box) continue;
            const auto center = body.center + body.rotation*part.center;
            const auto axis = glm::conjugate(body.rotation * part.rotation)*up;
            const float top = center.y + glm::dot(glm::abs(axis),part.halfExtents);
            const float y = std::min(high,top - std::min(.025f,part.halfExtents.y));
            if (y < low) continue;
            const auto hit = boxes.raycast({feet.x,y,feet.z},forward,range);
            if (hit && (!result || hit->distance < result->distance)) result = hit;
        }
    }
    return result;
}

// Check a load-bearing top, including the uppermost body in a stack.
std::optional<GroundHit> movableTop(const CollisionWorld& world, Surface surface, vec3 p, float low, float high) {
    if (surface == Surface::prop && world.boxes()) {
        const auto& boxes = *world.boxes();
        const auto hit = boxes.raycast({p.x,high+.01f,p.z},-up,high-low+.02f);
        if (hit && stable(boxes,*hit) && hit->point.y <= high && hit->point.y >= low)
            return GroundHit{hit->point.y,hit->normal};
    } else if (surface == Surface::vehicle && world.vehicles()) {
        const auto& cars = *world.vehicles();
        std::size_t car = 0;
        const auto hit = cars.groundAt(p.x,p.z,low,high,&car);
        if (hit && glm::length(cars.velocity(car)) < .35f) return hit;
    }
    return {};
}

bool continuousLip(const CollisionWorld& world, vec3 lip, vec3 forward) {
    lip.y -= .04f;
    const auto face = world.staticSurface(lip - .08f * forward, lip + .08f * forward);
    return face && glm::distance(lip, face->point) <= .025f && glm::dot(face->normal, forward) <= -.95f;
}

// Sample across both palms and through the landing. The same test follows a
// moving grip along an edge, so a shimmy cannot walk past the end of a wall.
bool supported(const CollisionWorld& world, const PlayerVault& path, vec3 forward, float depth) {
    const auto right = glm::cross(forward,up);
    const float y = path.ledge.y;
    for (float lateral : {-.21f, 0.f, .21f}) {
        const auto palm = path.ledge + lateral * right;
        if (path.fence()) {
            const auto lip = world.fenceLip(palm - .15f*up,right);
            if (!lip || std::abs(lip->height-y) > .09f) return false;
            continue;
        }
        if (path.surface == Surface::solid && path.climb && !continuousLip(world,palm,forward)) return false;
        const int intervals = path.climb ? 6 : 2;
        for (int i = 0; i <= intervals; ++i) {
            const auto p = palm + glm::mix(.06f,depth-.06f,float(i)/intervals)*forward;
            const auto hit = path.surface == Surface::solid ? world.staticGroundAt(p.x,p.z,y-.03f,y+.03f)
                : movableTop(world,path.surface,p,y-.03f,y+.03f);
            if (!hit || hit->normal.y < .98f || std::abs(hit->height-y) > .025f) return false;
        }
    }
    return true;
}

struct WindowSill {
    vec3 point, right;
    float minShift, maxShift; // Reachable lateral interval from the player's current line.
};

std::optional<WindowSill> windowSill(const WindowLayer& windows, vec3 feet, vec3& forward,
                                     float range, float climbLimit) {
    const vec3 area{range,2.4f,range};
    for (auto id : windows.nearby(feet-area,feet+area)) {
        const auto& building = windows.building(id);
        if (!windows.active(building)) continue;
        const auto& opening = windows.opening(id);
        const auto normal = opening.outward();
        const auto axis = glm::dot(normal,forward) < 0 ? -normal : normal;
        const float distance = glm::dot(opening.center-feet,axis);
        if (distance < .28f || distance > range || glm::dot(axis,forward) < facingLimit) continue;

        const auto state = windows.state(id);
        const auto partner = building.paired ? windows.state(id^1u) : WindowState{};
        const auto right = opening.right();
        auto center = opening.center;
        auto half = opening.halfAperture();
        if (partner.cutsWall()) {
            if (id&1) continue;
            // Project the innermost surviving edge of each leaf onto the
            // sill. A broken sash still has a bottom rail until fully aside.
            const auto limit = [&](WindowState sash) {
                const auto leaf = windows.leaf(sash.id,sash.angle);
                const bool onRight = sash.id&1;
                float x = (onRight ? -.5f : .5f)*leaf.width;
                if (sash.broken() && sash.angle < 9000) {
                    x = onRight ? leaf.brokenGap.right : leaf.brokenGap.left;
                    half.y = std::min(half.y,leaf.brokenGap.halfHeight);
                }
                return glm::dot(leaf.point(x,0)-center,right);
            };
            const float left = limit(state), end = limit(partner);
            center += .5f*(left+end)*right;
            half.x = .5f*(end-left);
        } else {
            const auto leaf = windows.leaf(id,0);
            if (state.angle >= 7500) {
                center = leaf.center;
                half = .5f*glm::vec2(leaf.width,leaf.height);
            } else if (state.broken()) {
                const auto& gap = leaf.brokenGap;
                center = leaf.point(.5f*(gap.left+gap.right),0);
                half = {.5f*(gap.right-gap.left),gap.halfHeight};
            } else continue;
        }
        if (2 * half.x + .0001f < minWindowWidth) continue;
        auto sill = feet + distance * axis;
        sill.y = center.y - half.y;
        if (sill.y-feet.y < .25f || sill.y-feet.y > climbLimit) continue;
        const float room = std::max(0.f,half.x - .5f * minWindowWidth);
        const float offset = glm::dot(center-feet,right);
        const float low = std::max(-maxWindowShift,offset-room);
        const float high = std::min(maxWindowShift,offset+room);
        if (low > high) continue;
        forward = axis;
        return WindowSill{sill,right,low,high};
    }
    return {};
}
} // namespace

std::optional<PlayerVault> FPSController::planVault(const FPSInput& input, const CollisionWorld& world,
                                                    float jumpVelocity, bool allowClimb, bool airborne) const {
    const bool sideways = airborne && std::abs(input.right) >= .5f && input.forward < .5f;
    if (proneRequested_ || (!sideways && input.forward < .5f) ||
        (!airborne && std::abs(input.right) > .35f) || std::abs(lean_) > .05f || input.swingMovementScale < 1 ||
        config_.gravity <= 0 || jumpVelocity <= 0 || config_.height - stanceHeight(PlayerStance::Crouched) < .3f ||
        movementSpeed(input.run) < 1.f || (!airborne && groundNormal_.y < .96f)) return {};
    const float angle = glm::radians(bodyYawDegrees_);
    vec3 forward{std::cos(angle), 0, std::sin(angle)};
    if (sideways) forward = glm::cross(forward,up) * glm::sign(input.right);
    const float speed = glm::length(horizontalVelocity_);
    if (!airborne && speed > .5f && glm::dot(horizontalVelocity_,glm::vec2(forward.x,forward.z)) < .8f*speed)
        return {};

    PlayerVault path;
    path.start = feet_;
    path.fromWater = water_.swimming;
    path.approachSpeed = std::min(speed,12.f);
    const float strength = attributes_.upperBodyMuscleMass();
    const float fatigue = exertion_.exhaustion();
    path.effort = std::clamp(.3f*fatigue + .003f*equipmentMassKg_/strength +
        .45f*(1-injuryMovement_.forwardAcceleration) + .18f*(1/strength-1),0.f,.75f);
    const float jumpRise = jumpVelocity * jumpVelocity / (2 * config_.gravity);
    const float climbLimit = std::min(maxClimb, jumpRise + .85f - .15f*path.effort);
    const float grabLimit = airborne ? 1.52f - .22f*path.effort :
        input.run ? std::min(maxLedge, jumpRise + 1.53f - .25f*path.effort) : climbLimit;
    const float range = (airborne ? .66f : allowClimb ? reach : .85f) * (1-.18f*path.effort);
    const auto finish = [&]() -> std::optional<PlayerVault> {
        if (path.style() != PlayerVault::Style::hurdle) {
            const bool left = injuryMovement_.leftArm < maxArmImpairment;
            const bool right = injuryMovement_.rightArm < maxArmImpairment;
            if ((!left && !right) || (sideways && !(input.right > 0 ? right : left))) return {};
            if (!left || !right || sideways || path.style() == PlayerVault::Style::speed) {
                path.hands = !right || (sideways && input.right < 0) ? Hands::left : Hands::right;
                if (path.climb || path.style() == PlayerVault::Style::straddle) path.effort += .25f;
            }
        }
        if (!path.valid() || !vaultClear(path,world)) return {};
        return path;
    };
    const auto land = [&](vec3 end, float low, float high) {
        const auto floor = world.walkingGroundAt(end.x,end.z,low,high);
        if (!floor || !walkable(floor->normal) || floor->normal.y < .96f) return false;
        const auto right = glm::cross(forward,up);
        for (auto delta : {forward,-forward,right,-right}) {
            const auto p = end + .8f * config_.radius * delta;
            const auto hit = world.walkingGroundAt(p.x,p.z,low,high);
            if (!hit || !walkable(hit->normal) || std::abs(hit->height - floor->height) > .065f) return false;
        }
        end.y = floor->height + (config_.radius + config_.skin) / floor->normal.y - config_.radius;
        path.landing = end;
        return true;
    };
    if (!water_.swimming && input.crouch && posture_ == 1 && allowClimb && world.vehicles()) {
        const auto gate = world.vehicles()->tailgate(feet_, forward, range);
        if (!gate || gate->y - feet_.y > jumpRise + 1.7f ||
            !land(*gate + gateInset*forward,gate->y-2.45f,gate->y-minClimb)) return {};
        path.climb = true;
        path.ledge = *gate;
        return finish();
    }
    if ((posture_ != 0 && !water_.swimming) || input.crouch) return {};
    if (allowClimb && !airborne && !water_.swimming && world.windows() && world.windows()->hasCutouts()) {
        if (const auto sill = windowSill(*world.windows(),feet_,forward,range,climbLimit)) {
            path.surface = Surface::window;
            const auto cross = [&](float shift) -> std::optional<PlayerVault> {
                path.ledge = sill->point + shift*sill->right;
                const auto exit = path.ledge + gateInset*forward;
                // Lower onto a nearby floor when possible. Otherwise keep
                // the feet at sill height for the handoff to gravity.
                if (!land(exit,path.ledge.y-maxClimb,path.ledge.y))
                    path.landing = exit + sillClearance*up;
                return finish();
            };
            // Prefer a straight crossing. If the route or exit is blocked,
            // probe nearby lines on the same sill, still checking every pose.
            const float nearest = std::clamp(0.f,sill->minShift,sill->maxShift);
            if (auto plan = cross(nearest)) return plan;
            for (int i=1; i<=3; ++i) {
                for (float end : {sill->minShift,sill->maxShift}) {
                    if (end == nearest) continue;
                    if (auto plan = cross(glm::mix(nearest,end,i/3.f))) return plan;
                }
            }
            return {};
        }
    }

    // Find the closest face, then project the approach onto its normal.
    // The full path test below rejects any obstacle between here and there.
    const auto probe = feet_ + (airborne ? .04f : config_.stepHeight + .025f) * up;
    auto near = world.staticSurface(probe,probe+range*forward);
    const auto* boxes = world.boxes();
    if (boxes && boxes->count()) {
        const auto hit = propFace(*boxes,feet_,forward,range,probe.y,feet_.y+grabLimit);
        if (hit && (!near || hit->distance < glm::length(horizontal(near->point-feet_)))) {
            if (!stable(*boxes,*hit)) return {};
            near = Contact{hit->normal,hit->point,0,false};
            path.surface = Surface::prop;
        }
    }
    if (const auto* cars = world.vehicles(); allowClimb && cars && cars->count() &&
        cars->overlaps(feet_-vec3(range),feet_+vec3(range,grabLimit,range))) {
        const float end = near ? glm::length(horizontal(near->point-feet_)) : range;
        for (float d = config_.radius; d <= end; d += .04f) {
            const auto p = feet_ + forward*d;
            // The open bed has a narrow rail above the deck. Check the
            // palms on the rail and the landing on the deck independently.
            std::size_t car = 0;
            const auto rail = cars->groundAt(p.x,p.z,feet_.y+minClimb,feet_.y+grabLimit,&car);
            if (!rail || glm::length(cars->velocity(car)) >= .35f) continue;
            if (!airborne && !water_.swimming && cars->config(car).cabin && rail->height-feet_.y <= maxHeight) {
                const auto deck = p+forward*bedInset;
                std::size_t support = 0;
                const auto floor = cars->groundAt(deck.x,deck.z,rail->height-.35f,rail->height-.1f,&support);
                if (floor && support == car) {
                    if (rail->height-feet_.y > jumpRise+.3f ||
                        !land(deck,floor->height-.04f,floor->height+.04f)) return {};
                    path.surface = Surface::vehicle;
                    path.ledge = {p.x,rail->height,p.z};
                    const auto right = glm::cross(forward,up);
                    for (float offset : {-.21f,.21f}) {
                        const auto palm = p+right*offset;
                        const auto lip = cars->groundAt(palm.x,palm.z,rail->height-.03f,rail->height+.03f,&support);
                        if (!lip || support != car || lip->normal.y < .96f) return {};
                    }
                    return finish();
                }
            }
            near = Contact{-forward,p,0,false};
            path.surface = Surface::vehicle;
            break;
        }
    }
    // A diagonal approach to an inside corner has no head-on face.
    // Require two converging panels, then cross the better aligned one.
    if (!near && !allowClimb) return {};
    if (!near || glm::dot(near->normal,forward) > -facingLimit) {
        if (path.surface != Surface::solid) return {};
        const auto side = glm::cross(forward,up);
        const auto panel = [&](float offset) -> std::optional<Contact> {
            const auto origin = probe + offset*side;
            const auto hit = world.staticSurface(origin,origin+range*forward);
            if (!hit || glm::dot(hit->normal,forward) > -.35f || std::abs(hit->normal.y) > .15f ||
                offset*glm::dot(hit->normal,side) >= 0 ||
                !world.fenceLip(hit->point,glm::cross(-hit->normal,up))) return {};
            return hit;
        };
        const auto a = panel(-.18f);
        if (!a) return {};
        const auto b = panel(.18f);
        if (!b || std::abs(glm::dot(a->normal,b->normal)) > .35f) return {};
        near = glm::dot(a->normal,forward) < glm::dot(b->normal,forward) ? a : b;
    }
    if (std::abs(near->normal.y) > .15f) return {};
    forward = -glm::normalize(horizontal(near->normal));
    const auto face = probe + forward * glm::dot(near->point-probe,forward);
    const auto right = glm::cross(forward,up);
    path.ledge = face;
    float depth = 0;
    if (path.surface == Surface::solid) {
        if (const auto fence = world.fenceLip(face,right)) {
            path.surface = fence->wire ? Surface::wire : Surface::fence;
            path.ledge.y = fence->height;
        } else {
            const auto far = world.staticSurface(face+(maxDepth+.01f)*forward,face+.03f*forward);
            path.climb = !far;
            if (far) {
                depth = glm::distance(face,far->point);
                if (glm::dot(far->normal,forward) < .95f || depth < .14f || depth > maxDepth) return {};
            }
            const auto p = face + .06f*forward;
            const auto support = world.staticGroundAt(p.x,p.z,probe.y,feet_.y+grabLimit);
            if (!support) return {};
            path.ledge.y = support->height;
        }
    } else {
        const auto support = movableTop(world,path.surface,face+.06f*forward,probe.y,feet_.y+grabLimit);
        if (!support) return {};
        path.ledge.y = support->height;
        path.climb = true;
        if (path.surface == Surface::prop) {
            for (float d = .10f; d <= maxDepth+.01f; d += .04f) {
                if (movableTop(world,path.surface,face+d*forward,path.ledge.y-.03f,path.ledge.y+.03f)) continue;
                if (d < .16f) return {};
                depth = d;
                path.climb = false;
                break;
            }
        }
    }
    const float rise = path.ledge.y - feet_.y;
    if (path.climb) {
        if (!allowClimb || (rise <= maxClimb && rise > climbLimit) ||
            (airborne && (verticalVelocity_ > 2.f || rise < 1.05f))) return {};
        path.caught = airborne;
        const float inset = path.surface == Surface::solid ? platformInset : propInset;
        depth = inset + config_.radius + (path.surface == Surface::solid ? .10f : .01f);
        if (!land(face+inset*forward,path.ledge.y-.04f,path.ledge.y+.04f)) return {};
    } else {
        if (water_.swimming) return {};
        if (airborne) {
            const float toward = glm::dot(horizontalVelocity_,glm::vec2(forward.x,forward.z));
            if (sideways || toward < 1.f || toward < .6f*speed) return {};
            const float time = std::max(0.f,glm::distance(face,probe)-config_.radius)/toward;
            if (rise <= time*(verticalVelocity_ - .5f*config_.gravity*time)) return {};
            path.caught = true;
        }
        const float low = feet_.y-maxLandingChange-(airborne ? jumpRise : 0.f);
        if (!land(face+(depth+config_.radius+.28f)*forward,low,feet_.y+maxLandingChange)) return {};
        const float height = airborne ? std::max(rise,path.ledge.y-path.landing.y) : rise;
        if (!path.fence() && height <= config_.highStepHeight) return {};
        if (height > maxHeight) {
            const float limit = path.surface == Surface::wire ? std::min(2.f,jumpRise+1.3f) : climbLimit;
            if (!allowClimb || height > limit) return {};
        } else if (height > jumpRise+.30f) return {};
    }
    if (!supported(world,path,forward,depth)) return {};
    return finish();
}

bool FPSController::vaultClear(const PlayerVault& path, const CollisionWorld& world) const {
    const float tuck = config_.height - stanceHeight(PlayerStance::Crouched);
    // Planning precedes the body turn. Check the folded torso at the
    // aligned route yaw, even when approaching a window diagonally.
    const auto travel = path.crossingVector();
    const float yaw = glm::degrees(std::atan2(travel.z,travel.x));
    for (int i = int(path.progress * pathSamples) + 1; i <= pathSamples; ++i) {
        const auto p = sample(path, float(i) / pathSamples, config_.radius, tuck);
        if (p.posture > 1) {
            if (!clearPose(world.contacts(proneBox(p.feet,yaw,p.posture,&path),0,ContactPolicy::player))) return false;
        } else if (!vaultPoseClear(world, p.feet, p.posture)) return false;
    }
    return true;
}

bool FPSController::advanceVault(float dt, const CollisionWorld& world, const FPSInput& input, bool jump) {
    auto& path = *vault_;
    const auto forward = glm::normalize(path.crossingVector());
    const auto release = [&] {
        traversal_.grabDelay = .5f;
        vault_.reset();
        horizontalVelocity_ = {};
        verticalVelocity_ = 0;
        return false;
    };
    if (path.surface == Surface::vehicle || path.surface == Surface::prop) {
        const auto p = path.surface == Surface::vehicle && !path.climb ? path.ledge : path.ledge + .06f*forward;
        if (!movableTop(world,path.surface,p,p.y-.04f,p.y+.04f)) return release();
    }
    if (path.hanging()) {
        const bool left = path.hands != Hands::right && injuryMovement_.leftArm < maxArmImpairment;
        const bool right = path.hands != Hands::left && injuryMovement_.rightArm < maxArmImpairment;
        if (!left && !right) return release();
        if (path.hands == Hands::both && (!left || !right)) {
            path.hands = left ? Hands::left : Hands::right;
            path.effort = std::min(1.f,path.effort+.25f);
        }
        if (jump && input.forward < -.5f) {
            release();
            horizontalVelocity_ = -glm::vec2(forward.x,forward.z)*3.2f;
            verticalVelocity_ = .75f*config_.jumpVelocity;
            return false;
        }
        if (input.crouch || input.forward < -.5f || !vaultPoseClear(world, feet_, posture_) ||
            exertion_.stamina <= 0) return release();
        if (std::abs(input.right) > .05f) {
            const auto delta = glm::cross(forward,up) * (std::clamp(input.right,-1.f,1.f)*dt*(1.1f-.5f*path.effort));
            auto moved = path;
            moved.start += delta;
            moved.ledge += delta;
            moved.landing += delta;
            const float depth = path.surface == Surface::solid ? platformInset+.4f : propInset+.31f;
            if (supported(world,moved,forward,depth) && vaultPoseClear(world,feet_+delta,posture_)) {
                path = moved;
                feet_ += delta;
            }
        }
        // A fresh jump is required. If the landing filled up while hanging,
        // keep the grip and let the player retry or drop.
        if (!jump || !vaultClear(path, world)) return true;
    }
    const auto style = path.style();
    const float crossing = style == PlayerVault::Style::hurdle ? .46f :
                           style == PlayerVault::Style::speed ? .54f : .62f;
    const float duration = (1.f+path.effort) * (path.foldsFlat() ? 2.2f :
        style == PlayerVault::Style::straddle ? (path.surface == Surface::wire ? 2.15f : 1.55f) :
        style == PlayerVault::Style::ledge ? 1.95f :
        path.climb ? .93f + .30f * (path.ledge.y - path.start.y) :
        crossing + .12f * glm::length(horizontal(path.landing - path.start)));
    const float end = style == PlayerVault::Style::ledge && path.progress < PlayerVault::hangProgress
        ? PlayerVault::hangProgress : 1.f;
    const bool backingOut = style == PlayerVault::Style::window && input.forward < -.5f;
    float next = backingOut ? std::max(0.f, path.progress - dt / duration) :
                              std::min(end, path.progress + dt / duration);
    const int steps = std::max(1, int(std::ceil(std::abs(next - path.progress) * pathSamples)));
    const float tuck = config_.height - stanceHeight(PlayerStance::Crouched);
    const auto previous = feet_;
    for (int i = 1; i <= steps; ++i) {
        const auto p = sample(path, glm::mix(path.progress, next, float(i) / steps), config_.radius, tuck);
        if (!vaultPoseClear(world, p.feet, p.posture)) {
            if (style == PlayerVault::Style::window && !embeddedInGeometry(world)) {
                // Releasing here could expand the torso inside a narrow frame.
                // Stay tucked until the path clears or the player backs out.
                next = glm::mix(path.progress, next, float(i-1) / steps);
                break;
            }
            // A moving body entered the route. Drop from the last clear
            // position and let ordinary collision and gravity take over.
            return release();
        }
        feet_ = p.feet;
        posture_ = p.posture;
    }
    // The final tick can be much shorter than dt. Use the curve's endpoint
    // tangent there so the exit speed doesn't depend on a fractional tick.
    const float carry = input.forward > .5f ? path.approachSpeed * (path.climb ? .32f : .8f) : 0;
    const float exitSpeed = path.foldsFlat() || (path.surface == Surface::vehicle && !path.climb) ? 0 : std::max(carry,
        path.climb ? 0.f : 2 * runOutDistance / ((1 - runOutStart) * duration));
    const bool finished = next == 1 || (backingOut && next == 0);
    const auto velocity = finished ? forward * exitSpeed : (feet_ - previous) / dt;
    horizontalVelocity_ = {velocity.x, velocity.z};
    verticalVelocity_ = velocity.y;
    stance_ = posture_ > 1 ? PlayerStance::Prone : posture_ > 0 ? PlayerStance::Crouched : PlayerStance::Standing;
    path.progress = next;
    if (path.hanging()) {
        horizontalVelocity_ = {};
        verticalVelocity_ = 0;
    }
    if (finished) {
        if (style == PlayerVault::Style::straddle || style == PlayerVault::Style::twoHand)
            traversal_.landingBrace = .28f;
        vault_.reset();
        snapToGround(world, .025f);
    }
    return true;
}
} // namespace viewer
