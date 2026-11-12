#include "liquid_effects.hpp"
#include "box_layer.hpp"
#include "physics_impacts.hpp"
#include "physics_scene.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
constexpr float pi = 3.14159265358979323846f;
template<class V> glm::vec3 vector(V p) { return {float(p.x),float(p.y),float(p.z)}; }
bool finite(glm::vec3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
bool validLiquid(std::string_view id) {
    return !id.empty() && id.size()<=32 && std::all_of(id.begin(),id.end(),[](char c) {
        return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='_';
    });
}
struct AbsorptionQuery {
    struct Hit { b3ShapeId shape; float fraction; };
    std::array<Hit,64> hits{};
    std::size_t count=0;
    void add(b3ShapeId shape,float fraction) {
        if (b3Shape_IsSensor(shape)) return;
        for (std::size_t index=0;index<count;++index) if (B3_ID_EQUALS(hits[index].shape,shape)) {
            hits[index].fraction=std::min(hits[index].fraction,fraction); return;
        }
        if (count<hits.size()) { hits[count++]={shape,fraction}; return; }
        const auto farthest=std::max_element(hits.begin(),hits.end(),[](const Hit& a,const Hit& b) { return a.fraction<b.fraction; });
        if (fraction<farthest->fraction) *farthest={shape,fraction};
    }
};
}
struct LiquidEffects::Impl {
    struct Drop {
        std::uint64_t id;
        float radius, age = 0;
        glm::vec3 previous{0};
        std::string liquidId;
    };
    struct Stain { LiquidStain pose; float age = 0; };
    std::shared_ptr<PhysicsWorld> world;
    BoxLayer bodies;
    bool replica;
    std::uint64_t nextId = 1;
    std::vector<Drop> active;
    std::vector<Stain> landed;
    std::vector<LiquidDropPose> replicaDrops;
    std::vector<LiquidStain> replicaStains;
    Absorb absorber;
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
    bool absorb(const Drop& drop,b3BodyId body,const std::vector<b3ContactData>& contacts,int contactCount) {
        if (!absorber) return false;
        AbsorptionQuery query;
        auto filter=b3DefaultQueryFilter(); filter.maskBits=absorbentBodyCategory;
        const b3Vec3 zero{};
        const b3ShapeProxy sphere{&zero,1,drop.radius};
        const auto current=vector(b3Body_GetPosition(body));
        const auto motion=current-drop.previous;
        if (glm::dot(motion,motion)>1e-12f)
            b3World_CastShape(world->id(),{drop.previous.x,drop.previous.y,drop.previous.z},&sphere,
                {motion.x,motion.y,motion.z},filter,
                [](b3ShapeId shape,b3Pos,b3Vec3,float fraction,std::uint64_t,int,int,void* context) {
                    static_cast<AbsorptionQuery*>(context)->add(shape,fraction); return 1.f;
                },&query);
        // Casting omits initial overlap. This also catches a cloth part moved
        // over a parcel by the hand, whose temporary hold disables contacts.
        b3World_OverlapShape(world->id(),{current.x,current.y,current.z},&sphere,filter,
            [](b3ShapeId shape,void* context) {
                static_cast<AbsorptionQuery*>(context)->add(shape,1.f); return true;
            },&query);
        for (int index=0;index<contactCount;++index) {
            const auto& contact=contacts[static_cast<std::size_t>(index)];
            const auto shape=B3_ID_EQUALS(b3Shape_GetBody(contact.shapeIdA),body) ? contact.shapeIdB : contact.shapeIdA;
            if (!(b3Shape_GetFilter(shape).categoryBits&absorbentBodyCategory)) continue;
            for (int manifold=0;manifold<contact.manifoldCount;++manifold) {
                const auto& surface=contact.manifolds[manifold];
                for (int point=0;point<surface.pointCount;++point)
                    if (surface.points[point].separation<=.002f) query.add(shape,1.f);
            }
        }
        std::sort(query.hits.begin(),query.hits.begin()+static_cast<std::ptrdiff_t>(query.count),
            [](const auto& a,const auto& b) { return a.fraction<b.fraction; });
        for (std::size_t index=0;index<query.count;++index) {
            const auto shape=query.hits[index].shape;
            if (b3Shape_IsValid(shape) && absorber(PhysicsProp(world,b3Shape_GetBody(shape)),shape,drop.liquidId)) return true;
        }
        return false;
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
            if (absorb(drop,body,contacts,count)) { remove(index); continue; }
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
            if (landedNow || drop.age>10) remove(index);
            else { drop.previous=vector(b3Body_GetPosition(body)); ++index; }
        }
    }
};
LiquidEffects::LiquidEffects(std::shared_ptr<PhysicsWorld> world,bool replica)
    : impl_(std::make_unique<Impl>(std::move(world),replica)) {}
LiquidEffects::~LiquidEffects() = default;
bool LiquidEffects::emit(glm::vec3 point,glm::vec3 velocity,float litres,float densityKgPerLitre,std::string_view liquidId) {
    if (impl_->replica || impl_->active.size()>=dropCapacity) return false;
    if (!finite(point) || !finite(velocity) || !std::isfinite(litres) || litres<=0 || litres>pourLitres+.000001f ||
        !std::isfinite(densityKgPerLitre) || densityKgPerLitre<=0 || !validLiquid(liquidId))
        throw std::invalid_argument("Invalid poured liquid parcel");
    const float radius=std::cbrt(litres*.001f*3/(4*pi));
    BoxSpawnMotion motion; motion.velocity=velocity; motion.mass=litres*densityKgPerLitre;
    motion.continuous=true; motion.friction=.5f; motion.filter={liquidDropCategory,ordinaryBodyCategory|absorbentBodyCategory,0};
    const auto index=impl_->bodies.addCompound(point,{{PropColliderShape::Sphere,{},glm::vec3(radius),0}},motion);
    impl_->world->impacts().untrack(impl_->bodies.prop(index).body());
    impl_->active.push_back({impl_->nextId++,radius,0,point,std::string(liquidId)});
    return true;
}
void LiquidEffects::setAbsorber(Absorb absorb) { impl_->absorber=std::move(absorb); }
void LiquidEffects::prepare(PhysicsScene& scene) {
    if (!impl_->replica) scene.prepare(impl_->bodies);
}
std::vector<LiquidDropPose> LiquidEffects::drops() const {
    if (impl_->replica) return impl_->replicaDrops;
    std::vector<LiquidDropPose> result; result.reserve(impl_->active.size());
    for (std::size_t index=0;index<impl_->active.size();++index)
        result.push_back({impl_->active[index].id,impl_->bodies.pose(index).center,impl_->active[index].radius,impl_->active[index].liquidId});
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
        if (!drop.id || !finite(drop.center) || !std::isfinite(drop.radius) || drop.radius<=0 || drop.radius>.1f || !validLiquid(drop.liquidId))
            throw std::invalid_argument("Invalid liquid droplet snapshot");
    for (const auto& stain:stains)
        if (!finite(stain.point) || !finite(stain.normal) || std::abs(glm::length(stain.normal)-1)>.001f ||
            !std::isfinite(stain.radius) || stain.radius<=0 || stain.radius>1 ||
            !std::isfinite(stain.opacity) || stain.opacity<0 || stain.opacity>1)
            throw std::invalid_argument("Invalid liquid stain snapshot");
    impl_->replicaDrops=std::move(drops); impl_->replicaStains=std::move(stains);
}
} // namespace viewer
