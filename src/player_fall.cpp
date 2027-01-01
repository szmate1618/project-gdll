#include "player_fall.hpp"
#include "player_fall_pose.hpp"
#include "collision_world.hpp"
#include "physics_world.hpp"
#include "player_landing.hpp"
#include "player_vitals.hpp"
#include "vehicle_layer.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>
#include <optional>

namespace viewer {
namespace {
using glm::vec2;
using glm::vec3;
using Part = RagdollPart;
using Site = InjuryBodyPart;
constexpr vec3 up(0,1,0);
constexpr float bodyImpactSpeed = 5.f; // m/s along the contact normal.
constexpr float supportNormalY = .6f;
vec3 flat(vec2 v) { return {v.x,0,v.y}; }
vec2 planar(vec3 v) { return {v.x,v.z}; }
vec3 forward(float yaw) { return {std::cos(glm::radians(yaw)),0,std::sin(glm::radians(yaw))}; }
vec3 xyz(b3Vec3 v) { return {v.x,v.y,v.z}; }
vec3 surfaceVelocity(const CollisionWorld& world, vec3 point) {
    std::size_t car = 0;
    const auto* cars = world.vehicles();
    if (cars && cars->groundAt(point.x,point.z,point.y-.06f,point.y+.06f,&car))
        return cars->pointVelocity(car,point);
    return {};
}

Site location(Part part, vec3 hit, const PhysicalPlayerPose& pose) {
    constexpr Site sites[] = {Site::Pelvis,Site::UpperTorso,Site::Head,Site::LeftUpperArm,Site::LeftForearm,
        Site::RightUpperArm,Site::RightForearm,Site::LeftUpperLeg,Site::LeftLowerLeg,Site::RightUpperLeg,Site::RightLowerLeg};
    const auto near = [&](vec3 joint, float radius) {
        return glm::distance(hit,vec3(pose.parts[static_cast<std::size_t>(part)]*glm::vec4(joint,1))) < radius;
    };
    for (int i=0; i<2; ++i) {
        const playerRig::Side side(i);
        if ((part == Part::torso || part == (i ? Part::upperArmRight : Part::upperArmLeft)) &&
            near(side.shoulder,.165f)) return i ? Site::RightShoulder : Site::LeftShoulder;
        if (part == (i ? Part::lowerArmRight : Part::lowerArmLeft) && near(side.wrist,.13f))
            return i ? Site::RightWrist : Site::LeftWrist;
        if ((part == (i ? Part::upperLegRight : Part::upperLegLeft) ||
             part == (i ? Part::lowerLegRight : Part::lowerLegLeft)) && near(side.knee,.14f))
            return i ? Site::RightKnee : Site::LeftKnee;
    }
    return sites[static_cast<int>(part)];
}

float supportImpulse(const b3ContactHitEvent& hit, bool first) {
    if (!b3Contact_IsValid(hit.contactId)) return 0;
    const auto contact = b3Contact_GetData(hit.contactId);
    float impulse = 0;
    for (int i=0; i<contact.manifoldCount; ++i) {
        const auto& manifold = contact.manifolds[i];
        if ((first ? -manifold.normal.y : manifold.normal.y) <= supportNormalY) continue;
        for (int j=0; j<manifold.pointCount; ++j)
            impulse += std::max(0.f,manifold.points[j].totalNormalImpulse);
    }
    return impulse;
}

bool tucked(const PhysicalPlayerPose& pose) {
    for (int i=0; i<2; ++i) {
        const auto knee = vec3(pose.parts[8+2*i]*glm::vec4(playerRig::Side(i).knee,1));
        if (glm::distance(knee,pose.eye()) > .9f) return false;
    }
    return true;
}

// The legs, hips and shoulders can reach the ground in successive solves.
// Wait for that burst before charging health or choosing the injured sites.
struct Touchdown {
    LandingImpact impact;
    vec3 initialUp;
    float elapsed = 0, transferred = 0, total = 0;
    Touchdown(float speed, const PhysicalPlayerPose& pose)
        : impact{speed}, initialUp(pose.parts[1][1]) {}

    void absorb(Site site, float impulse, const PhysicalPlayerPose& pose) {
        impact.add(site,impulse);
        total += impulse;
        // A roll carries load through at least 45 degrees of actual torso
        // rotation with both knees tucked. Yaw alone doesn't change the axis.
        if (glm::dot(initialUp,vec3(pose.parts[1][1])) < .707f && tucked(pose))
            transferred += impulse;
    }

