#include "melee_windows.hpp"
#include "collision_world.hpp"
#include "melee_swing.hpp"
#include "window_layer.hpp"
#include "vehicle_layer.hpp"
#include <cmath>

namespace viewer {
namespace {
std::array<MeleeCollider,2> panel(glm::vec3 center,glm::vec3 right,glm::vec3 up) {
    const glm::vec3 points[]={center-right-up,center+right-up,center+right+up,center-right+up,center-right-up};
    return {meleeCollider(points,3,0,glm::dmat4(1)),meleeCollider(points+2,3,0,glm::dmat4(1))};
}
template<class Visit>
void carGlass(const CollisionWorld& world,glm::vec3 eye,float reach,Visit visit) {
    const auto* cars=world.vehicles();
    if (!cars) return;
    for (auto id:cars->panelCandidates(eye,eye,reach+.65f)) {
        const auto& layout=cars->panelLayout(id);
        const auto& state=cars->panels(id);
        const auto chassis=cars->pose(id).chassis;
        for (const auto& a:layout.areas) {
            if (!vehicleGlass(a.part) || state.brokenPane(a.part)) continue;
            const auto leaf=layout.posed(a,state);
            const auto point=[&](float u,float v){return chassis.center+chassis.rotation*leaf.point(u,v);};
            const glm::vec3 points[]{point(0,0),point(1,0),point(1,1),point(0,1),point(0,0)};
            const std::array<MeleeCollider,2> faces{meleeCollider(points,3,0,glm::dmat4(1)),
                                                  meleeCollider(points+2,3,0,glm::dmat4(1))};
            visit(std::uint32_t(id),a.part,chassis.rotation*leaf.normal(),faces);
        }
    }
}
}

MeleeWindows::MeleeWindows(const CollisionWorld& world,glm::vec3 eye) : world_(world),eye_(eye) {
    carGlass(world,eye,2.5f,[&](auto id,auto pane,auto normal,const auto& faces) {
        targets_.push_back({id,faces,normal,pane});
    });
    const auto* layer=world.windows();
    if (!layer) return;
    for (auto id:layer->intactLeaves(eye,2.5f)) {
        const auto leaf=layer->leaf(id);
        const auto half=leaf.halfGlass();
        targets_.push_back({id,panel(leaf.glassPoint(0,0),leaf.right*half.x,{0,half.y,0}),leaf.outward});
    }
}
void MeleeWindows::strike(const MeleeSweep& sweep,const MeleeSwingSample& motion,glm::vec3 velocity,
                          float mass,double seconds,float limit) const {
    auto* layer=world_.windows();
    for (const auto& target:targets_) {
        const bool car=vehicleGlass(target.pane);
        if (car ? world_.vehicles()->panels(target.id).brokenPane(target.pane) : layer->state(target.id).broken()) continue;
        for (const auto& face:target.faces) {
            const auto hit=castMeleeShape(sweep,face);
            if (!hit || hit->fraction>limit || hit->fraction<=0) continue;
            const auto incoming=motion.velocityAt(hit->point)+velocity;
            const float speed=std::abs(glm::dot(incoming,target.normal));
            if (!WindowLayer::hardImpact(speed,mass) || !world_.lineOfSight(eye_,hit->point)) continue;
            if (car) {
                world_.vehicles()->breakPane(target.id,target.pane);
                break;
            }
            if (layer->shatter({target.id,hit->point,0,true},incoming,std::uint32_t(std::llround(seconds*60)))) break;
        }
    }
}

std::vector<MeleeCollider> meleeSceneFaces(const CollisionWorld& world,glm::vec3 low,glm::vec3 high) {
    std::vector<MeleeCollider> result;
    carGlass(world,(low+high)*.5f,glm::length(high-low)*.5f,[&](auto,auto,auto,const auto& faces) {
        result.insert(result.end(),faces.begin(),faces.end());
    });
    const auto* layer=world.windows();
    for (const auto& face:world.staticFaces(low,high)) {
        if (const auto* parts=layer && face.windowWall!=SIZE_MAX ? layer->masonry(face) : nullptr) {
            for (const auto& part:*parts)
                result.push_back(meleeCollider(part.vertices.data(),3,0,glm::dmat4(1)));
        } else result.push_back(meleeCollider(face.vertices.data(),3,0,glm::dmat4(1)));
    }
    if (layer) for (auto id:layer->nearby(low,high)) {
        if (!layer->active(layer->building(id))) continue;
        for (const auto& box:layer->colliders(id)) {
            const auto faces=panel(box.center,box.rotation*glm::vec3(box.halfExtents.x,0,0),{0,box.halfExtents.y,0});
            result.insert(result.end(),faces.begin(),faces.end());
        }
    }
    return result;
}
} // namespace viewer
