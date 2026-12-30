#include "vehicle_layer.hpp"
#include "vehicle_physics.hpp"
#include "water_world.hpp"
#include "vehicle_collision.hpp"
#include "vehicle_steering.hpp"
#include "vehicle_drivetrain.hpp"
#include "vehicle_braking.hpp"
#include "vehicle_cornering.hpp"
#include "vehicle_suspension.hpp"
#include "window_layer.hpp"
#include <unordered_map>
#include "physics_world.hpp"
#include "physics_impacts.hpp"
#include "collision_world.hpp"
#include "collision_box.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <set>
#include <stdexcept>

namespace viewer {
namespace {
std::atomic<std::uint64_t> nextLayerId{1};
glm::vec3 vector(b3Vec3 v) { return {v.x, v.y, v.z}; }
b3Vec3 vector(glm::vec3 v) { return {v.x, v.y, v.z}; }
glm::quat rotation(b3BodyId b) { const auto q = b3Body_GetRotation(b); return {q.s, q.v.x, q.v.y, q.v.z}; }
}
struct VehicleLayer::Impl {
    const std::uint64_t identity = nextLayerId.fetch_add(1);
    std::shared_ptr<PhysicsWorld> world;
    std::vector<VehicleConfig> types;
    std::vector<std::size_t> simulated;
    // Only unoccupied cabs still supporting bodies or loose items need polling.
    std::set<std::size_t> loadedCabins;
    float cabinCheckSeconds = 0;
    std::size_t checkedPlacements = 0;
    std::unordered_map<std::uint64_t,std::size_t> owners;
    std::vector<VehicleCollision> collisions;
    std::vector<std::unique_ptr<VehiclePhysics>> cars;
    void activate(std::size_t index) {
        auto& car=*cars.at(index);
        if(car.detailed) return;
        car.activate();
        for (std::size_t i=0; i<car.collision.tires.size(); ++i)
            owners.emplace(b3StoreBodyId(car.wheels[i]),index);
        simulated.push_back(index);
    }
    void park(std::size_t index) {
        auto& car=*cars[index];
        for (std::size_t i=0; i<car.collision.tires.size(); ++i)
            owners.erase(b3StoreBodyId(car.wheels[i]));
        car.park();
    }
    void activateInTravel(float seconds) {
        struct Query {
            const Impl& layer;
            std::size_t source = 0;
            std::vector<std::size_t> candidates;
        } query{*this, 0, {}};
        auto filter = b3DefaultQueryFilter();
        filter.maskBits = vehicleBodyCategory;
        for (const auto index : simulated) {
            const auto bounds = cars[index]->sweptBounds(seconds);
            if (!bounds) continue;
            query.source = index;
            b3World_OverlapAABB(world->id(), *bounds, filter, [](b3ShapeId shape, void* context) {
                auto& q = *static_cast<Query*>(context);
                const auto owner = q.layer.owners.find(b3StoreBodyId(b3Shape_GetBody(shape)));
                if (owner != q.layer.owners.end() && owner->second != q.source)
                    q.candidates.push_back(owner->second);
                return true;
            }, &query);
        }
        // Changing body types/shapes during a broad-phase callback invalidates
        // its traversal. Deduplicate multiple shape hits and mutate only after queries.
        auto& candidates = query.candidates;
        std::sort(candidates.begin(), candidates.end());
        candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
        for (const auto index : candidates) {
            activate(index);
            // A settled dynamic target must not turn static later in this same
            // beforeStep, just as an incoming car is about to hit it.
            cars[index]->settlingSeconds = 0;
        }
    }
};
VehicleLayer::VehicleLayer(std::shared_ptr<PhysicsWorld> world, std::vector<VehicleConfig> types) : impl_(std::make_unique<Impl>()) {
    if (!world) throw std::invalid_argument("Vehicles require a physics world");
    if (types.empty() || types.size() > maxVehicleTypes) throw std::invalid_argument("Invalid vehicle type count");
    for (const auto& config : types) validateVehicleConfig(config);
    impl_->types = std::move(types);
    impl_->collisions.reserve(impl_->types.size());
    for (const auto& type : impl_->types) impl_->collisions.emplace_back(type);
    impl_->world = std::move(world);
    impl_->world->registerStepCallbacks(this, [] {}, [this] { captureDamage(); });
}
VehicleLayer::~VehicleLayer() { impl_->world->unregisterStepCallbacks(this); }

void VehicleLayer::captureDamage() {
    if (impl_->cars.empty()) return;
    const auto events = b3World_GetContactEvents(impl_->world->id());
    std::unordered_map<std::size_t,VehiclePanels> closing;
    for (int i = 0; i < events.hitCount; ++i) {
        const auto& hit = events.hitEvents[i];
        if (hit.approachSpeed < 8.f / 3.6f || !b3Shape_IsValid(hit.shapeIdA) || !b3Shape_IsValid(hit.shapeIdB)) continue;
        const auto a = b3Shape_GetBody(hit.shapeIdA), b = b3Shape_GetBody(hit.shapeIdB);
        const auto apply = [&](b3BodyId body, b3BodyId other, b3ShapeId shape, float sign) {
            const auto id = carForBody(body);
            if (!id || !B3_ID_EQUALS(body, impl_->cars[*id]->body)) return;
            const auto local=vector(b3Body_GetLocalPoint(body,hit.point));
            const auto normal=vector(b3Body_GetLocalVector(body,hit.normal));
            const float kg = b3Body_GetType(other) == b3_dynamicBody ? b3Body_GetMass(other) : 0;
            const auto part = impl_->cars[*id]->openPanel(shape);
            if (part < VehiclePart::Trunk) {
                const auto index = partIndex(part);
                const auto& hinge = panelLayout(*id).hinges[index];
                // Contact normal points A to B. Only torque against the opening
                // axis closes a door. A light prop transfers less momentum.
                const float arm = sign * glm::dot(glm::cross(local-hinge.pivot,normal),hinge.axis);
                const float transfer = kg > 0 ? kg/(kg+25.f) : 1.f;
                const float fraction = std::clamp(arm * hit.approachSpeed * transfer / 5.f,0.f,1.f);
                const int travel = panels(*id).travel[index] - int(std::round(255*fraction));
                if (travel < panels(*id).travel[index]) {
                    auto& target = closing.try_emplace(*id,panels(*id)).first->second.travel[index];
                    target = std::min<int>(target,std::max(0,travel));
                }
            }
            if (WindowLayer::hardImpact(hit.approachSpeed,kg)) {
                const auto& layout=panelLayout(*id);
                for (const auto& a:layout.areas) {
                    if (!vehicleGlass(a.part)) break;
                    const auto pane=layout.posed(a,panels(*id));
                    if (pane.contains(local,.015f) && std::abs(glm::dot(normal,pane.normal()))>.5f) {
                        breakPane(*id,a.part);
                        break;
                    }
                }
            }
            // Underbody scrapes and vertical landings are outside the eight panels.
            if (!simulating(*id) || std::abs(normal.y) > .75f) return;
            damageAt(*id,local,hit.approachSpeed,kg);
        };
        apply(a, b, hit.shapeIdA, 1);
        apply(b, a, hit.shapeIdB, -1);
    }
    // Changing travel destroys contact shapes. Consume all hits first and
    // preserve any glass broken by the same impact.
    for (auto& [id,state] : closing) {
        state.broken = panels(id).broken;
        impl_->cars[id]->setPanels(state);
    }
}

void VehicleLayer::damageAt(std::size_t index, glm::vec3 local, float closingSpeed, float otherKg) {
    auto& car = *impl_->cars.at(index);
    const auto before = car.damage.bits;
    car.damage.impact(car.config, local, closingSpeed, otherKg);
    if (before != car.damage.bits) ++car.revision;
}
std::uint64_t VehicleLayer::instanceId() const { return impl_->identity; }
std::uint64_t VehicleLayer::poseRevision(std::size_t car) const { return impl_->cars.at(car)->revision; }
std::size_t VehicleLayer::count() const { return impl_->cars.size(); }
std::shared_ptr<PhysicsWorld> VehicleLayer::physicsWorld() const { return impl_->world; }
std::size_t VehicleLayer::type(std::size_t car) const { return impl_->cars.at(car)->type; }
const VehicleConfig& VehicleLayer::config(std::size_t car) const { return impl_->types.at(type(car)); }
const VehicleCollision& VehicleLayer::collision(std::size_t car) const { return impl_->cars.at(car)->collision; }
const VehicleConfig& VehicleLayer::typeConfig(std::size_t type) const { return impl_->types.at(type); }
std::size_t VehicleLayer::typeCount() const { return impl_->types.size(); }
std::size_t VehicleLayer::add(glm::vec3 center, float yaw, std::size_t type) {
    if (!std::isfinite(yaw)) throw std::invalid_argument("Vehicle yaw must be finite");
    return add(center, glm::angleAxis(yaw, glm::vec3(0,1,0)), type);
}
std::size_t VehicleLayer::add(glm::vec3 center, glm::quat orientation, std::size_t type) {
    const auto& config = impl_->types.at(type);
    if (count() >= maxVehicleInstances) throw std::length_error("Vehicle population exceeds runtime budget");
    if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) ||
        !std::isfinite(glm::length(orientation)) || std::abs(glm::length(orientation)-1) > .001f)
        throw std::invalid_argument("Vehicle pose must be finite with a unit rotation");
    // Parked cars are static until activated, so the solver cannot move them
    // out of a wall if a placement straddles the terrain boundary.
    if (const auto* limits = impl_->world->mapLimits())
        center = limits->constrain(center, limits->projectedHalfExtents(config.dimensions * .5f, orientation));
    auto car = std::make_unique<VehiclePhysics>(*impl_->world,config,impl_->collisions[type],center,orientation);
    car->type=type;
    const auto id=impl_->cars.size();
    impl_->owners.emplace(b3StoreBodyId(car->body),id);
    impl_->cars.push_back(std::move(car));
    return impl_->cars.size() - 1;
}
const std::vector<std::size_t>& VehicleLayer::simulatedCars() const { return impl_->simulated; }
bool VehicleLayer::simulating(std::size_t index) const { return impl_->cars.at(index)->detailed; }
void VehicleLayer::setDriven(std::size_t index,bool driven) {
    auto& car=*impl_->cars.at(index);
    if(driven) impl_->activate(index);
    car.driven=driven;
    if(!driven) {
        horns_.erase(index);
        car.throttle=car.steering=0;
        car.brake=true;
        car.setLights(false,false);
    }
}
void VehicleLayer::setCabinOccupied(std::size_t index,bool occupied) {
    auto& car=*impl_->cars.at(index);
    if (!car.collision.cabin) return;
    const bool loaded=!occupied && car.cabinHasContents();
    car.setCabinContacts(occupied || loaded);
    if (loaded) impl_->loadedCabins.insert(index);
    else impl_->loadedCabins.erase(index);
}
VehiclePose VehicleLayer::pose(std::size_t index) const { return impl_->cars.at(index)->pose(index); }
bool VehicleLayer::radioOn(std::size_t index) const { return impl_->cars.at(index)->radioOn; }
void VehicleLayer::toggleRadio(std::size_t index) {
    auto& power = impl_->cars.at(index)->radioOn;
    power = !power;
}
void VehicleLayer::setRadioOn(std::size_t index, bool on) { impl_->cars.at(index)->radioOn = on; }
const VehiclePanels& VehicleLayer::panels(std::size_t index) const { return impl_->cars.at(index)->panels; }
const VehiclePanelLayout& VehicleLayer::panelLayout(std::size_t index) const { return collision(index).panels; }
void VehicleLayer::movePanel(std::size_t index,VehiclePart part,std::uint8_t travel) {
    auto& car=*impl_->cars.at(index);
    auto state=car.panels;
    if (partIndex(part)>=state.travel.size() || state.brokenPane(part)) return;
    const auto& areas=car.collision.panels.areas;
    if (std::none_of(areas.begin(),areas.end(),[&](const auto& a){return a.part==part;})) return;
    state.travel[partIndex(part)]=travel;
    car.setPanels(state);
}
bool VehicleLayer::breakPane(std::size_t index,VehiclePart part) {
    auto& car=*impl_->cars.at(index);
    auto state=car.panels;
    if (!vehicleGlass(part) || state.brokenPane(part)) return false;
    const auto& areas=car.collision.panels.areas;
    const auto face = std::find_if(areas.begin(),areas.end(),[&](const auto& a){return a.part==part;});
    if (face == areas.end()) return false;
    const auto point = car.collision.panels.posed(*face,state).point(.5f,.5f);
    const auto chassis = pose(index).chassis;
    impl_->world->impacts().glassBreak(chassis.center+chassis.rotation*point);
    state.broken |= 1u << (partIndex(part)-partIndex(VehiclePart::LeftGlass));
    car.setPanels(state);
    return true;
}
std::vector<std::size_t> VehicleLayer::panelCandidates(glm::vec3 origin,glm::vec3 end,float padding) const {
    std::vector<std::size_t> cars;
    if (impl_->cars.empty()) return cars;
    struct Query {
        const VehicleLayer& layer;
        std::vector<std::size_t>& cars;
        void add(b3ShapeId shape) {
            if (const auto id=layer.carForBody(b3Shape_GetBody(shape))) cars.push_back(*id);
        }
    } query{*this,cars};
    auto filter=b3DefaultQueryFilter();
    filter.maskBits=vehicleBodyCategory;
    // Include initial overlaps, even for shots from a seat. A shape cast
    // keeps long diagonal queries bounded to a narrow strip through town.
    const auto delta=end-origin;
    const bool far=glm::dot(delta,delta)>36;
    const auto last=far?origin:end;
    b3World_OverlapAABB(impl_->world->id(),{vector(glm::min(origin,last)-padding),vector(glm::max(origin,last)+padding)},
        filter,[](b3ShapeId shape,void* context){ static_cast<Query*>(context)->add(shape); return true; },&query);
    if (far) {
        const b3Vec3 center{};
        const b3ShapeProxy sphere{&center,1,padding};
        b3World_CastShape(impl_->world->id(),{origin.x,origin.y,origin.z},&sphere,vector(delta),filter,
            [](b3ShapeId shape,b3Pos,b3Vec3,float,std::uint64_t,int,int,void* context) {
                static_cast<Query*>(context)->add(shape); return 1.f;
            },&query);
    }
    std::sort(cars.begin(),cars.end());
    cars.erase(std::unique(cars.begin(),cars.end()),cars.end());
    return cars;
}
glm::vec3 VehicleLayer::velocity(std::size_t index) const {
    const auto& car=*impl_->cars.at(index);
    return car.detailed?vector(b3Body_GetLinearVelocity(car.body)):car.replicatedVelocity;
}
void VehicleLayer::setPose(std::size_t index,const VehiclePose& pose,glm::vec3 velocity,glm::vec3 angularVelocity) {
    impl_->cars.at(index)->setPose(pose,velocity,angularVelocity);
    // Mission restarts may reposition an already parked vehicle.
    impl_->checkedPlacements = std::min(impl_->checkedPlacements,index);
}
void VehicleLayer::resetParked(std::size_t index,const VehiclePose& start,BoxLayer* savedItems) {
    setPose(index,start,{});
    setDriven(index,false);
    impl_->cars[index]->radioOn = false;
    impl_->cars[index]->hotSeconds=0;
    if (simulating(index)) {
        impl_->park(index);
        auto& active=impl_->simulated;
        active.erase(std::remove(active.begin(),active.end(),index),active.end());
    }
    auto& car=*impl_->cars[index];
    if (savedItems && car.collision.cabin) {
        // Older death drops used the seated controller's virtual feet. Only
        // lift centres buried in the floor slab, leaving road and bed loot alone.
        const auto& cabin=*car.collision.cabin;
        const auto& frame=start.chassis;
        const auto radius=car.collision.radius;
        for (const auto& item:savedItems->query(frame.center-radius,frame.center+radius)) {
            const auto p=glm::inverse(frame.rotation)*(item.center-frame.center);
            if (p.y<=cabin.underside || p.y>=cabin.minimum.y ||
                p.x<=cabin.minimum.x || p.x>=cabin.maximum.x ||
                p.z<=cabin.minimum.z || p.z>=cabin.maximum.z) continue;
            // Articulated cloth cannot be moved by repositioning just its root.
            if (b3Shape_GetFilter(savedItems->colliderShape(item.index,0)).categoryBits & canopyBodyCategory) continue;
            car.setCabinContacts(true);
            if (auto drop=cabinDrop(index,p.x<0 ? 0 : 1,item.halfExtents*2.f))
                savedItems->setPose(item.index,drop->center,drop->rotation);
        }
    }
    // On checkpoint restore the items and fallen operators already exist.
    // Resolve their contacts at the saved transform before the first solve.
    setCabinOccupied(index,false);
}
glm::vec3 VehicleLayer::pointVelocity(std::size_t index, glm::vec3 p) const {
    const auto& car=*impl_->cars.at(index);
    if (car.detailed) return vector(b3Body_GetWorldPointVelocity(car.body,{p.x,p.y,p.z}));
    if (car.replicatedAngularVelocity == glm::vec3(0)) return car.replicatedVelocity;
    const auto center = vector(b3Body_GetPosition(car.body)) + rotation(car.body) * vehicleChassisCenterOfMass(car.config);
    return car.replicatedVelocity + glm::cross(car.replicatedAngularVelocity, p - center);
}
void VehicleLayer::applyImpulse(std::size_t index, glm::vec3 impulse, glm::vec3 p) {
    impl_->activate(index);
    b3Body_ApplyLinearImpulse(impl_->cars.at(index)->body, vector(impulse), {p.x, p.y, p.z}, true);
}
void VehicleLayer::applyContactResistance(std::size_t index, glm::vec3 normal, float impulse, glm::vec3 p) {
    auto& car = *impl_->cars.at(index);
    if (!car.detailed || !std::isfinite(impulse) || impulse <= 0) return;
    const float closingSpeed = glm::dot(pointVelocity(index, p), normal);
    if (closingSpeed <= 0) return;
    const float inverseMass = contactInverseMass(index, normal, p);
    applyImpulse(index, -normal * std::min(impulse, closingSpeed / inverseMass), p);
}
float VehicleLayer::contactInverseMass(std::size_t index, glm::vec3 normal, glm::vec3 p) const {
    const auto& car = *impl_->cars.at(index);
    const auto center = b3Body_GetWorldCenter(car.body);
    const auto angular = b3Cross(vector(p - glm::vec3(center.x, center.y, center.z)), vector(normal));
    return 1 / b3Body_GetMass(car.body) +
        b3Dot(angular, b3MulMV(b3Body_GetWorldInverseRotationalInertia(car.body), angular));
}
VehiclePowertrainState VehicleLayer::powertrain(std::size_t index) const {
    return impl_->cars.at(index)->powertrain;
}
std::optional<std::size_t> VehicleLayer::carForBody(b3BodyId body) const {
    const auto found=impl_->owners.find(b3StoreBodyId(body));
    if(found==impl_->owners.end()) return {};
    return found->second;
}
void VehicleLayer::drive(std::size_t index, float throttle, float steering, bool brake) {
    setDriven(index,true);
    auto& c = *impl_->cars.at(index);
    const float nextThrottle = std::isfinite(throttle) ? std::clamp(throttle, -1.f, 1.f) : 0;
    c.throttle = nextThrottle;
    c.steering = std::isfinite(steering) ? std::clamp(steering, -1.f, 1.f) : 0;
    c.brake = brake;
}
void VehicleLayer::beforeStep(float seconds, const WaterWorld* water) {
    if (!std::isfinite(seconds) || seconds <= 0) return;
    if (!impl_->loadedCabins.empty() && (impl_->cabinCheckSeconds-=seconds)<=0) {
        impl_->cabinCheckSeconds=.5f;
        auto& loaded=impl_->loadedCabins;
        for (auto it=loaded.begin();it!=loaded.end();) {
            auto& car=*impl_->cars[*it];
            if (car.cabinHasContents()) { ++it; continue; }
            car.setCabinContacts(false);
            it=loaded.erase(it);
        }
    }
    advanceHorns(seconds);
    const float gravity = std::abs(b3World_GetGravity(impl_->world->id()).y);
    // Water is static. Check new parked placements once, including submerged
    // starts, without polling the parked fleet on each solve.
    if (water && !water->empty()) {
        while (impl_->checkedPlacements < count()) {
            const auto id = impl_->checkedPlacements++;
            if (simulating(id)) continue;
            const auto& car = *impl_->cars[id];
            const auto bounds = b3Body_ComputeAABB(car.body);
            if (!water->overlaps(vector(bounds.lowerBound), vector(bounds.upperBound))) continue;
            // A sloping creek's bounds can also cover a dry bank or a bridge.
            const auto wetWheel = [&](const auto& wheel) {
                auto p = glm::vec3(wheel[3]);
                p.y -= car.config.tireRadius;
                return water->immersion(p) > 0;
            };
            if (water->immersion(vector(b3Body_GetPosition(car.body))) > 0 ||
                std::any_of(car.storedWheels.begin(), car.storedWheels.end(), wetWheel))
                impl_->activate(id);
        }
    }
    impl_->activateInTravel(seconds);
    for(std::size_t active=0;active<impl_->simulated.size();) {
        const auto id=impl_->simulated[active];
        const auto& c=impl_->cars[id];
        const auto wet = c->applyWater(seconds, water, gravity);
        if (wet.changing) c->settlingSeconds = 0;
        else if (c->canPark(seconds)) {
            impl_->park(id);
            impl_->simulated.erase(impl_->simulated.begin()+active);
            continue;
        }
        ++active;
        const auto velocity = vector(b3Body_GetLinearVelocity(c->body));
        const float speed = glm::length(velocity);
        const auto forward = rotation(c->body) * glm::vec3(0, 0, -1);
        const auto chassisAngularVelocity = vector(b3Body_GetAngularVelocity(c->body));
        std::array<glm::vec3, 6> axles;
        std::array<float, 4> spinRates{};
        const auto& tires = c->collision.tires;
        for (std::size_t i = 0; i < tires.size(); ++i) {
            axles[i] = vector(b3Body_GetWorldVector(c->wheels[i], {0, 1, 0}));
            const auto spin = glm::dot(vector(b3Body_GetAngularVelocity(c->wheels[i])) - chassisAngularVelocity, axles[i]);
            spinRates[tires[i].suspension] += tires[i].share() * spin;
        }
        const auto effects = vehicleDamageEffects(c->damage);
        // Accumulate throttle-equivalent seconds on the authority. Overheating
        // stops the engine without crushing the opposite corner or its lens.
        constexpr float overheatSeconds = 45;
        if (!c->water.stalled && c->damage.leaking() && c->driven && !c->brake && c->hotSeconds < overheatSeconds)
            c->hotSeconds += seconds * std::abs(c->throttle);
        const bool disabled = effects.power == 0 || c->hotSeconds >= overheatSeconds;
        VehiclePowertrainOutput drive;
        if (disabled) {
            c->powertrain = {};
            drive.brake = true;
        } else if (c->water.stalled) {
            c->powertrain = {};
            drive.brake = c->brake;
        } else {
            drive = advanceVehiclePowertrain(c->config, c->powertrain, vehicleDrivenSpinRate(c->config, spinRates),
                c->throttle, c->brake, glm::dot(velocity, forward), seconds);
        }
        // Include automatic braking during direction changes. A parked or
        // collision-woken car uses the holding brake with its lights off.
        c->setLights(!disabled && c->driven && drive.brake, !disabled && c->driven && c->powertrain.gear < 0);
        // Short corrections turn in gently at speed; held input retains full lock.
        const float targetAngle = vehicleSteeringTarget(std::clamp(c->steering + effects.steeringBias, -1.f, 1.f));
        c->steeringAngle = advanceVehicleSteering(c->steeringAngle, targetAngle, seconds, speed, drive.brake);
        const auto frontAngles = vehicleFrontSteeringAngles(c->config, c->steeringAngle);
        const auto driveTorques = vehicleDriveTorques(c->config, drive.wheelTorque * effects.power);
        float normalLoad = 0;
        for (std::size_t i = 0; i < tires.size(); ++i) {
            const auto j = c->joints[i];
            if (i < 2) b3WheelJoint_SetTargetSteeringAngle(j, frontAngles[i]);
            const auto station = tires[i].suspension;
            const float share = tires[i].share();
            auto& traction = c->traction[i];
            traction = sampleWheelTraction(c->wheels[i], traction, seconds,
                vehicleWheelSupportMass(c->config, station) * gravity * share);
            traction.friction *= effects.grip[station] * wet.grip[i];
            traction.lateralFriction *= effects.grip[station] * wet.grip[i];
            normalLoad += traction.normalForce;
            b3Shape_SetFriction(c->tireShapes[i], traction.friction);
            // Cylinder-local Y is its axle. Spinning preserves this axis;
            // steering and chassis tilt rotate it into the current contact frame.
            b3Shape_SetFrictionAxle(c->tireShapes[i], {0, 1, 0}, traction.lateralFriction);
            // Each tandem keeps one drive and brake budget, with separate
            // slip control on each of its two contact patches.
            const float brakeTorque = drive.brake ?
                vehicleBrakeTorque(traction, c->config.tireRadius, c->config.serviceBrakeTorqueNm * share) : 0;
            if (tires[i].offsetZ != 0) {
                b3RevoluteJoint_EnableMotor(j, drive.brake);
                b3RevoluteJoint_SetMaxMotorTorque(j, brakeTorque);
            } else {
                b3WheelJoint_EnableSpinMotor(j, drive.brake);
                b3WheelJoint_SetMaxSpinTorque(j, brakeTorque);
            }
            if (driveTorques[station] != 0) {
                const auto torque = axles[i] * (driveTorques[station] * share);
                b3Body_ApplyTorque(c->wheels[i], vector(torque), true);
                b3Body_ApplyTorque(c->body, vector(-torque), true);
            }
            if (std::abs(c->throttle) > 0 || std::abs(c->steering) > 0) {
                b3Body_SetAwake(c->body, true);
                b3Body_SetAwake(c->wheels[i], true);
            }
        }
        const auto orientation = rotation(c->body);
        if (!wet.floating && (orientation * glm::vec3(0, 1, 0)).y > .75f) {
            const auto assistance = vehicleCorneringAssist(c->config, c->steeringAngle,
                glm::conjugate(orientation) * velocity, chassisAngularVelocity.y, drive.brake, c->suspensionTraction());
            const auto inverseInertia = b3Body_GetWorldInverseRotationalInertia(c->body);
            const float inverseYawInertia = b3Dot({0, 1, 0}, b3MulMV(inverseInertia, {0, 1, 0}));
            if (assistance.yawAcceleration != 0 && inverseYawInertia > 0)
                b3Body_ApplyTorque(c->body, {0, assistance.yawAcceleration / inverseYawInertia, 0}, true);
            auto courseAcceleration = orientation * assistance.localAcceleration;
            courseAcceleration.y = 0;
            const auto horizontal = glm::vec3(velocity.x, 0, velocity.z);
            const float squaredSpeed = glm::dot(horizontal, horizontal);
            if (squaredSpeed > .001f)
                courseAcceleration -= horizontal * (glm::dot(courseAcceleration, horizontal) / squaredSpeed);
            b3Body_ApplyForceToCenter(c->body, vector(courseAcceleration * c->config.weightKg), false);
        }
        const auto resistance = vehicleResistanceForce(c->config, velocity, normalLoad, seconds);
        b3Body_ApplyForceToCenter(c->body, vector(resistance), false);
    }
}
std::array<WheelTraction, 4> VehicleLayer::wheelTraction(std::size_t index) const {
    return impl_->cars.at(index)->suspensionTraction();
}
int VehicleLayer::groundedWheels(std::size_t index) const {
    if(!simulating(index)) return 0;
    int count = 0;
    const auto& car = *impl_->cars.at(index);
    for (std::size_t i=0; i<car.collision.tires.size(); ++i)
        if (sampleWheelTraction(car.wheels[i], WheelMotion::Rolling).motion != WheelMotion::Airborne) ++count;
    return count;
}
bool VehicleLayer::overlaps(glm::vec3 minimum,glm::vec3 maximum) const {
    struct Query { const VehicleLayer* layer; bool found=false; } query{this};
    auto filter=b3DefaultQueryFilter(); filter.maskBits=vehicleBodyCategory;
    b3World_OverlapAABB(impl_->world->id(),{{minimum.x,minimum.y,minimum.z},{maximum.x,maximum.y,maximum.z}},filter,
        [](b3ShapeId shape,void* context) {
            auto& query=*static_cast<Query*>(context);
            query.found=bool(query.layer->carForBody(b3Shape_GetBody(shape)));
            return !query.found;
        },&query);
    return query.found;
}
void VehicleLayer::appendContacts(glm::vec3 feet, float radius, float height, float skin,
                                  std::vector<Contact>& contacts, std::optional<std::size_t> throughOpening) const {
    // Physics broad-phase selects shapes; ownership lookup avoids a fleet scan.
    struct Query { const VehicleLayer* layer; glm::vec3 feet; float radius, height, skin;
        std::vector<Contact>* out; std::optional<std::size_t> throughOpening; };
    Query q{this, feet, radius, height, skin, &contacts, throughOpening};
    auto filter = b3DefaultQueryFilter(); filter.maskBits = vehicleBodyCategory;
    const float r = radius + skin;
    b3World_OverlapAABB(impl_->world->id(), {{feet.x-r, feet.y-skin, feet.z-r}, {feet.x+r, feet.y+height+skin, feet.z+r}}, filter,
        [](b3ShapeId s, void* context) {
            auto& query = *static_cast<Query*>(context);
            if (const auto id = query.layer->carForBody(b3Shape_GetBody(s))) {
                if (id == query.throughOpening && query.layer->impl_->cars[*id]->openPanel(s) == VehiclePart::None) return true;
                const auto hit = vehicleContact(s,query.feet,query.radius,query.height,query.skin);
                if (hit) query.out->push_back(*hit);
            }
            return true;
        }, &q);
}
void VehicleLayer::appendContacts(const CollisionBox& box, float skin, std::vector<Contact>& contacts,
                                  std::size_t omitCar) const {
    if (!validCollisionBox(box) || !std::isfinite(skin) || skin < 0) return;
    struct Query { const VehicleLayer* layer; const CollisionBox* box; float skin; std::vector<Contact>* out; std::size_t omitCar; };
    Query q{this, &box, skin, &contacts, omitCar};
    const auto bounds = collisionBoxBounds(box, skin);
    auto filter = b3DefaultQueryFilter(); filter.maskBits = vehicleBodyCategory;
    b3World_OverlapAABB(impl_->world->id(), {vector(bounds.first), vector(bounds.second)}, filter,
        [](b3ShapeId shape, void* context) {
            auto& query = *static_cast<Query*>(context);
            const auto id=query.layer->carForBody(b3Shape_GetBody(shape));
            if (id && *id!=query.omitCar) {
                const auto contact = vehicleContact(shape,*query.box,query.skin);
                if (contact) query.out->push_back(*contact);
            }
            return true;
        }, &q);
}
std::optional<GroundHit> VehicleLayer::groundAt(float x, float z, float minY, float maxY,
                                                std::size_t* supportingCar) const {
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(minY) || !std::isfinite(maxY) || minY > maxY)
        return {};
    struct Query {
        const VehicleLayer* layer;
        float x, z, minY, maxY;
        std::optional<GroundHit> hit;
        std::size_t car = 0;
    } query{this, x, z, minY, maxY, {}};
    auto filter = b3DefaultQueryFilter(); filter.maskBits = vehicleBodyCategory;
    b3World_OverlapAABB(impl_->world->id(), {{x, minY, z}, {x, maxY, z}}, filter,
        [](b3ShapeId shape, void* context) {
            auto& query = *static_cast<Query*>(context);
            const auto car = query.layer->carForBody(b3Shape_GetBody(shape));
            if (!car) return true;
            const auto bounds = b3Shape_GetAABB(shape);
            // Ground callers use +/-FLT_MAX for unbounded searches. Clip each
            // ray to its candidate shape so rotation cannot overflow the ray
            // and distant endpoints cannot lose the surface height to rounding.
            const float top = std::min(query.maxY, bounds.upperBound.y) + .001f;
            const float bottom = std::max(query.minY, bounds.lowerBound.y) - .001f;
            const auto hit = b3Shape_RayCast(shape, {query.x, top, query.z}, {0, bottom - top, 0});
            if (hit.hit && hit.normal.y >= .001f && hit.point.y >= query.minY && hit.point.y <= query.maxY &&
                (!query.hit || hit.point.y > query.hit->height)) {
                query.hit = GroundHit{hit.point.y, vector(hit.normal)};
                query.car = *car;
            }
            return true;
        }, &query);
    if (query.hit && supportingCar) *supportingCar = query.car;
    return query.hit;
}

