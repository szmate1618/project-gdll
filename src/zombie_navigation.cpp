#include "zombie_update_profile.hpp"
#include "zombie_navigation.hpp"
#include "collision_world.hpp"
#include "file_fingerprint.hpp"
#include "zombie_navmesh_paths.hpp"
#include "zombie_path_follow.hpp"
#include "zombie_steering.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace viewer {
namespace {
glm::vec2 horizontal(glm::vec3 p) { return {p.x,p.z}; }
navmesh_path::Point point(glm::vec2 p) { return {p.x,p.y}; }
bool finite(glm::vec2 p) { return std::isfinite(p.x)&&std::isfinite(p.y); }
bool finite(glm::vec3 p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
std::uint32_t slots(std::size_t population) {
    if (population>std::numeric_limits<std::uint32_t>::max()/4)
        throw std::invalid_argument("Zombie navigation population exceeds path metadata capacity");
    return static_cast<std::uint32_t>(std::max<std::size_t>(1,population));
}
// Choose a representable point around a portal corner whose complete incoming
// and outgoing connections are covered. Never widen mesh boundary tolerances.
glm::vec2 roundedConnection(const navmesh_path::Mesh& mesh,navmesh_path::Point anchor,
                            navmesh_path::Point following,glm::vec2 position,float speed,float dt,float reach) {
    const glm::vec2 target{float(anchor.x),float(anchor.z)};
    const float precision=4*std::numeric_limits<float>::epsilon()*std::max({1.f,std::abs(position.x),std::abs(position.y)});
    if(glm::length(target-position)>std::max(reach,speed*dt+precision)) return {0,0};
    std::array<float,5> xs{},zs{};xs[2]=target.x;zs[2]=target.y;
    for(int i=1;i>=0;--i) {xs[i]=std::nextafter(xs[i+1],-std::numeric_limits<float>::infinity());zs[i]=std::nextafter(zs[i+1],-std::numeric_limits<float>::infinity());}
    for(int i=3;i<5;++i) {xs[i]=std::nextafter(xs[i-1],std::numeric_limits<float>::infinity());zs[i]=std::nextafter(zs[i-1],std::numeric_limits<float>::infinity());}
    float best=std::numeric_limits<float>::max();glm::vec2 velocity{0};
    const auto consider = [&](glm::vec2 candidate) {
        const auto offset = candidate-position;
        const float gap = glm::length(offset);
        if (gap<=1e-5f || gap>=best || !mesh.segmentClear(point(position),point(candidate)) ||
            !mesh.segmentClear(point(candidate),following)) return;
        const auto approach=offset*(std::min(speed,gap/dt)/gap);
        if (!mesh.segmentClear(point(position),point(position+approach*dt))) return;
        best=gap;
        velocity=approach;
    };
    for (float x : xs) for (float z : zs) consider({x,z});
    // A tangent exit can require a larger offset on one axis than two
    // adjacent floats allow. Try nearby connections before declaring a stall.
    for (const float radius : {.002f, .01f, .04f}) {
        if (best < std::numeric_limits<float>::max()) break;
        for (int x=-1; x<=1; ++x) for (int z=-1; z<=1; ++z)
            if (x || z) consider(target + glm::vec2(x,z)*radius);
    }
    return velocity;
}

glm::vec2 recoverPathVelocity(const navmesh_path::Mesh& mesh,steering::PathSection path,
                              std::size_t segment,glm::vec2 position,float speed,float dt) {
    const auto corner=segment+1;
    if(corner>=path.size) return {0,0};
    if(corner+1<path.size) {
        const auto v=roundedConnection(mesh,path[corner],path[corner+1],position,speed,dt,.15f);
        if(glm::dot(v,v)>0) return v;
    }
    // Avoidance or float interpolation may leave the previously visible path
    // segment. Reconnect locally to that same stored segment, without a search.
    // Near a corner, returning to the incoming line can alternate between
    // adjacent floats forever. Corner recovery owns that neighborhood.
    if(std::hypot(path[corner].x-position.x,path[corner].z-position.y)<=.15) return {0,0};
    const auto a=path[segment],b=path[corner];
    const double dx=b.x-a.x,dz=b.z-a.z,length=dx*dx+dz*dz;
    if(length<=0) return {0,0};
    const double t=std::clamp(((position.x-a.x)*dx+(position.y-a.z)*dz)/length,0.,1.);
    const double px=a.x+dx*t,pz=a.z+dz*t;
    const double lateralSquared=(px-position.x)*(px-position.x)+(pz-position.y)*(pz-position.y);
    const double step=double(speed)*dt;
    // Reconnect ahead of the projection when possible; choosing the nearest
    // neighboring float alone can walk backward along a boundary indefinitely.
    const double ahead=std::sqrt(std::max(0.,step*step-lateralSquared));
    const double forward=std::min(1.,t+ahead/std::sqrt(length));
    // A body pushed sideways can lose sight of the next corner by more
    // than the waypoint arrival radius. Stay within the local movement
    // allowance and walk back to the stored leg at ordinary speed.
    return roundedConnection(mesh,{a.x+dx*forward,a.z+dz*forward},b,position,speed,dt,.5f);
}

void validateMesh(const navmesh_path::Mesh& mesh) {
    if (mesh.polygons().empty() || mesh.radius()<.3 || mesh.clearance()<.002 ||
        mesh.buildingExtra()<.05 || mesh.numericMargin()<0)
        throw std::invalid_argument("Zombie navmesh must cover radius0.30, skin0.002 and building extra0.05m");
    for (const auto& polygon:mesh.polygons())
        if (polygon.edgeCount>4) throw std::invalid_argument("Zombie navigation requires at most four vertices per region");
}
}

struct ZombieNavigation::Impl {
    struct State {
        steering::FollowState follow;
        navmesh_path::PathId path=navmesh_path::invalidPath;
        std::uint32_t firstWaypoint=0, lastWaypoint=0;
        TrunkCandidates trunkCandidates;
        glm::vec2 velocity{0}, plannedGoal{0}, lastPosition{0};
        std::uint32_t goalPolygon=navmesh_path::noPolygon, currentPolygon=navmesh_path::noPolygon;
        glm::vec2 checkedStart{0}, checkedEnd{0};
        struct CoverageRegion {
            navmesh_path::Point minimum{}, maximum{};
            std::uint32_t polygon=navmesh_path::noPolygon;
            bool valid=false;
            bool contains(navmesh_path::Point p) const {
                return valid && p.x>=minimum.x && p.x<=maximum.x && p.z>=minimum.z && p.z<=maximum.z;
            }
        } coverage;
        bool hasPlan=false, recorded=false, checkedMovement=false;
    };
    struct Recovery {
        glm::vec2 position{0},velocity{0};
        float speed=0,seconds=0;
        std::size_t segment=0;
        bool valid=false;
    };
    std::shared_ptr<const navmesh_path::Mesh> meshOwner;
    const navmesh_path::Mesh& mesh;
    navmesh_path::PathManager paths;
    steering::Controller controller;
    std::vector<State> states;
    std::vector<Recovery> recovery;
    std::vector<NearbyTrunk> trunks;
    std::vector<steering::Obstacle> obstacles;
    ZombieNavigationStats stats;
    navmesh_path::Status status=navmesh_path::Status::noPath;
    std::string meshHash;

