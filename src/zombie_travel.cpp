#include "zombie_travel.hpp"
#include "zombie_navigation.hpp"
#include "zombie_crowd.hpp"
#include "collision_world.hpp"
#include "zombie_update_profile.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
constexpr float speed=1.2f, period=.1f, radius=ZombieCrowd::bodyRadius, height=ZombieCrowd::bodyHeight;
constexpr float minNormalY=.70710678f;
using CrowdMotion=TravelerPlan::CrowdMotion;
float distance(glm::vec3 a,glm::vec3 b) { return glm::length(glm::vec2(a.x-b.x,a.z-b.z)); }

std::optional<glm::vec3> terrainFeet(glm::vec3 target,glm::vec3 start,const CollisionWorld& world,
                                     WalkingGroundCache& ground) {
    const auto hit=world.walkingGroundAt(target.x,target.z,std::numeric_limits<float>::lowest(),start.y+zombieStepHeight,&ground);
    if (!hit || !hit->terrain || hit->normal.y<minNormalY || start.y-hit->height>zombieStepHeight)
        return std::nullopt; // The full capsule solver decides when the feet clear a ledge.
    target.y=hit->height;
    return target;
}

void seedFallbackNavigation(TravelerPlan& plan,const ZombieNavigation& navigation,std::size_t id,
                            glm::vec2 velocity,glm::vec2 target,float seconds) {
    plan.fallbackVelocity=velocity;
    plan.fallbackTarget=target;
    plan.fallbackNavigationSeconds=seconds;
    plan.commandPath=navigation.pathFor(id);
}

void refreshFallbackNavigation(TravelerPlan& plan,ZombieNavigation& navigation,std::size_t id,
                               glm::vec3 feet,float frameSeconds,const CollisionWorld& world,bool frameSized=false) {
    frameSized=frameSized || plan.fallbackFrameSized;
    float duration=frameSized?frameSeconds:period;
    auto velocity=navigation.follow(id,feet,speed,duration,world);
    // Float portal corners can admit a frame-sized step while rejecting the
    // longer sample. Such recovery commands expire after that short step.
    if (!frameSized && velocity==glm::vec2(0)) {
        plan.fallbackFrameSized=true;
        duration=frameSeconds;
        velocity=navigation.follow(id,feet,speed,duration,world);
    }
    const auto target=glm::vec2(feet.x,feet.z)+velocity*duration;
    seedFallbackNavigation(plan,navigation,id,velocity,target,velocity==glm::vec2(0)?period:duration);
}

// A blocked command loses that part of its time budget. Even after a slide,
// it cannot overrun its sampled corner or catch up the lost distance.
glm::vec3 commandStep(glm::vec3 feet,glm::vec2 velocity,glm::vec2 target,float seconds) {
    const auto start=glm::vec2(feet.x,feet.z);
    const auto offset=target-start;
    // Finish representable corners within one frame, including a one-ULP gap.
    if (glm::length(offset)<=speed*seconds) return {target.x,feet.y,target.y};
    const float magnitude=glm::length(velocity);
    if (magnitude==0) return feet;
    const auto direction=velocity/magnitude;
    const float ahead=std::max(0.f,glm::dot(offset,direction));
    const float travel=std::min(std::min(speed,magnitude)*seconds,ahead);
    return feet+glm::vec3(direction.x*travel,0,direction.y*travel);
}