std::optional<glm::vec3> VehicleLayer::tailgate(glm::vec3 feet, glm::vec3 forward, float reach) const {
    // One of the two foot positions is under the cover. Use the same spatial
    // query as walking, even if the player is still outside the truck.
    for (const auto probe : {feet, feet + forward * reach}) {
        std::size_t car = 0;
        if (!groundAt(probe.x, probe.z, feet.y, feet.y+3.5f, &car)) continue;
        const auto& gate = collision(car).coveredTailgate;
        if (!gate || glm::length(velocity(car)) > .2f) continue;
        const auto box = pose(car).chassis;
        const auto inverse = glm::conjugate(box.rotation);
        const auto direction = inverse * forward;
        if (std::abs(direction.z) < .96f) continue;
        auto p = inverse * (feet - box.center);
        const float z = direction.z < 0 ? gate->upperBound.z : gate->lowerBound.z;
        const float distance = (z - p.z) / direction.z;
        if (distance <= 0 || distance > reach) continue;
        p += direction * distance;
        if (p.x < gate->lowerBound.x || p.x > gate->upperBound.x) continue;
        p.y = gate->upperBound.y;
        auto edge = feet + forward * distance;
        edge.y = (box.center + box.rotation * p).y;
        return edge;
    }
    return {};
}
} // namespace viewer
