#include "spray_paint.hpp"
#include "collision_world.hpp"
#include "inventory/player_inventory.hpp"
#include "weapons.hpp"
#include "window_layer.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
std::optional<Contact> paintSurface(const CollisionWorld& world,glm::vec3 eye,glm::vec3 direction) {
    const auto hit=world.staticSurface(eye,eye+direction*sprayReach);
    if (!hit || !hit->paintable || glm::dot(hit->normal,direction)>-.12f || world.water().immersion(hit->point)>0 ||
        !world.clearShot(eye,hit->point)) return {};
    // Intact glazing shares the solid facade in the static BVH. Hinged
    // leaves must block the nozzle without receiving a world-space mark.
    if (auto* windows=world.windows())
        if (windows->pick(eye,direction,glm::distance(eye,hit->point)+.002f,false)) return {};
    return hit;
}
}

std::string sprayLabel(const Item& can) {
    return can.inventory().name+"  "+std::to_string(int(std::ceil(can.liquidFillLitres()*1000)))+" mL";
}

bool validPaintStroke(const PaintStroke& s) {
    return s.color<sprayColors.size() && s.radius>=.015f && s.radius<=.126f &&
        s.opacity>0 && s.opacity<=1 && glm::length(s.from-s.to)<=maxStrokeLength+.001f &&
        std::abs(glm::length(s.normal)-1)<.001f && std::abs(glm::dot(s.to-s.from,s.normal))<.006f;
}

std::optional<PaintStroke> SprayBrush::sample(const CollisionWorld& world,glm::vec3 eye,glm::vec3 direction,
                                              std::uint8_t color,float seconds) {
    const auto hit=paintSurface(world,eye,direction);
    if (!hit || color>=sprayColors.size() || !(seconds>0)) { lift(); return {}; }
    const auto p=hit->point;
    const auto radius=std::clamp(glm::distance(eye,p)*.0625f,.015f,.125f);
    PaintStroke stroke{p,p,hit->normal,radius,0,color};
    if (previous_ && previous_->color==color && glm::dot(previous_->normal,hit->normal)>.99f) {
        const auto delta=previous_->to-p;
        const float distance=glm::length(delta);
        bool connected=distance<=maxStrokeLength && std::abs(glm::dot(delta,hit->normal))<.005f;
        // A fast sweep may straddle a doorway, an inset pane or a foreground prop.
        const int steps=int(std::ceil(distance/.04f));
        for (int i=1;connected && i<steps;++i) {
            const auto target=p+delta*(float(i)/steps);
            const auto middle=paintSurface(world,eye,glm::normalize(target-eye));
            connected=middle && glm::distance(middle->point,target)<.007f;
        }
        if (connected) stroke.from=previous_->to;
    }
    // Normalize stationary buildup by time and moving coverage by distance.
    const float sweep=glm::length(p-stroke.from)/radius;
    stroke.opacity=std::min(.82f,1.f-std::exp(-seconds*13.f-.48f*sweep));
    previous_=stroke;
    return stroke;
}

std::optional<NoiseEvent> SprayEmitter::update(Weapons& weapons,PlayerInventory& inventory,
    const CollisionWorld& world,PaintLayer& layer,glm::vec3 eye,glm::vec3 direction,float seconds) {
    const auto* can=weapons.takeSprayInput() && !inventory.held() ? inventory.find(weapons.equipped().itemId) : nullptr;
    if (!can || can->sprayColor()==noSprayColor || firstSpraySlot+can->sprayColor()!=weapons.slot() ||
        !(seconds>0) || !(can->liquidFillLitres()>0)) {
        brush_.lift();
        active_=false;
        noiseDelay_=0;
        return {};
    }
    const auto color=can->sprayColor();
    const float left=can->liquidFillLitres()-seconds*(sprayCapacityLitres/sprayDurationSeconds);
    if (!inventory.setLiquidFill(weapons.equipped().itemId,left<.00001f ? 0.f : left)) return {};
    active_=true;
    if (const auto stroke=brush_.sample(world,eye,direction,color,seconds)) layer.strokes.push_back(*stroke);
    noiseDelay_-=seconds;
    if (noiseDelay_>0) return {};
    noiseDelay_=.25f;
    return NoiseEvent{eye,37.f};
}
} // namespace viewer