zombie_profile::TravelerFailure trySegmentStep(std::size_t id,glm::vec3 feet,float slice,
    const CollisionWorld& world,ZombieNavigation& navigation,ZombieCrowd& crowd,
    WalkingGroundCache& ground,ContactCandidates& contacts,TravelerPlan& plan,glm::vec3& accepted) {
    using Failure=zombie_profile::TravelerFailure;
    const auto onTerrain=[&](glm::vec3 point) -> std::optional<glm::vec3> {
        const auto hit=terrainFeet(point,feet,world,ground);
        if (!hit || hit->y<std::min(plan.startHeight,plan.target.y)-.001f ||
            hit->y>std::max(plan.startHeight,plan.target.y)+.001f) return std::nullopt;
        return hit;
    };

    std::size_t checks=0;
    bool sweptAtFeetHeight=false;
    auto desired=plan.target;
    if (plan.crowdMotion!=CrowdMotion::straight || slice<plan.remaining) {
        desired=plan.crowdMotion==CrowdMotion::straight ? feet+(plan.target-feet)*(slice/plan.remaining)
                  : commandStep(feet,plan.velocity,{plan.target.x,plan.target.z},slice);
        if (plan.crowdMotion==CrowdMotion::waiting && desired!=feet) {
            // Test if the queue still holds at the current height. Waiting
            // publishes the identical, already grounded and covered position.
            accepted=crowd.constrainFrom(id,feet,desired,checks);
            if (accepted==feet) {
                // Replacing static or streamed support resets the plan via
                // worldId. A new live obstacle still needs physical resolution.
                if (!world.simpleTravelerClear(feet,feet,radius,height,contacts)) return Failure::crowdCorrection;
                if (zombie_profile::activeProfile) ++zombie_profile::activeProfile->travelerCrowdStops;
                return Failure::count;
            }
            sweptAtFeetHeight=true;
        }
        const auto hit=onTerrain(desired);
        if (!hit) return Failure::sliceSupport;
        desired=*hit;
    }
    if (!sweptAtFeetHeight || feet.y!=desired.y) accepted=crowd.constrainFrom(id,feet,desired,checks);
    const bool corrected=accepted.x!=desired.x || accepted.z!=desired.z;
    if (corrected) {
        const bool stopped=accepted.x==feet.x && accepted.z==feet.z;
        const auto hit=onTerrain(accepted);
        if (!hit || (stopped && std::abs(hit->y-feet.y)>.001f)) return Failure::crowdCorrection;
        accepted=stopped?feet:*hit;
        // A slide can bend around a neighbor. Check the published straight
        // chord and its actual vertical extent within the same neighbor budget.
        if (!stopped && crowd.constrainFrom(id,feet,accepted,checks)!=accepted) return Failure::crowdCorrection;
        plan.crowdMotion=stopped?CrowdMotion::waiting:CrowdMotion::adjusted;
        plan.commandPath=navigation.pathFor(id);
    } else if (plan.crowdMotion==CrowdMotion::waiting && accepted!=feet) {
        plan.crowdMotion=CrowdMotion::adjusted;
    }
    // The original sweep no longer covers the rest of an adjusted command.
    if (plan.crowdMotion!=CrowdMotion::straight && !world.simpleTravelerClear(feet,accepted,radius,height,contacts))
        return Failure::crowdCorrection;
    if (!navigation.movementClear(id,feet,accepted)) return Failure::sliceCoverage;
    if (corrected && zombie_profile::activeProfile) {
        if (accepted==feet) ++zombie_profile::activeProfile->travelerCrowdStops;
        else ++zombie_profile::activeProfile->travelerCrowdSlides;
    }
    return Failure::count;
}