    Impl(std::shared_ptr<const navmesh_path::Mesh> source,std::size_t population,std::size_t trunkCapacity)
        :meshOwner(std::move(source)),mesh(*meshOwner),paths(mesh,slots(population),50'000,8.0),
         controller({},trunkCapacity),states(population),recovery(population),trunks(trunkCapacity),obstacles(trunkCapacity) {
        validateMesh(mesh);
        if (!trunkCapacity) throw std::invalid_argument("Zombie navigation needs a positive trunk capacity");
    }
    bool covered(State& state,navmesh_path::Point from,navmesh_path::Point to) {
        auto& region=state.coverage;
        // A rectangle is convex. Its four certified corners prove coverage of
        // every segment inside it, including small steering/crowd deviations.
        if (region.contains(from) && region.contains(to)) {
            ++stats.coverageRegionReuses;
            return true;
        }
        if (!mesh.segmentClear(from,to,nullptr,&state.currentPolygon)) return false;
        const double dx=to.x-from.x,dz=to.z-from.z,length=std::hypot(dx,dz);
        if (length<=0) return true;
        // Prefer 60 cm ahead; near a polygon edge certify only the short step.
        // This predicts no movement and changes neither speed nor steering.
        for (const double reach:{std::max(.6,length),length}) {
            const navmesh_path::Point ahead{from.x+dx*(reach/length),from.z+dz*(reach/length)};
            const navmesh_path::Point minimum{std::min(from.x,ahead.x)-.02,std::min(from.z,ahead.z)-.02};
            const navmesh_path::Point maximum{std::max(from.x,ahead.x)+.02,std::max(from.z,ahead.z)+.02};
            const auto polygon=state.currentPolygon;
            if (mesh.containsPoint(polygon,minimum) && mesh.containsPoint(polygon,maximum) &&
                mesh.containsPoint(polygon,{minimum.x,maximum.z}) &&
                mesh.containsPoint(polygon,{maximum.x,minimum.z})) {
                region={minimum,maximum,polygon,true};
                ++stats.coverageRegionBuilds;
                break;
            }
        }
        return true;
    }
    steering::PathSection activeLeg(const State& state) const {
        const auto path = paths.view(state.path);
        const auto first = std::min(state.firstWaypoint, state.lastWaypoint);
        const auto last = std::max(state.firstWaypoint, state.lastWaypoint);
        if (last >= path.size) return {};
        return {path.points + first, last - first + 1, state.firstWaypoint > state.lastWaypoint};
    }
    void release(std::size_t id) {
        paths.releaseZombie(id);
        states[id].hasPlan=false;
        states[id].path=navmesh_path::invalidPath;
        states[id].goalPolygon=navmesh_path::noPolygon;
        states[id].checkedMovement=false;
        states[id].coverage.valid=false;
        states[id].follow={};
        recovery[id].valid=false;
        states[id].velocity={0,0};
    }
};

ZombieNavigation::ZombieNavigation(navmesh_path::Mesh mesh,std::size_t population,std::size_t trunkCapacity)
    :ZombieNavigation(std::make_shared<const navmesh_path::Mesh>(std::move(mesh)),population,trunkCapacity) {}
ZombieNavigation::ZombieNavigation(std::shared_ptr<const navmesh_path::Mesh> mesh,std::size_t population,std::size_t trunkCapacity) {
    if (!mesh) throw std::invalid_argument("Navigation mesh is required");
    impl_ = std::make_unique<Impl>(std::move(mesh),population,trunkCapacity);
}
ZombieNavigation::ZombieNavigation(const std::filesystem::path& path,std::size_t population)
    :ZombieNavigation(navmesh_path::Mesh::load(path.string()),population) {
    impl_->meshHash=fileSha256(path);
}
ZombieNavigation::~ZombieNavigation()=default;

bool ZombieNavigation::plan(std::size_t id,glm::vec3 feet,glm::vec3 target) {
    if (tryPlan(id,feet,target)) return true;
    impl_->release(id);
    return false;
}

bool ZombieNavigation::tryPlan(std::size_t id,glm::vec3 feet,glm::vec3 target) {
    return tryPlanFirstLeg(id,feet,target,false);
}

bool ZombieNavigation::tryPlanFirstLeg(std::size_t id,glm::vec3 feet,glm::vec3 target,bool extendable) {
    auto& p=*impl_;
    if (id>=p.states.size()) throw std::out_of_range("Invalid zombie navigation ID");
    if (!finite(feet) || !finite(target)) {
        p.status=navmesh_path::Status::blockedEndpoint;
        return false;
    }
    const auto position=horizontal(feet),goal=horizontal(target);
    const auto startPolygon=p.mesh.locate(point(position)),goalPolygon=p.mesh.locate(point(goal));
    if (startPolygon==navmesh_path::noPolygon || goalPolygon==navmesh_path::noPolygon) {
        p.status=navmesh_path::Status::blockedEndpoint;
        return false;
    }
    if (p.mesh.component(startPolygon)!=p.mesh.component(goalPolygon)) {
        p.status=navmesh_path::Status::noPath;
        return false;
    }
    ++p.stats.requests;
    const auto path=p.paths.request(id,point(position),point(goal),extendable);
    p.status=p.paths.lastStatus();
    if (path==navmesh_path::invalidPath) { ++p.stats.failedPaths;return false; }

    // The path manager replaces an existing path only on success. Keep the
    // follower and its cached movement checks in sync with that same decision.
    p.states[id].path=path;
    p.states[id].hasPlan=true;
    selectLeg(id, {feet, 0, startPolygon}, {target, static_cast<std::uint32_t>(p.paths.view(path).size - 1), goalPolygon});
    ++p.stats.foundPaths;
    return true;
}

void ZombieNavigation::selectLeg(std::size_t id, const ZombieRouteStop& from, const ZombieRouteStop& to) {
    auto& state = impl_->states.at(id);
    state.follow = {};
    impl_->recovery[id].valid = false;
    state.checkedMovement = false;
    state.coverage.valid = false;
    state.plannedGoal = horizontal(to.feet);
    state.lastPosition = horizontal(from.feet);
    state.recorded = true;
    state.goalPolygon = to.polygon;
    state.currentPolygon = from.polygon;
    state.firstWaypoint = from.waypoint;
    state.lastWaypoint = to.waypoint;
}

void ZombieNavigation::planRoute(std::size_t id, ZombieRouteStop* stops, std::size_t count) {
    if (!stops || count < 2) throw std::invalid_argument("Scenario route requires a spawn and destination");
    auto& p = *impl_;
    const auto fail = [&](std::size_t leg) {
        reset(id);
        const auto reason = p.status == navmesh_path::Status::bufferFull
            ? "not enough contiguous space in the waypoint buffer" : navmesh_path::statusName(p.status);
        throw std::runtime_error("Cannot preplan scenario route for zombie " + std::to_string(id) +
            ", leg " + std::to_string(leg) + ": " + reason);
    };
    if (!tryPlanFirstLeg(id, stops[0].feet, stops[1].feet, count > 2)) fail(1);
    const auto& state = p.states[id];
    stops[0].waypoint = 0;
    stops[0].polygon = state.currentPolygon;
    stops[1].waypoint = state.lastWaypoint;
    stops[1].polygon = state.goalPolygon;
    for (std::size_t i = 2; i < count; ++i) {
        auto& stop = stops[i];
        if (!finite(stop.feet)) {
            p.status = navmesh_path::Status::invalidInput;
            fail(i);
        }
        ++p.stats.requests;
        const auto goal = point(horizontal(stop.feet));
        if (!p.paths.append(state.path, goal)) {
            p.status = p.paths.lastStatus();
            ++p.stats.failedPaths;
            fail(i);
        }
        ++p.stats.foundPaths;
        stop.waypoint = static_cast<std::uint32_t>(p.paths.view(state.path).size - 1);
        stop.polygon = p.mesh.locate(goal);
    }
}

glm::vec2 ZombieNavigation::follow(std::size_t id,glm::vec3 feet,
                                    float speed,float dt,const CollisionWorld& world) {
    zombie_profile::Timer timer(zombie_profile::Stage::navigationControl);
    auto& p=*impl_;
    if (id>=p.states.size()) return {0,0};
    auto& s=p.states[id];
    s.checkedMovement=false;
    if (!finite(feet) || !std::isfinite(speed) || speed<=0 || !std::isfinite(dt) || dt<=0) return {0,0};
    if (!s.hasPlan) return {0,0};
    const auto position=horizontal(feet),goal=s.plannedGoal;
    // External placement/teleport invalidates both route progress and sampled
    // velocity. Ordinary accepted movement is recorded after the physical guard.
    if (s.recorded && glm::length(position-s.lastPosition)>.5f) {
        reset(id);
        return {0,0};
    }
    const auto startPolygon=s.coverage.contains(point(position))?s.coverage.polygon:
        p.mesh.containsPoint(s.currentPolygon,point(position))?s.currentPolygon:p.mesh.locate(point(position));
    const auto goalPolygon=s.goalPolygon;
    if (startPolygon==navmesh_path::noPolygon || goalPolygon==navmesh_path::noPolygon ||
        p.mesh.component(startPolygon)!=p.mesh.component(goalPolygon)) {
        p.release(id);
        p.status=startPolygon==navmesh_path::noPolygon || goalPolygon==navmesh_path::noPolygon
            ?navmesh_path::Status::blockedEndpoint:navmesh_path::Status::noPath;
        ++p.stats.blockedUpdates;
        return {0,0};
    }
    s.currentPolygon=startPolygon;
    const auto path=p.activeLeg(s);
    const auto reconnect=[&] {
        auto& cache=p.recovery[id];
        if(!cache.valid || cache.position!=position || cache.segment!=s.follow.segment || cache.speed!=speed || cache.seconds!=dt) {
            cache={position,recoverPathVelocity(p.mesh,path,s.follow.segment,position,speed,dt),speed,dt,s.follow.segment,true};
        }
        return cache.velocity;
    };
    auto desired=steering::followPath(path,position,speed,dt,s.follow,&p.mesh);
    // A final step toward a double portal corner can round a float body outside
    // the mesh, or stop a few ulps short while physical motion ignores sub-10um
    // steps. Extend that step slightly along its approach only when both the
    // original corner, extension and following leg are covered. Never relax coverage.
    const auto corner=s.follow.segment+1;
    const float precision=4*std::numeric_limits<float>::epsilon()*
                          std::max({1.f,std::abs(position.x),std::abs(position.y)});
    const float minimumStep=std::max(2e-5f,precision);
    if (!s.follow.arrived && corner+1<path.size) {
        const glm::vec2 toCorner{float(path[corner].x-position.x),float(path[corner].z-position.y)};
        const float gap=glm::length(toCorner);
        const bool reachesCorner=gap<=speed*dt+minimumStep;
        const bool tiny=reachesCorner && glm::length(desired*dt)<=minimumStep;
        const bool roundedOutside=reachesCorner && !tiny &&
            !p.mesh.segmentClear(point(position),point(position+desired*dt));
        if ((tiny || roundedOutside) &&
            p.mesh.segmentClear(point(position),path[corner])) {
            const glm::vec2 incoming{float(path[corner].x-path[corner-1].x),
                                     float(path[corner].z-path[corner-1].z)};
            for (const auto direction:{toCorner,incoming}) {
                const float length=glm::length(direction);
                if (length<=0) continue;
                const auto step=direction*(std::min(speed*dt,gap+minimumStep)/length);
                if (p.mesh.segmentClear(point(position),point(position+step)) &&
                    p.mesh.segmentClear(point(position+step),path[corner+1])) {
                    desired=step/dt;
                    break;
                }
            }
        }
    }
    // The shared follower uses a0.15m waypoint arrival radius. Scenario travel
    // finishes at the fixed target using a validated final connection.
    if (s.follow.arrived) {
        const float remaining=glm::length(goal-position);
        if (remaining<=1e-4f) return {0,0};
        if (!p.mesh.segmentClear(point(position),point(goal))) {
            p.release(id);return {0,0};
        }
        desired=(goal-position)*(std::min(speed,remaining/dt)/remaining);
    }
    // Rounding can leave only one float increment on the shorter axis.
    // The body solver ignores sub-10-micrometre motion, even when nonzero.
    const auto roundedStep=(position+desired*dt)-position;
    if (glm::dot(roundedStep,roundedStep)<=1e-10f) desired=reconnect();
    if (!finite(desired) || glm::dot(desired,desired)<1e-12f) return {0,0};
    bool overflow=false;
    const float range=std::max(speed,glm::length(s.velocity))*p.controller.config().horizon+
                      p.controller.config().radius+p.controller.config().skin;
    const auto count=world.nearbyTrunks(feet,1.8f,range,p.trunks.data(),p.trunks.size(),overflow,&s.trunkCandidates);
    if (overflow) { ++p.stats.trunkOverflows;s.velocity={0,0};return {0,0}; }
    for (std::size_t i=0;i<count;++i) {
        const auto& trunk=p.trunks[i].collider;
        p.obstacles[i]={{trunk.base.x,trunk.base.z},trunk.radius};
        if (corner+1>=path.size) continue;
        const glm::vec2 turn{float(path[corner].x),float(path[corner].z)};
        const auto offset=turn-horizontal(trunk.base);
        const float radius=trunk.radius+p.controller.config().radius;
        if (glm::dot(offset,offset)>=radius*radius) continue;
        // A baked turn inside a tree is physically unreachable. Steer to
        // the outside of the bend until the full following leg is visible.
        const auto before=path[corner-1],after=path[corner+1];
        const glm::vec2 incoming{float(path[corner].x-before.x),float(path[corner].z-before.z)};
        const glm::vec2 outgoing{float(after.x-path[corner].x),float(after.z-path[corner].z)};
        if (glm::length(incoming)<1e-5f || glm::length(outgoing)<1e-5f) continue;
        const auto outside=glm::normalize(incoming)-glm::normalize(outgoing);
        if (glm::length(outside)<1e-5f) continue;
        const auto bypass=horizontal(trunk.base)+glm::normalize(outside)*(radius+.55f);
        const auto delta=bypass-position;
        if (glm::length(delta)<.15f && p.mesh.segmentClear(point(position),after)) {
            ++s.follow.segment;
            return {0,0};
        }
        if (glm::length(delta)>.001f && p.mesh.segmentClear(point(position),point(bypass)) &&
            p.mesh.segmentClear(point(bypass),after))
            desired=delta*std::min(speed/glm::length(delta),1.f/dt);
    }
    steering::Stats sample{};
    auto velocity=p.controller.steer(position,s.velocity,desired,p.obstacles.data(),count,&sample);
    ++p.stats.steeringCalls;p.stats.obstacleTests+=sample.obstacleTests;p.stats.velocitySamples+=sample.velocitySamples;
    if (!p.covered(s,point(position),point(position+velocity*dt))) {
        ++p.stats.meshRejectedCandidates;
        if (!p.covered(s,point(position),point(position+desired*dt))) {
            desired=reconnect();
            if(glm::dot(desired,desired)==0 || !p.covered(s,point(position),point(position+desired*dt))) return {0,0};
        }
        velocity=desired;
    }
    s.checkedStart=position;
    s.checkedEnd=position+velocity*dt;
    s.checkedMovement=true;
    return velocity;
}

glm::vec2 ZombieNavigation::waypointOffset(std::size_t id,glm::vec3 feet) const {
    const auto& p=*impl_;
    if (id>=p.states.size() || !p.states[id].hasPlan || !finite(feet)) return {0,0};
    const auto& state=p.states[id];
    const auto path=p.activeLeg(state);
    const auto next=state.follow.segment+1;
    if (next>=path.size) return {0,0};
    return {float(path[next].x-feet.x),float(path[next].z-feet.z)};
}

bool ZombieNavigation::trunkBypass(std::size_t id,glm::vec3 feet,const CollisionWorld& world,
                                   int& side,glm::vec2& target) {
    const auto forward=waypointOffset(id,feet);
    if (glm::length(forward)<1e-5f) return false;
    auto& p=*impl_;
    auto& state=p.states[id];
    const auto start=horizontal(feet);
    const auto& config=p.controller.config();
    bool overflow=false;
    const float range=1.2f*config.horizon+config.radius+config.skin;
    const auto count=world.nearbyTrunks(feet,1.8f,range,p.trunks.data(),p.trunks.size(),overflow,&state.trunkCandidates);
    if (overflow) { ++p.stats.trunkOverflows; return false; }
    const TrunkCollider* obstacle=nullptr;
    float nearest=config.radius+(side ? .55f : .18f);
    for (std::size_t i=0;i<count;++i) {
        const auto& trunk=p.trunks[i].collider;
        const auto offset=horizontal(trunk.base)-start;
        const float gap=glm::length(offset)-trunk.radius;
        if (gap>=nearest || glm::dot(offset,forward)<=0) continue;
        if (side) {
            const float t=std::min(1.f,glm::dot(offset,forward)/glm::dot(forward,forward));
            if (glm::length(offset-forward*t)>trunk.radius+config.radius+.1f) continue;
        }
        obstacle=&trunk;
        nearest=gap;
    }
    if (!obstacle) return false;
    const auto away=glm::normalize(start-horizontal(obstacle->base));
    const glm::vec2 tangent(-away.y,away.x);
    const int preferred=side ? side : (glm::dot(tangent,forward)>=0 ? 1 : -1);
    for (int sign:{preferred,-preferred}) {
        if (side && side!=sign) break;
        // Near a wall the only clear tangent can initially lead backwards.
        // Follow short chords around that side until the stored leg clears.
        const auto along=tangent*float(sign);
        const float radius=obstacle->radius+config.radius;
        const auto end=side || glm::dot(along,forward)<0 ?
            horizontal(obstacle->base)+(away+along*.75f)*(radius+.04f) :
            start+along*std::min(1.5f,obstacle->radius+.8f)+away*.08f;
        const auto step=end-start;
        if (!p.mesh.segmentClear(point(start),point(end))) continue;
        const auto chest=feet+glm::vec3(0,.9f,0);
        if (world.staticSurface(chest,chest+glm::vec3(step.x,0,step.y))) continue;
        bool clear=true;
        for (std::size_t i=0;i<count;++i) {
            const auto& trunk=p.trunks[i].collider;
            const auto offset=horizontal(trunk.base)-start;
            const float t=std::clamp(glm::dot(offset,step)/glm::dot(step,step),0.f,1.f);
            if (t>0 && glm::length(offset-step*t)<trunk.radius+config.radius+config.skin) {
                clear=false; break;
            }
        }
        if (!clear) continue;
        target=end;
        side=sign;
        return true;
    }
    return false;
}

void ZombieNavigation::recordMovement(std::size_t id,glm::vec3 before,glm::vec3 after,float dt) {
    auto& p=*impl_;
    if (id>=p.states.size() || !finite(before) || !finite(after) || !std::isfinite(dt) || dt<=0) return;
    auto& s=p.states[id];
    s.checkedMovement=false;
    s.velocity=(horizontal(after)-horizontal(before))/dt;
    if (!finite(s.velocity)) s.velocity={0,0};
    s.lastPosition=horizontal(after);s.recorded=true;
}
steering::ApproximatePathStep ZombieNavigation::advanceSleep(std::size_t id, glm::vec3 feet, float seconds,
    const std::vector<glm::vec3>& sleepers, float wakeRadius) {
    steering::ApproximatePathStep step{horizontal(feet)};
    if (id >= impl_->states.size() || !impl_->states[id].hasPlan) return step;
    auto& state = impl_->states[id];
    const auto path = impl_->activeLeg(state);
    // Normal steering enters its final approach within 15 cm. Sleep still
    // has to traverse the rest of that approach before switching legs.
    if (state.follow.arrived && path.size >= 2 && horizontal(feet) != state.plannedGoal)
        state.follow.segment = path.size - 2;
    step = steering::advancePathApproximate(path, horizontal(feet), 1.2f * seconds,
        state.follow, sleepers, wakeRadius);
    if (!step.nearSleeper) {
        // The explicit sleep path owns this movement. Normal navigation must
        // resume from it rather than treating it as an external teleport.
        state.lastPosition = step.position; state.recorded = true;
        state.checkedMovement = false; state.coverage.valid = false;
        state.velocity = {}; impl_->recovery[id] = {};
    }
    return step;
}
void ZombieNavigation::reset(std::size_t id) {
    if (id>=impl_->states.size()) return;
    impl_->paths.releaseZombie(id);
    impl_->states[id]={};
    impl_->recovery[id]={};
}
void ZombieNavigation::resetPopulation(std::size_t population) {
    // Build before publication so a failed allocation leaves the live module
    // valid. Bulk population replacement is already a cold rebuilding operation.
    auto replacement=std::make_unique<Impl>(impl_->meshOwner,population,impl_->trunks.size());
    replacement->meshHash=impl_->meshHash;
    replacement->stats=impl_->stats;
    impl_=std::move(replacement);
}
bool ZombieNavigation::segmentClear(glm::vec3 a,glm::vec3 b) const {
    return finite(a)&&finite(b)&&impl_->mesh.segmentClear(point(horizontal(a)),point(horizontal(b)));
}
bool ZombieNavigation::movementClear(std::size_t id,glm::vec3 a,glm::vec3 b) const {
    if (!finite(a) || !finite(b)) return false;
    if (id<impl_->states.size()) {
        const auto& s=impl_->states[id];
        // Coverage is planar. Terrain may change Y without changing this segment.
        if (s.checkedMovement && horizontal(a)==s.checkedStart && horizontal(b)==s.checkedEnd) {
            ++impl_->stats.movementValidationReuses;
            return true;
        }
    }
    if (id<impl_->states.size()) return impl_->covered(impl_->states[id],point(horizontal(a)),point(horizontal(b)));
    return segmentClear(a,b);
}
const ZombieNavigationStats& ZombieNavigation::stats() const { return impl_->stats; }
std::shared_ptr<const navmesh_path::Mesh> ZombieNavigation::sharedMesh() const { return impl_->meshOwner; }
navmesh_path::Status ZombieNavigation::lastStatus() const { return impl_->status; }
const navmesh_path::Mesh& ZombieNavigation::mesh() const { return impl_->mesh; }
std::uint64_t ZombieNavigation::pathFor(std::size_t id) const { return impl_->paths.pathFor(id); }
std::size_t ZombieNavigation::pathArenaBytes() const { return impl_->paths.capacityBytes(); }
std::size_t ZombieNavigation::pathUsedBytes() const { return impl_->paths.usedBytes(); }
std::size_t ZombieNavigation::capacity() const { return impl_->states.size(); }
const std::string& ZombieNavigation::meshSha256() const { return impl_->meshHash; }
const std::string& ZombieNavigation::sourceSha256() const { return impl_->mesh.sourceSha256(); }
}