    void resolve(PlayerVitals& vitals) {
        const auto& loads = impact.impulses;
        const float peak = *std::max_element(loads.begin(),loads.end());
        impact.rolled = transferred >= .05f*total && transferred <= .95f*total && peak <= .9f*total;
        vitals.applyLanding(impact);
    }
};

PhysicalPlayerPose stancePose(const FPSState& state) {
    if (state.posture > 1) {
        const auto hips = state.feet + .30f*up - .56f*forward(state.bodyYawDegrees);
        auto pose = playerFallPose(hips,state.bodyYawDegrees,90,0,0);
        // In prone the forearms already support the upper body, ahead of
        // the shoulders. Don't force them to sweep through the ground.
        const auto folded = playerFallPose(hips,state.bodyYawDegrees,90,0,1);
        for (int i=3;i<=6;++i) pose.parts[i] = pose.parts[1]*glm::inverse(folded.parts[1])*folded.parts[i];
        return pose;
    }
    return playerFallPose(state.feet + (.89f-.46f*state.posture)*up,state.bodyYawDegrees,0,state.posture,0);
}
}

struct PlayerFall::Live {
    std::shared_ptr<PhysicsWorld> physics;
    ZombieRagdollWorld rigs;
    std::size_t handle;
    PhysicalPlayerPose current;
    PlayerParts binding;
    std::array<b3BodyId,ragdollPartCount> bodies;
    std::array<float,ragdollPartCount> cooldown{};
    FPSInput intent;
    bool prone, initialized = false;
    std::optional<Touchdown> touchdown;
    float descent = 0;
    float curl = 0, quiet = 0, rising = 0;
    vec3 speed{0};

    Live(std::shared_ptr<PhysicsWorld> world, const FPSState& state, PhysicalPlayerPose start,
         vec3 velocity, vec3 spin) : physics(std::move(world)), rigs(physics), current(start),
         prone(state.proneRequested), curl(state.posture>1 ? 1.f : 0.f), speed(velocity) {
        PlayerParts bind;
        bind.fill(glm::mat4(1));
        // No artificial floor at the launch height. Prepare actual streamed
        // geometry before the first solve, including the path of a moving car.
        handle = rigs.create(state.feet,0,{},playerSkeleton(bind),playerSkeleton(start.parts),true);
        const auto inverse = rigs.inverseRestBodyTransforms(handle);
        const auto positions = rigs.bodyPositions(handle);
        vec3 centre(0);
        float mass = 0;
        for (std::size_t i=0; i<bodies.size(); ++i) {
            binding[i] = inverse[i]*start.parts[i];
            bodies[i] = rigs.bodyId(handle,Part(i));
            const float m = b3Body_GetMass(bodies[i]);
            centre += m*positions[i];
            mass += m;
        }
        centre /= mass;
        for (std::size_t i=0; i<bodies.size(); ++i) {
            rigs.addLinearVelocity(handle,Part(i),velocity+glm::cross(spin,positions[i]-centre));
            rigs.addAngularVelocity(handle,Part(i),spin);
        }
    }

    void measureDescent() {
        // Limb rotation and tucking can change individual velocities in flight.
        // Sample the whole body's momentum before the solver arrests the fall.
        float momentum = 0, mass = 0;
        for (const auto body : bodies) {
            const float m = b3Body_GetMass(body);
            momentum += m * b3Body_GetLinearVelocity(body).y;
            mass += m;
        }
        descent = -momentum / mass;
    }