TravelerMovement cachedFallbackStep(std::size_t id,glm::vec3 start,float seconds,const CollisionWorld& world,
    ZombieNavigation& navigation,ZombieCrowd& crowd,WalkingGroundCache& ground,ContactCandidates& contacts,
    TravelerPlan& plan) {
    TravelerMovement result{{start},glm::vec2(0)};
    float left=seconds;
    std::size_t crowdChecks=0;
    while (left>1e-7f) {
        const auto feet=result.movement.feet;
        if (plan.fallbackNavigationSeconds<=1e-7f || plan.commandPath!=navigation.pathFor(id))
            refreshFallbackNavigation(plan,navigation,id,feet,left,world);
        bool accepted=false;
        for (int attempt=0;attempt<2;++attempt) {
            if (attempt) refreshFallbackNavigation(plan,navigation,id,feet,left,world,true);
            const float slice=std::min(left,plan.fallbackNavigationSeconds);
            const auto desired=commandStep(feet,plan.fallbackVelocity,plan.fallbackTarget,slice);
            auto movement=moveZombieBody(feet,desired,world,&crowd,id,&ground,&contacts,&crowdChecks);
            if (!navigation.movementClear(id,feet,movement.feet)) {
                plan.fallbackNavigationSeconds=0;
                plan.fallbackFrameSized=true;
                continue;
            }
            // Two individually covered legs do not prove their published
            // start-to-final chord safe when a sample expires near a corner.
            if (feet!=start && !navigation.movementClear(id,start,movement.feet)) {
                plan.fallbackNavigationSeconds=0;
                return result;
            }
            result.movement.feet=movement.feet;
            result.movement.travel+=movement.travel;
            result.velocity+=plan.fallbackVelocity*(slice/seconds);
            if (movement.overDrop) {
                result.movement.overDrop = true;
                return result;
            }
            plan.fallbackNavigationSeconds=std::max(0.f,plan.fallbackNavigationSeconds-slice);
            left-=slice;
            accepted=true;
            break;
        }
        if (!accepted) {
            // Like fullStep, retain the intended direction when the physical
            // slide leaves the mesh and the entire frame has to be rejected.
            if (left==seconds) result.velocity=plan.fallbackVelocity;
            break;
        }
    }
    return result;
}

TravelerMovement fullStep(std::size_t id,glm::vec3 start,float seconds,const CollisionWorld& world,
    ZombieNavigation& navigation,ZombieCrowd& crowd,WalkingGroundCache& ground,ContactCandidates& contacts,
    zombie_profile::TravelerSolver reason,TravelerPlan* plan=nullptr) {
    auto* profile=zombie_profile::activeProfile;
    zombie_profile::PhaseTimer phase(&zombie_profile::Profile::travelerFullSeconds);
    const auto coverageBefore=profile?profile->stages[std::size_t(zombie_profile::Stage::coverage)].seconds:0;
    if (profile) ++profile->travelerSolverSteps[std::size_t(reason)];
    TravelerMovement result;
    if (plan) result=cachedFallbackStep(id,start,seconds,world,navigation,crowd,ground,contacts,*plan);
    else {
        result.velocity=navigation.follow(id,start,speed,seconds,world);
        const auto desired=start+glm::vec3(result.velocity.x*seconds,0,result.velocity.y*seconds);
        result.movement=moveZombieBody(start,desired,world,&crowd,id,&ground,&contacts);
        if (!navigation.movementClear(id,start,result.movement.feet)) result.movement={start};
    }
    if (profile) profile->travelerFullCoverageSeconds+=profile->stages[std::size_t(zombie_profile::Stage::coverage)].seconds-coverageBefore;
    return result;
}

