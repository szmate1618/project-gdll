#include "liquid_effects.hpp"
#include "box_layer.hpp"
#include "physics_impacts.hpp"
#include "physics_scene.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
constexpr float pi = 3.14159265358979323846f;
template<class V> glm::vec3 vector(V p) { return {float(p.x),float(p.y),float(p.z)}; }
bool finite(glm::vec3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
}
struct LiquidEffects::Impl {
    struct Drop { std::uint64_t id; float radius, age = 0; };
    struct Stain { LiquidStain pose; float age = 0; };
    std::shared_ptr<PhysicsWorld> world;
    BoxLayer bodies;
    bool replica;
    std::uint64_t nextId = 1;
    std::vector<Drop> active;
    std::vector<Stain> landed;
    std::vector<LiquidDropPose> replicaDrops;
    std::vector<LiquidStain> replicaStains;
    Impl(std::shared_ptr<PhysicsWorld> simulation,bool remote)
        : world(std::move(simulation)),bodies(world),replica(remote) {
        if (!replica) world->registerStepCallbacks(this,[] {},[this] { finish(); });
    }
    ~Impl() { if (!replica) world->unregisterStepCallbacks(this); }
    void remove(std::size_t index) {
        bodies.remove(index);
        if (index+1<active.size()) active[index]=active.back();
        active.pop_back();
    }
    void finish() {
        for (auto& stain:landed) stain.age+=PhysicsWorld::fixedStepSeconds;
        landed.erase(std::remove_if(landed.begin(),landed.end(),[](const Stain& stain) {
            return stain.age>=LiquidEffects::stainSeconds;
        }),landed.end());
        for (std::size_t index=0;index<active.size();) {
            auto& drop=active[index]; drop.age+=PhysicsWorld::fixedStepSeconds;
            const auto body=bodies.prop(index).body();
            std::vector<b3ContactData> contacts(static_cast<std::size_t>(b3Body_GetContactCapacity(body)));
            const int count=b3Body_GetContactData(body,contacts.data(),static_cast<int>(contacts.size()));
            bool landedNow=false;
            for (int contact=0;contact<count && !landedNow;++contact) {
                const auto& data=contacts[static_cast<std::size_t>(contact)];
                const bool first=B3_ID_EQUALS(b3Shape_GetBody(data.shapeIdA),body);
                const auto other=b3Shape_GetBody(first ? data.shapeIdB : data.shapeIdA);
                if (b3Body_GetType(other)!=b3_staticBody) continue;
                for (int manifold=0;manifold<data.manifoldCount && !landedNow;++manifold) {
                    const auto& surface=data.manifolds[manifold];
                    const auto normal=vector(surface.normal)*(first ? -1.f : 1.f);
                    if (surface.pointCount==0 || normal.y<.3f) continue;
                    if (surface.points[0].separation>.002f) continue;
                    const auto contactBody=b3Shape_GetBody(data.shapeIdA);
                    const auto point=vector(b3Body_GetWorldCenter(contactBody))+vector(surface.points[0].anchorA)+normal*.004f;
                    if (landed.size()==LiquidEffects::stainCapacity) landed.erase(landed.begin());
                    landed.push_back({{point,normal,drop.radius*3.5f,.3f},0});
                    landedNow=true;
                }
            }
            if (landedNow || drop.age>10) remove(index); else ++index;
        }
    }
};
LiquidEffects::LiquidEffects(std::shared_ptr<PhysicsWorld> world,bool replica)
    : impl_(std::make_unique<Impl>(std::move(world),replica)) {}
LiquidEffects::~LiquidEffects() = default;
bool LiquidEffects::emit(glm::vec3 point,glm::vec3 velocity,float litres,float densityKgPerLitre) {
    if (impl_->replica || impl_->active.size()>=dropCapacity) return false;
    if (!finite(point) || !finite(velocity) || !std::isfinite(litres) || litres<=0 || litres>pourLitres+.000001f ||
        !std::isfinite(densityKgPerLitre) || densityKgPerLitre<=0)
        throw std::invalid_argument("Invalid poured liquid parcel");
    const float radius=std::cbrt(litres*.001f*3/(4*pi));
    BoxSpawnMotion motion; motion.velocity=velocity; motion.mass=litres*densityKgPerLitre;
    motion.continuous=true; motion.friction=.5f; motion.filter={liquidDropCategory,ordinaryBodyCategory,0};
    const auto index=impl_->bodies.addCompound(point,{{PropColliderShape::Sphere,{},glm::vec3(radius),0}},motion);
    impl_->world->impacts().untrack(impl_->bodies.prop(index).body());
    impl_->active.push_back({impl_->nextId++,radius,0});
    return true;
}
void LiquidEffects::prepare(PhysicsScene& scene) {
    if (!impl_->replica) scene.prepare(impl_->bodies);
}
std::vector<LiquidDropPose> LiquidEffects::drops() const {
    if (impl_->replica) return impl_->replicaDrops;
    std::vector<LiquidDropPose> result; result.reserve(impl_->active.size());
    for (std::size_t index=0;index<impl_->active.size();++index)
        result.push_back({impl_->active[index].id,impl_->bodies.pose(index).center,impl_->active[index].radius});
    return result;
}
std::vector<LiquidStain> LiquidEffects::stains() const {
    if (impl_->replica) return impl_->replicaStains;
    std::vector<LiquidStain> result; result.reserve(impl_->landed.size());
    for (const auto& stain:impl_->landed) {
        auto pose=stain.pose;
        pose.opacity*=std::min(1.f,(stainSeconds-stain.age)/2);
        result.push_back(pose);
    }
    return result;
}
void LiquidEffects::synchronize(std::vector<LiquidDropPose> drops,std::vector<LiquidStain> stains) {
    if (drops.size()>dropCapacity || stains.size()>stainCapacity) throw std::invalid_argument("Too many liquid effects");
    for (const auto& drop:drops)
        if (!drop.id || !finite(drop.center) || !std::isfinite(drop.radius) || drop.radius<=0 || drop.radius>.1f)
            throw std::invalid_argument("Invalid liquid droplet snapshot");
    for (const auto& stain:stains)
        if (!finite(stain.point) || !finite(stain.normal) || std::abs(glm::length(stain.normal)-1)>.001f ||
            !std::isfinite(stain.radius) || stain.radius<=0 || stain.radius>1 ||
            !std::isfinite(stain.opacity) || stain.opacity<0 || stain.opacity>1)
            throw std::invalid_argument("Invalid liquid stain snapshot");
    impl_->replicaDrops=std::move(drops); impl_->replicaStains=std::move(stains);
}
} // namespace viewer