    void impacts(float dt, PlayerVitals& vitals) {
        // Box3D reports normal approach speed at the contact, including
        // rotation and motion of the other body. Sliding alone costs no health.
        const auto hits = b3World_GetContactEvents(physics->id());
        std::array<float,ragdollPartCount> strongest{};
        std::array<vec3,ragdollPartCount> points{};
        for (int n=0; n<hits.hitCount; ++n) {
            const auto& hit = hits.hitEvents[n];
            if (!b3Shape_IsValid(hit.shapeIdA) || !b3Shape_IsValid(hit.shapeIdB)) continue;
            const auto a = b3Shape_GetBody(hit.shapeIdA), b = b3Shape_GetBody(hit.shapeIdB);
            for (std::size_t i=0; i<bodies.size(); ++i) {
                const bool first = B3_ID_EQUALS(a,bodies[i]);
                if (!first && !B3_ID_EQUALS(b,bodies[i])) continue;
                const vec3 point(hit.point.x,hit.point.y,hit.point.z);
                // Include descents below the sprain threshold so a safe drop
                // can't be charged as a separate blunt hit on each foot.
                const bool support = (first ? -hit.normal.y : hit.normal.y) > supportNormalY;
                if (support && (touchdown || descent > bodyImpactSpeed)) {
                    const float impulse = supportImpulse(hit,first);
                    if (impulse <= 0) break;
                    if (!touchdown) touchdown.emplace(descent,current);
                    touchdown->absorb(location(Part(i),point,current),impulse,current);
                    break;
                }
                if (hit.approachSpeed > strongest[i]) {
                    strongest[i] = hit.approachSpeed;
                    points[i] = point;
                }
                break;
            }
        }
        if (touchdown) {
            touchdown->elapsed += dt;
            // After a feet-first stop the hands can brace the body about
            // a quarter second later. Side impacts stay independent throughout.
            if (touchdown->elapsed >= .30f) {
                touchdown->resolve(vitals);
                touchdown.reset();
            }
        }
        for (std::size_t i=0; i<bodies.size(); ++i) {
            cooldown[i] -= dt;
            // Group a burst of contacts on one segment into a single injury.
            const float excess = strongest[i]-bodyImpactSpeed;
            if (cooldown[i]>0 || excess<=0) continue;
            const auto site = location(Part(i),points[i],current);
            const float sensitivity = site==Site::Head ? .006f : .002f;
            const float fraction = std::min(1.f,sensitivity*excess*excess);
            if (fraction < .004f) continue;
            vitals.applyDamage(fraction*vitals.attributes().baseStats().health,site,InjuryCause::BodyImpact);
            cooldown[i] = .18f;
        }
    }
};

PlayerFall::PlayerFall() = default;
PlayerFall::~PlayerFall() = default;
PlayerFall::PlayerFall(PlayerFall&&) noexcept = default;
PlayerFall& PlayerFall::operator=(PlayerFall&&) noexcept = default;
void PlayerFall::reset() { live_.reset(); slip_ = {}; }
const PhysicalPlayerPose& PlayerFall::pose() const { return live_->current; }
vec3 PlayerFall::velocity() const { return live_->speed; }

bool PlayerFall::input(float dt, const FPSInput& input, bool launched, FPSController& player,
                       const CollisionWorld& world, const std::shared_ptr<PhysicsWorld>& physics) {
    if (!live_) {
        const auto state = player.movementState();
        const auto deck = player.vehicleSurfaceVelocity(world);
        // Accumulate lost footing relative to the deck. A hard stop can
        // arrest the feet before the upper body, a gradual stop does not.
        if (deck && !input.jump && glm::length(state.vehicleCarry) > 1.f)
            slip_ += (state.vehicleCarry-planar(*deck))*dt;
        else slip_ = {};
        if (deck && glm::distance(state.vehicleCarry,planar(*deck)) < .25f) slip_ = {};
        const bool trip = glm::length(slip_) > .42f+.18f*state.posture;
        const bool drop = !state.grounded && state.verticalVelocity < -physicalFallSpeed;
        bool miss = false;
        if (!state.grounded && state.verticalVelocity < 0 && glm::length(state.vehicleCarry)>player.config().runSpeed) {
            const auto p = state.feet + flat(state.horizontalVelocity)*dt;
            const auto floor = world.walkingGroundAt(p.x,p.z,p.y-.35f,p.y+.02f);
            if (floor) {
                const auto surface = surfaceVelocity(world,{p.x,floor->height,p.z});
                miss = glm::distance(planar(surface),state.vehicleCarry) > player.config().runSpeed;
            }
        }
        if (!(input.curl || launched || trip || drop || miss)) return false;
        auto initial = stancePose(state);
        vec3 speed = flat(state.horizontalVelocity) + up*(deck ? deck->y : state.verticalVelocity);
        vec3 spin(0);
        if (launched) {
            initial = playerLaunchPose(state.feet+.89f*up,state.bodyYawDegrees);
            spin = glm::cross(up,forward(state.bodyYawDegrees))*2.6f;
        } else if (trip) {
            spin = glm::cross(up,glm::normalize(flat(slip_)))*3.2f;
        } else if (input.curl && state.grounded) {
            // Roll onto the side to free the arms before folding the legs.
            spin = forward(state.bodyYawDegrees)*(state.posture>1 ? 3.f : 1.25f);
        }
        live_ = std::make_unique<Live>(physics,state,initial,speed,spin);
        slip_ = {};
    }
    live_->intent = input;
    if (input.toggleProne) live_->prone = !live_->prone;
    return true;
}

void PlayerFall::prepare(PhysicsScene& scene) {
    if (!live_) return;
    auto& l = *live_;
    l.rigs.prepareScenePhysics(l.handle,scene);
    if (!l.touchdown) l.measureDescent();
    const float goal = l.intent.curl ? 1.f : 0.f;
    const float step = PhysicsWorld::fixedStepSeconds/.24f;
    const float next = l.curl + std::clamp(goal-l.curl,-step,step);
    if (l.curl!=next || !l.initialized) {
        l.curl = next;
        const auto target = playerFallPose({0,.89f,0},90,0,0,l.curl);
        l.rigs.driveFreePose(l.handle,playerSkeleton(target.parts),l.curl);
        l.initialized = true;
    }
}

void PlayerFall::finish(float dt, FPSController& player, PlayerVitals& vitals, const CollisionWorld& world) {
    if (!live_) return;
    auto& l = *live_;
    // Hit points and velocities refer to the start of the physics step.
    l.impacts(dt,vitals);
    const auto transforms = l.rigs.bodyTransforms(l.handle);
    for (std::size_t i=0; i<transforms.size(); ++i) l.current.parts[i] = transforms[i]*l.binding[i];
    l.speed = xyz(b3Body_GetLinearVelocity(l.bodies[0]));
    const auto eye = l.current.eye();
    player.restSeated(dt,world.water().immersion(eye-up*PlayerWater::mouthBelowEye)>0);
    vitals.drown(player.drowningDamage());
    player.setMovementHealth(vitals.healthState());
    // Supply the existing low player proxy to AI and attack queries. Physical
    // motion itself belongs exclusively to Box3D until a safe handoff.
    auto state = player.movementState();
    state.stance = state.takeoffStance = PlayerStance::Prone;
    state.grounded = false;
    state.proneRequested = l.prone;
    state.posture = 2;
    state.lean = 0;
    state.groundNormal = up;
    state.bodyYawDegrees = l.intent.yawDegrees;
    state.feet = eye-up*player.config().proneEyeHeight;
    state.horizontalVelocity = planar(l.speed);
    state.verticalVelocity = l.speed.y;
    player.restoreMovement(state);

    const auto hips = l.rigs.pelvisPosition(l.handle);
    // Deep water supports a swimmer without a walkable floor. Preserve
    // momentum and breath when returning control to the swimming controller.
    if (!l.touchdown && !l.intent.curl && vitals.health()>0 && world.water().immersion(hips)>0) {
        const auto& cfg = player.config();
        const auto feet = eye - up*(cfg.crouchHeight-cfg.height+cfg.eyeHeight);
        if (world.water().immersion(feet) > .3f*cfg.height &&
            world.contacts(feet,cfg.radius,cfg.crouchHeight,0,0,ContactPolicy::player).empty()) {
            state.water.swimming = true;
            state.feet = feet;
            state.stance = state.takeoffStance = PlayerStance::Crouched;
            state.posture = 1;
            state.proneRequested = false;
            player.restoreMovement(state);
            reset();
            return;
        }
    }
    const auto floor = world.walkingGroundAt(hips.x,hips.z,hips.y-1.1f,hips.y+.04f);
    const vec3 anchor(hips.x,floor ? floor->height : hips.y,hips.z);
    const auto support = surfaceVelocity(world,anchor);
    bool stable = floor && floor->normal.y >= .707f && !l.touchdown && !l.intent.curl && vitals.health()>0;
    for (int i : {0,1}) {
        stable &= glm::distance(xyz(b3Body_GetLinearVelocity(l.bodies[i])),support)<.38f &&
                  glm::length(xyz(b3Body_GetAngularVelocity(l.bodies[i])))<1.3f;
    }
    if (stable) l.quiet += dt;
    else l.quiet = l.rising = 0;
    if (l.quiet < .22f) return;
    auto candidate = player;
    if (!candidate.recoverFromFall(anchor,l.intent.yawDegrees,l.intent.crouch,l.prone,world)) {
        l.quiet = l.rising = 0;
        return;
    }
    l.rising += dt;
    const float t = glm::smoothstep(0.f,.44f,l.rising);
    l.current = interpolatePhysicalPose(l.current,stancePose(candidate.movementState()),t);
    if (t >= 1) {
        player = std::move(candidate);
        reset();
    }
}
}