TravelerMovement followSegment(std::size_t id,glm::vec3 start,float seconds,
    const CollisionWorld& world,ZombieNavigation& navigation,ZombieCrowd& crowd,
    WalkingGroundCache& ground,ContactCandidates& contacts,TravelerPlan& plan,
    bool distant) {
    if (!distant) {
        if (plan.distant) plan={};
        return fullStep(id,start,seconds,world,navigation,crowd,ground,contacts,zombie_profile::TravelerSolver::direct);
    }
    const auto worldId=world.identity();
    if (plan.worldId!=worldId || (plan.distant && plan.lastFeet!=start)) plan={};
    plan.worldId=worldId;
    plan.lastFeet=start;
    if (!plan.distant) {
        plan={}; plan.distant=true;plan.worldId=worldId;plan.lastFeet=start;
    }
    if (plan.crowdMotion!=CrowdMotion::straight && plan.commandPath!=navigation.pathFor(id)) plan.remaining=0;
    plan.fallbackSeconds=std::max(0.f,plan.fallbackSeconds-seconds);
    if (plan.fallbackSeconds>0) {
        const auto step=fullStep(id,start,seconds,world,navigation,crowd,ground,contacts,zombie_profile::TravelerSolver::cooldown,&plan);
        plan.lastFeet=step.movement.feet;
        return step;
    }
    TravelerMovement result{{start},glm::vec2(0)};
    float left=seconds;
    while (left>1e-7f) {
        const auto feet=result.movement.feet;
        if (plan.remaining<=1e-7f) {
            zombie_profile::Timer timer(zombie_profile::Stage::travelerPlanning);
            if (zombie_profile::activeProfile) ++zombie_profile::activeProfile->travelerPlans;
            // Stable phase on the first plan; subsequent plans use a full 100ms.
            const float duration=plan.phased?period:.05f+.05f*float((id*2654435761ull)%997)/997.f;
            plan.phased=true;
            plan.velocity=navigation.follow(id,feet,speed,duration,world);
            const auto desired=feet+glm::vec3(plan.velocity.x*duration,0,plan.velocity.y*duration);
            // A rejected long navigation step can return zero even though the
            // ordinary frame step is valid. Do not cache a stationary segment.
            std::optional<glm::vec3> target;
            using Failure=zombie_profile::TravelerFailure;
            auto failure=Failure::count;
            if(desired.x!=feet.x || desired.z!=feet.z) {
                target=terrainFeet(desired,feet,world,ground);
                if (!target) failure=Failure::targetSupport;
                else if (!world.simpleTravelerClear(feet,*target,radius,height,contacts)) failure=Failure::sceneClearance;
                else if (!navigation.movementClear(id,feet,*target)) failure=Failure::targetCoverage;
            } else failure=Failure::zeroVelocity;
            if (failure!=Failure::count) {
                plan.fallbackNavigationSeconds=0;
                plan.fallbackFrameSized=failure==Failure::zeroVelocity || failure==Failure::targetCoverage;
                if (failure!=Failure::zeroVelocity && failure!=Failure::targetCoverage)
                    seedFallbackNavigation(plan,navigation,id,plan.velocity,{desired.x,desired.z},duration);
                plan.remaining=0;plan.fallbackSeconds=.25f;
                if (zombie_profile::activeProfile) {
                    ++zombie_profile::activeProfile->travelerFailures[std::size_t(failure)];
                    ++zombie_profile::activeProfile->travelerFallbacks;
                }
                const auto fallback=fullStep(id,feet,left,world,navigation,crowd,ground,contacts,zombie_profile::TravelerSolver::fallback,&plan);
                if(feet!=start && !navigation.movementClear(id,start,fallback.movement.feet)) break;
                result.movement.travel+=fallback.movement.travel;
                result.movement.feet=fallback.movement.feet;
                result.movement.overDrop=fallback.movement.overDrop;
                result.velocity+=fallback.velocity*(left/seconds);
                break;
            }
            plan.target=*target;plan.remaining=duration;plan.startHeight=feet.y;
            plan.crowdMotion=CrowdMotion::straight;
            plan.fallbackFrameSized=false;
        }
        const float slice=std::min(left,plan.remaining);
        glm::vec3 accepted;
        using Failure=zombie_profile::TravelerFailure;
        const auto failure=trySegmentStep(id,feet,slice,world,navigation,crowd,ground,contacts,plan,accepted);
        if (failure!=Failure::count) {
            plan.fallbackNavigationSeconds=0;
            plan.fallbackFrameSized=failure==Failure::sliceCoverage;
            if (failure!=Failure::sliceCoverage)
                seedFallbackNavigation(plan,navigation,id,plan.velocity,{plan.target.x,plan.target.z},plan.remaining);
            plan.remaining=0;plan.fallbackSeconds=.25f;
            if (zombie_profile::activeProfile) {
                ++zombie_profile::activeProfile->travelerFailures[std::size_t(failure)];
                ++zombie_profile::activeProfile->travelerFallbacks;
            }
            const auto fallback=fullStep(id,feet,left,world,navigation,crowd,ground,contacts,zombie_profile::TravelerSolver::fallback,&plan);
            if(feet!=start && !navigation.movementClear(id,start,fallback.movement.feet)) break;
            result.movement.travel+=fallback.movement.travel;
            result.movement.feet=fallback.movement.feet;
            result.movement.overDrop=fallback.movement.overDrop;
            result.velocity+=fallback.velocity*(left/seconds);
            break;
        }
        if(feet!=start && !navigation.movementClear(id,start,accepted)) break;
        result.movement.travel+=distance(feet,accepted);
        result.movement.feet=accepted;
        result.velocity+=plan.velocity*(slice/seconds);
        plan.remaining-=slice;
        left-=slice;
        if (zombie_profile::activeProfile) ++zombie_profile::activeProfile->travelerInterpolations;
    }
    plan.lastFeet=result.movement.feet;
    return result;
}

