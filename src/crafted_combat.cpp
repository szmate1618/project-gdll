#include "crafted_combat.hpp"
#include "crafted_melee_geometry.hpp"
#include "crafted_swing.hpp"
#include "melee_swing.hpp"
#include "melee_windows.hpp"
#include "window_layer.hpp"
#include "vehicle_layer.hpp"
#include "melee_thrust.hpp"
#include "collision_world.hpp"
#include "dog_hit_query.hpp"
#include "zombie_melee_query.hpp"
#include "zombie_layer.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
enum class ContactType { World, Zombie, Dog };
struct CraftedContact {
    ContactType type;
    float fraction;
    glm::vec3 point,direction,normal;
    std::size_t id=0;
    std::optional<ZombieHitClaim> body;
};
glm::vec3 direction(const MeleeSweep& sweep,glm::vec3 fallback) {
    glm::vec3 movement(0);
    for (int point=0;point<sweep.count;++point) movement+=sweep.to[point]-sweep.from[point];
    return glm::length(movement)>1e-6f ? glm::normalize(movement) : fallback;
}
}
void CraftedCombat::update(SwordMelee& swing,const Item& item,const Camera& camera,double seconds,
        double animationSeconds,const CollisionWorld& world,ZombieLayer* zombies,DogLayer* dogs,
        glm::vec3 playerVelocity) {
    if (item.grips().empty()) return;
    update(swing,item,item.grips().front(),camera,seconds,animationSeconds,world,zombies,dogs,playerVelocity);
}
void CraftedCombat::update(SwordMelee& swing,const Item& item,const ItemGrip& grip,const Camera& camera,double seconds,
        double animationSeconds,const CollisionWorld& world,ZombieLayer* zombies,DogLayer* dogs,
        glm::vec3 playerVelocity) {
    if (!std::isfinite(seconds) || !std::isfinite(animationSeconds) ||
        item.inventory().model.parts.empty()) return;
    if (!std::isfinite(swing.startedAt())) { startedAt_=swing.startedAt(); return; }
    if (startedAt_!=swing.startedAt()) {
        startedAt_=swing.startedAt(); sampled_=swordWindupSeconds; stopped_=false;
        initialOverlaps_ = {};
    }
    if (stopped_) return;
    const float end=std::clamp(static_cast<float>(swing.elapsed(seconds)),swordWindupSeconds,swordWindupSeconds+swordCutSeconds);
    if (end<=sampled_) return;
    const auto parts=craftedMeleeParts(item.inventory().model,grip);
    const auto properties=craftedSwingProperties(item.inventory().model,grip);
    float reach=1.2f;
    for (const auto& part:parts) for (const auto point:part) reach=std::max(reach,glm::length(point)+1.2f);
    std::vector<std::size_t> candidates;
    // Actor indexes store roots near the feet, below a head-height weapon arc.
    if (zombies) zombies->queryLivingNear(camera.position(),reach + 2.f,candidates);
    ZombieMeleeQuery zombieContacts(zombies,candidates,animationSeconds);
    DogMeleeQuery dogContacts(dogs,camera.position(),reach,animationSeconds);
    const auto minimum=camera.position()-glm::vec3(reach),maximum=camera.position()+glm::vec3(reach);
    auto solids=meleeSceneFaces(world,minimum,maximum);
    for (const auto& [id,trunk]:world.staticTrunks(minimum,maximum)) {
        (void)id;
        const std::array<glm::vec3,2> points{{trunk.base+glm::vec3(0,trunk.radius,0),
            trunk.base+glm::vec3(0,trunk.height-trunk.radius,0)}};
        solids.push_back(meleeCollider(points.data(),2,trunk.radius,glm::dmat4(1)));
    }
    const auto eyeToWorld=glm::inverse(camera.view());
    const auto frame=[&](float elapsed) {
        auto pose=swing.pose(startedAt_); pose.elapsed=elapsed;
        return eyeToWorld*swordTransform(pose);
    };
    auto previous=frame(sampled_);
    if (!initialOverlaps_.captured()) {
        std::vector<MeleeSweep> shapes;
        for (const auto& part : parts)
            shapes.push_back(meleeSweep(part.data(), static_cast<int>(part.size()), previous, previous));
        initialOverlaps_.capture(std::move(shapes), zombieContacts, dogContacts);
    }
    initialOverlaps_.excludeDogs(dogContacts);
    solids.erase(std::remove_if(solids.begin(), solids.end(),
        [&](const auto& solid) { return initialOverlaps_.ignoresSolid(solid); }), solids.end());
    while (sampled_<end) {
        const float next=std::min(end,sampled_+1.f/360);
        const auto current=frame(next);
        std::optional<CraftedContact> first;
        const auto accept=[&](CraftedContact candidate) {
            if (!first || candidate.fraction<first->fraction ||
                (candidate.fraction==first->fraction && candidate.type<first->type)) first=std::move(candidate);
        };
        for (const auto& part:parts) {
            const auto shape=meleeSweep(part.data(),static_cast<int>(part.size()),previous,current);
            const auto motion=direction(shape,camera.direction());
            for (const auto& solid:solids) if (const auto hit=castMeleeShape(shape,solid))
                accept({ContactType::World,hit->fraction,hit->point,motion,hit->normal,0,{}});
            for (const auto& hit:zombieContacts.cast(shape,false)) {
                if (initialOverlaps_.ignoresZombie(hit.id)) continue;
                if (!world.lineOfSight(camera.position(),hit.hit.point) ||
                    !world.lineOfSight(hit.hit.point-motion*.02f,hit.hit.point)) continue;
                accept({ContactType::Zombie,hit.hit.fraction,hit.hit.point,motion,hit.hit.normal,hit.id,hit.body});
            }
            for (const auto& hit:dogContacts.cast(shape)) {
                if (!world.lineOfSight(camera.position(),hit.hit.point) ||
                    !world.lineOfSight(hit.hit.point-motion*.02f,hit.hit.point)) continue;
                accept({ContactType::Dog,hit.hit.fraction,hit.hit.point,motion,hit.hit.normal,hit.dog,{}});
            }
        }
        if (first) {
            const auto& hit=*first;
            if (hit.type==ContactType::Zombie) ++hitEvents_;
            sampled_=glm::mix(sampled_,next,hit.fraction);
            auto pose=swing.pose(startedAt_); pose.elapsed=sampled_;
            const auto motion=sampleMeleeAttack(pose,swing.playbackRate()).transformed(eyeToWorld);
            const auto velocity=playerVelocity+motion.velocityAt(hit.point);
            if (hit.type==ContactType::World) {
                const auto normal=glm::dot(hit.normal,velocity)>0?hit.normal:-hit.normal;
                const auto speed=glm::dot(velocity,normal);
                if (world.windows()) world.windows()->impact(hit.point,normal,speed,properties.massKg,
                    std::uint32_t(std::llround(seconds*60)));
                if (world.vehicles() && WindowLayer::hardImpact(speed,properties.massKg)) {
                    if (const auto pane=world.vehicles()->panelHit(hit.point-normal*.03f,normal,.06f))
                        world.vehicles()->breakPane(pane->car,pane->part);
                }
            }
            const auto targetVelocity=hit.type==ContactType::Zombie ? zombies->instances[hit.id].locomotionVelocity :
                hit.type==ContactType::Dog ? dogs->instances[hit.id].locomotionVelocity : glm::vec3(0);
            const auto impact=pose.attack==MeleeAttack::Thrust ?
                meleeThrustImpact(motion,properties.massKg,playerVelocity-targetVelocity,hit.normal) :
                meleeSwingImpact(motion,properties,hit.point,playerVelocity-targetVelocity,hit.normal);
            const float damage=item.inventory().meleeDamage.value_or(impact.damage);
            const auto incoming=glm::length(velocity-targetVelocity)>1e-6f ?
                glm::normalize(velocity-targetVelocity) : hit.direction;
            if (hit.type==ContactType::Zombie && hit.body && !zombies->instances[hit.id].ragdoll) {
                if (zombies->applyBluntHit(*hit.body,hit.point,incoming,damage,animationSeconds,world))
                    zombies->applyImpact(hit.id, {impact.impulse, hit.point}, animationSeconds);
            } else if (hit.type==ContactType::Dog) dogs->damage(hit.id,damage);
            swing.stopAt(sampled_); stopped_=true;
            return;
        }
        previous=current; sampled_=next;
    }
}
}
