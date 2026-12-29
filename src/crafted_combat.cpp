#include "crafted_combat.hpp"
#include "crafted_melee_geometry.hpp"
#include "crafted_swing.hpp"
#include "melee_swing.hpp"
#include "melee_damage.hpp"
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
#include <optional>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
namespace {
enum class ContactType { World, Zombie, Dog };
struct CraftedContact {
    ContactType type;
    float fraction;
    glm::vec3 point,direction,normal;
    std::size_t id=0;
    std::optional<ZombieHitClaim> body;
    MeleeSurface surface=MeleeSurface::Blunt;
    int joint=-1;
    glm::vec3 surfaceAxis{0}; // World-space tangent of the touching edge or outward tip axis.
};
bool earlier(const CraftedContact& a,const CraftedContact& b) {
    if (a.fraction!=b.fraction) return a.fraction<b.fraction;
    if (a.type!=b.type) return a.type<b.type; // Scene cover wins a tie.
    // At a shared seam the solid guard blocks the blade, regardless of part order.
    if (a.surface!=b.surface) return a.surface==MeleeSurface::Blunt;
    if (a.id!=b.id) return a.id<b.id;
    return a.surface==MeleeSurface::Blade && a.joint>=0 && b.joint<0;
}

// Resolve cutting/piercing contact only on the part and actor that actually
// stopped the solid. A leading edge cannot reach past a guard or a nearer body.
void resolveSurface(CraftedContact& hit,const CraftedMeleePart& part,MeleeAttack attack,
                    const glm::mat4& previous,const glm::mat4& current,const ZombieMeleeQuery& contacts,
                    DogMeleeQuery& dogs,glm::vec3 eye,const CollisionWorld& world) {
    const bool thrust=attack==MeleeAttack::Thrust;
    if (thrust ? !part.thrustPoint : part.bladeEdges.empty()) return;
    // Interpolate the same vertex chords as the solid sweep, up to its stop.
    const auto stop=previous+(current-previous)*hit.fraction;
    // The solid has a flat cap and a finite thickness. Allow 3 mm for its
    // centreline to meet the skin. This does not move the stop or add to the lead.
    const auto skin=glm::translate(stop,thrust ? glm::vec3(0,.003f,0) : glm::vec3(.003f,0,0));
    const auto visible=[&](std::size_t id,glm::vec3 point) {
        return id==hit.id && world.lineOfSight(eye,point) && world.lineOfSight(hit.point,point);
    };
    std::optional<CraftedContact> surface;
    float firstFraction=2.f;
    std::optional<ZombieMeleeContact> joint;
    const auto touch=[&](const MeleeSweep& sweep,glm::vec3 axis) {
        bool touched=false;
        const auto record=[&](std::size_t id,const MeleeSweepHit& contact,std::optional<ZombieHitClaim> body,int jointId) {
            if (!visible(id,contact.point)) return;
            touched=true;
            if (contact.fraction>=firstFraction) return;
            firstFraction=contact.fraction;
            surface=hit;
            surface->point=contact.point;
            surface->body=body;
            surface->joint=jointId;
            surface->surface=thrust ? MeleeSurface::ThrustPoint : MeleeSurface::Blade;
            surface->surfaceAxis=glm::mat3(stop)*axis;
        };
        if (hit.type==ContactType::Zombie) {
            for (const auto& candidate:contacts.cast(sweep,false))
                record(candidate.id,candidate.hit,candidate.body,candidate.joint);
        } else {
            for (const auto& candidate:dogs.cast(sweep)) record(candidate.dog,candidate.hit,{},-1);
        }
        return touched;
    };
    if (thrust) {
        glm::vec3 centre(0);
        for (const auto vertex:part.solid) centre+=vertex;
        centre/=float(part.solid.size());
        touch(meleeSweep(&*part.thrustPoint,1,previous,skin),*part.thrustPoint-centre);
    } else {
        const auto ahead=glm::translate(stop,glm::vec3(meleeBladeLead,0,0));
        for (const auto& edge:part.bladeEdges) {
            if (!touch(meleeSweep(edge.data(),2,previous,skin),edge[1]-edge[0]) || hit.type!=ContactType::Zombie)
                continue;
            // Advance the entire finite edge through the skin along swing +X.
            // A joint anywhere on that line wins over the outer body.
            for (const auto& candidate:contacts.cast(meleeSweep(edge.data(),2,stop,ahead),true))
                if (visible(candidate.id,candidate.hit.point) && (!joint || candidate.hit.fraction<joint->hit.fraction))
                    joint=candidate;
        }
    }
    if (!surface) return;
    hit=*surface;
    if (joint) {
        hit.body=joint->body;
        hit.joint=joint->joint;
        hit.point=joint->hit.point;
    }
}

void strikeZombie(ZombieLayer& zombies,const CraftedContact& hit,glm::vec3 incoming,
                  float damage,const BluntImpact& impact,double seconds,const CollisionWorld& world,
                  CraftedCombat::Response response,std::uint32_t attacker) {
    const auto& target=zombies.instances[hit.id];
    if (target.ragdoll) return;
    if (hit.surface==MeleeSurface::Blade && hit.joint>=0 &&
        zombies.severJoint(hit.id,hit.joint,hit.point,incoming,seconds,world)) return;
    auto body=hit.body;
    if (hit.joint>=0) {
        // Joint spheres can project beyond the ordinary body capsules. A blunt
        // contact there still transfers its impact to the corresponding limb.
        const auto& joint=zombies.dismembermentAssets.at(target.asset).joints.at(hit.joint);
        body.emplace();
        body->zombie=static_cast<std::uint32_t>(hit.id);
        body->bone=static_cast<std::int16_t>(joint.bone);
    }
    if (!body || !zombies.applyMeleeBodyHit(*body,hit.point,incoming,damage,seconds,world,hit.surface)) return;
    if (response==CraftedCombat::Response::Physical) zombies.meleeHit(hit.id,impact.impulse,hit.point,seconds,attacker);
    else zombies.applyImpact(hit.id, {impact.impulse,hit.point},seconds);
}

glm::vec3 direction(const MeleeSweep& sweep,glm::vec3 fallback) {
    glm::vec3 movement(0);
    for (int point=0;point<sweep.count;++point) movement+=sweep.to[point]-sweep.from[point];
    return glm::length(movement)>1e-6f ? glm::normalize(movement) : fallback;
}
}
void CraftedCombat::update(SwordMelee& swing,const Item& item,const Camera& camera,double seconds,
        double animationSeconds,const CollisionWorld& world,ZombieLayer* zombies,DogLayer* dogs,
        glm::vec3 playerVelocity,std::uint32_t attacker) {
    if (item.grips().empty()) return;
    update(swing,item,item.grips().front(),camera,seconds,animationSeconds,world,zombies,dogs,
           playerVelocity,Response::Physical,attacker);
}
void CraftedCombat::update(SwordMelee& swing,const Item& item,const ItemGrip& grip,const Camera& camera,double seconds,
        double animationSeconds,const CollisionWorld& world,ZombieLayer* zombies,DogLayer* dogs,
        glm::vec3 playerVelocity,Response response,std::uint32_t attacker) {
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
    const auto& model=item.inventory().model;
    const auto parts=craftedMeleeParts(model,grip);
    const auto properties=craftedSwingProperties(model,grip);
    const auto attack=swing.pose(startedAt_).attack;
    float reach=1.2f;
    for (const auto& part:parts) for (const auto point:part.solid) reach=std::max(reach,glm::length(point)+1.2f);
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
            shapes.push_back(meleeSweep(part.solid.data(), static_cast<int>(part.solid.size()), previous, previous));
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
            if (!first || earlier(candidate,*first)) first=std::move(candidate);
        };
        for (const auto& part:parts) {
            const auto shape=meleeSweep(part.solid.data(),static_cast<int>(part.solid.size()),previous,current);
            const auto motion=direction(shape,camera.direction());
            for (const auto& solid:solids) if (const auto hit=castMeleeShape(shape,solid))
                accept({ContactType::World,hit->fraction,hit->point,motion,hit->normal,0,{}});
            std::optional<CraftedContact> actor;
            for (const auto& hit:zombieContacts.cast(shape,false)) {
                if ((first && first->fraction<hit.hit.fraction) || (actor && actor->fraction<hit.hit.fraction)) continue;
                if (initialOverlaps_.ignoresZombie(hit.id)) continue;
                if (!world.lineOfSight(camera.position(),hit.hit.point) ||
                    !world.lineOfSight(hit.hit.point-motion*.02f,hit.hit.point)) continue;
                CraftedContact candidate{ContactType::Zombie,hit.hit.fraction,hit.hit.point,motion,hit.hit.normal,
                        hit.id,hit.body,MeleeSurface::Blunt,hit.joint};
                if (!actor || earlier(candidate,*actor)) actor=candidate;
            }
            for (const auto& hit:dogContacts.cast(shape)) {
                if (!world.lineOfSight(camera.position(),hit.hit.point) ||
                    !world.lineOfSight(hit.hit.point-motion*.02f,hit.hit.point)) continue;
                CraftedContact candidate{ContactType::Dog,hit.hit.fraction,hit.hit.point,motion,hit.hit.normal,hit.dog,{}};
                if (!actor || earlier(candidate,*actor)) actor=candidate;
            }
            if (actor) {
                if (item.inventory().meleeDamage!=0.f && (response==Response::Physical || actor->type==ContactType::Zombie))
                    resolveSurface(*actor,part,attack,previous,current,zombieContacts,dogContacts,camera.position(),world);
                accept(*actor);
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
            const float physicalDamage=response==Response::Physical && hit.surface!=MeleeSurface::Blunt ?
                meleeDamageFromEnergy(impact.energyJoules,hit.surface,
                    meleeAlignment(hit.surface,hit.surfaceAxis,velocity-targetVelocity,hit.normal)) :
                impact.damage;
            const float damage=item.inventory().meleeDamage.value_or(physicalDamage);
            const auto incoming=glm::length(velocity-targetVelocity)>1e-6f ?
                glm::normalize(velocity-targetVelocity) : hit.direction;
            if (hit.type==ContactType::Zombie)
                strikeZombie(*zombies,hit,incoming,damage,impact,animationSeconds,world,response,attacker);
            else if (hit.type==ContactType::Dog) dogs->damage(hit.id,damage);
            swing.stopAt(sampled_); stopped_=true;
            return;
        }
        previous=current; sampled_=next;
    }
}
}