// A persistent standstill can be a pair meeting head-on, or a foot
// sliding along a low edge outside the covered side of a turn. Probe only
// after the short wait has elapsed. The stored leg supplies the heading
// even when avoidance has reduced or reversed the current velocity.
std::optional<glm::vec2> localBypass(std::size_t id,glm::vec3 feet,const CollisionWorld& world,
                                     const ZombieNavigation& navigation,ZombieCrowd& crowd) {
    const auto offset=navigation.waypointOffset(id,feet);
    const float gap=glm::length(offset);
    if (gap<.15f) return {};
    const auto forward=glm::vec3(offset.x,0,offset.y)/gap;
    const auto lateral=glm::vec3(forward.z,0,-forward.x);
    std::size_t checks=0;
    const auto ahead=feet+forward*.3f;
    const bool crowded=crowd.constrainFrom(id,feet,ahead,checks)!=ahead;
    if (!crowded) {
        struct LowEdge { float top; bool found=false; } edge{feet.y+.3f};
        world.visitContacts(feet,radius,height,.04f,zombieWallClearanceMeters,{&edge,[](void* context,const Contact& c) {
            auto& edge=*static_cast<LowEdge*>(context);
            edge.found=c.normal.y>.1f && c.normal.y<.85f && c.point.y<=edge.top;
            return !edge.found;
        }},nullptr,ContactPolicy::zombieEnvironment);
        if (!edge.found) return {};
    }

    // Opposing walkers both keep to the same side relative to their heading.
    // Back out at an angle if another body or a trunk blocks both sides.
    for (const float along : {0.f,-.6f}) for (const float side : {1.f,-1.f}) {
        if (checks>=ZombieCrowd::neighborBudget) return {};
        const auto dir=glm::normalize(lateral*side+forward*along);
        const auto target=feet+dir*(crowded ? 1.35f : .8f);
        if (!navigation.segmentClear(feet,target) || crowd.constrainFrom(id,feet,target,checks)!=target) continue;
        const auto probe=moveZombieBody(feet,target,world);
        if (distance(probe.feet,target)>.1f) continue;
        const auto ground=world.walkingGroundAt(target.x,target.z,probe.feet.y-.3f,probe.feet.y+.01f);
        if (!ground || ground->normal.y<minNormalY) continue;
        return glm::vec2(target.x,target.z);
    }
    return {};
}

// The navmesh can pass below the side rail of a raised landing. Look for
// the end of a short static obstruction at the upper capsule center. Rays
// only suggest a direction. The ordinary solver still owns every step.
std::optional<glm::vec2> sidestep(glm::vec3 feet,glm::vec2 velocity,const CollisionWorld& world,
                                  const ZombieNavigation& navigation) {
    const auto head=feet+glm::vec3(0,height-radius,0);
    const auto ahead=glm::normalize(glm::vec3(velocity.x,0,velocity.y));
    const auto hit=world.staticSurface(head,head+ahead*.5f);
    if (!hit || hit->terrain || glm::dot(hit->normal,ahead)>-.95f) return {};
    const auto along=glm::normalize(glm::cross(hit->normal,glm::vec3(0,1,0)));
    for (float side : {1.f,-1.f}) {
        // Leave body clearance past the end before turning back onto the leg.
        const auto turn=head+along*(side*1.6f);
        const auto inner=turn-along*(side*(radius+zombieWallClearanceMeters));
        if (world.staticSurface(head,turn) || world.staticSurface(inner,inner+ahead) ||
            world.staticSurface(turn,turn+ahead)) continue;
        if (navigation.segmentClear(head,turn) && navigation.segmentClear(turn,turn+ahead))
            return glm::vec2(turn.x,turn.z);
    }
    return {};
}
} // namespace

TravelerMovement moveScenarioTraveler(std::size_t id,glm::vec3 start,float seconds,
    const CollisionWorld& world,ZombieNavigation& navigation,ZombieCrowd& crowd,
    WalkingGroundCache& ground,ContactCandidates& contacts,TravelerPlan& plan,
    bool distant) {
    if (seconds<=0 || !std::isfinite(seconds)) return {{start},glm::vec2(0)};
    const bool reduced=distant && seconds<=.05f;
    if (plan.sidestepSeconds>0) {
        const auto delta=plan.recoveryPoint-glm::vec2(start.x,start.z);
        const float gap=glm::length(delta);
        if (gap>.01f && plan.distant==reduced && plan.worldId==world.identity() && plan.lastFeet==start &&
            plan.commandPath==navigation.pathFor(id)) {
            const auto v=delta*(std::min(speed,gap/seconds)/gap);
            const auto target=start+glm::vec3(v.x,0,v.y)*seconds;
            auto move=moveZombieBody(start,target,world,&crowd,id,&ground,&contacts);
            if (!navigation.movementClear(id,start,move.feet)) move={start};
            plan.sidestepSeconds-=seconds;
            if (plan.trunkSide) {
                plan.blockedSeconds=move.travel<.1f*seconds ? plan.blockedSeconds+seconds : 0;
                if (plan.blockedSeconds>=.35f) {
                    int other=-plan.trunkSide;
                    if (navigation.trunkBypass(id,move.feet,world,other,plan.recoveryPoint))
                        plan.sidestepSeconds=1.6f;
                    else plan.sidestepSeconds=0;
                    plan.trunkSide=0;
                    plan.blockedSeconds=0;
                }
            }
            if (plan.trunkSide && glm::distance(plan.recoveryPoint,glm::vec2(move.feet.x,move.feet.z))<=.01f) {
                int side=plan.trunkSide;
                if (!navigation.trunkBypass(id,move.feet,world,side,plan.recoveryPoint)) plan={};
            }
            if (plan.sidestepSeconds<=0) plan={};
            else plan.lastFeet=move.feet;
            return {move,v};
        }
        plan={};
    }
    const auto step=followSegment(id,start,seconds,world,navigation,crowd,ground,contacts,plan,reduced);
    // A brief shuffle can reach walking speed while making no net progress.
    // Once slowed, measure displacement from the start of the wait.
    const bool slow=step.movement.travel<=.2f*seconds;
    if (plan.blockedSeconds==0) {
        if (!slow) return step;
        plan.recoveryPoint={start.x,start.z};
    }
    const bool waiting=plan.crowdMotion==CrowdMotion::waiting;
    const auto feet=step.movement.feet;
    if (glm::distance(plan.recoveryPoint,glm::vec2(feet.x,feet.z))>.075f) {
        plan.blockedSeconds=0;
    } else if ((plan.blockedSeconds+=seconds)>=(waiting ? 1.5f : .75f) && slow) {
        plan.blockedSeconds=0;
        auto target=localBypass(id,feet,world,navigation,crowd);
        if (!target && !waiting && glm::dot(step.velocity,step.velocity)>=.25f)
            target=sidestep(feet,step.velocity,world,navigation);
        int side=0;
        glm::vec2 tangent;
        if (!target && navigation.trunkBypass(id,feet,world,side,tangent)) target=tangent;
        if (target) {
            plan={};
            plan.distant=reduced;
            plan.trunkSide=static_cast<std::int8_t>(side);
            plan.recoveryPoint=*target;
            plan.sidestepSeconds=side ? 3.2f : 1.6f;
            plan.lastFeet=feet;
            plan.worldId=world.identity();
            plan.commandPath=navigation.pathFor(id);
        }
    }
    return step;
}
} // namespace viewer
