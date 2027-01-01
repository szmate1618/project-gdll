#include "ground_items.hpp"
#include "liquid_geometry.hpp"
#include "item_model_geometry.hpp"
#include "inventory/item_mass.hpp"
#include "physics_impacts.hpp"
#include "collision_world.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
glm::vec3 modelCenter(const Item& item) {
    if (item.inventory().model.parts.empty()) return {};
    const auto bounds=itemModelBounds(item.inventory().model);
    return (bounds.minimum+bounds.maximum)*.5f;
}
}
void GroundItems::syncLiquidContainer(std::size_t index) {
    auto& entry=entries_.at(index);
    const auto& config=entry.item.inventory().liquidContainer;
    if (!config) return;
    if (entry.weapon && entry.item.liquidFillLitres()<=0) entry.weapon->loaded=0;
    auto& opening=liquidOpenings_[entry.id];
    if (b3Shape_IsValid(opening.sensor)) return;
    // The opening is created at spawn and rebuilt with every fill change.
    const auto body=bodies_.prop(index).body();
    bodies_.physicsWorld()->impacts().setLiquidFill(body,entry.item.liquidFillLitres()/config->capacityLitres);
    const auto center=modelCenter(entry.item);
    std::vector<b3Vec3> points;
    for (const float height:{config->top-config->openingDepth,config->top+config->rimHeight})
        for (const auto point:config->opening) points.push_back({point.x-center.x,height-center.y,point.y-center.z});
    auto* hull=b3CreateHull(points.data(),static_cast<int>(points.size()),static_cast<int>(points.size()));
    if (!hull) throw std::runtime_error("Cannot create liquid opening collider");
    auto definition=b3DefaultShapeDef();
    definition.isSensor=true; definition.density=0;
    definition.filter={liquidOpeningCategory,0,0};
    opening.sensor=b3CreateHullShape(body,&definition,hull);
    b3DestroyHull(hull);
    if (!b3Shape_IsValid(opening.sensor)) throw std::runtime_error("Cannot attach liquid opening collider");
}
bool GroundItems::setLiquidFill(std::uint64_t id,float litres) {
    for (std::size_t index=0;index<entries_.size();++index) {
        auto& entry=entries_[index];
        if (entry.id!=id) continue;
        if (!entry.item.inventory().liquidContainer) return false;
        Item updated=entry.item;
        try { updated=entry.item.withLiquidFill(litres); }
        catch (const std::invalid_argument&) { return false; }
        bodies_.replaceColliders(index,bodies_.colliders(index),itemMassKg(updated,entry.quantity));
        entry.item=std::move(updated);
        syncLiquidContainer(index);
        refreshAbsorbentShapes(index);
        return true;
    }
    return false;
}
void GroundItems::prepareLiquids() {
    for (std::size_t index=0;index<entries_.size();++index) {
        auto& entry=entries_[index];
        const auto& config=entry.item.inventory().liquidContainer;
        if (!config || entry.item.liquidFillLitres()<=0) continue;
        syncLiquidContainer(index);
        auto& opening=liquidOpenings_.at(entry.id);
        const auto pose=bodies_.pose(index);
        const float fill=entry.item.liquidFillLitres();
        if (opening.fill!=fill || std::abs(glm::dot(opening.rotation,pose.rotation))<.9999999f) {
            const auto geometry=liquidGeometry(*config,fill,pose.rotation);
            opening.rotation=pose.rotation; opening.fill=fill;
            opening.wet=geometry.openingWet; opening.pourPoint=geometry.pourPoint;
        }
        if (!opening.wet) continue;
        const float amount=std::min(LiquidEffects::pourLitres,fill);
        const auto local=opening.pourPoint-modelCenter(entry.item);
        const auto state=bodies_.prop(index).pointState(local);
        // Start just beyond the aperture; only scenery collides with parcels,
        // so the containing shell cannot catch its own freshly poured liquid.
        const auto outward=pose.rotation*glm::vec3(0,1,0);
        if (!liquidEffects_->emit(state.point+outward*.006f,state.velocity+outward*.1f,amount,config->densityKgPerLitre,config->liquidId)) continue;
        setLiquidFill(entry.id,std::max(0.f,fill-amount));
    }
}
std::vector<LiquidDropPose> GroundItems::liquidDrops() const { return liquidEffects_->drops(); }
std::vector<LiquidStain> GroundItems::liquidStains() const { return liquidEffects_->stains(); }
void GroundItems::setLiquidEffects(std::vector<LiquidDropPose> drops,std::vector<LiquidStain> stains) {
    liquidEffects_->synchronize(std::move(drops),std::move(stains));
}
void GroundItems::addStartingLiquids(const PlayerInventory& catalog,const CollisionWorld& collision,glm::vec3 feet,glm::vec3 forward) {
    forward.y=0;
    forward=glm::length(forward)>.001f ? glm::normalize(forward) : glm::vec3(0,0,-1);
    const auto right=glm::cross(forward,glm::vec3(0,1,0));
    const char* definitions[]={"gasoline_can","bottle"};
    for (std::size_t index=0;index<2;++index) {
        const auto* item=catalog.definition(definitions[index]);
        if (!item) continue;
        const auto bounds=itemModelBounds(item->inventory().model);
        auto point=feet+forward*1.1f+right*(.25f+float(index)*.35f);
        const auto ground=collision.staticGroundAt(point.x,point.z,feet.y-.5f,feet.y+1);
        if (!ground) continue;
        point.y=ground->height+(bounds.maximum.y-bounds.minimum.y)*.5f+.01f;
        add(*item,0,{},point);
    }
    // Keep even the outermost can inside the 2 m pickup ray from standing eye height.
    constexpr std::array freePlayCans{"spray_red","spray_yellow","spray_blue","spray_white","spray_black"};
    for (std::size_t i=0; i<freePlayCans.size(); ++i) {
        const auto* can=catalog.definition(freePlayCans[i]);
        if (!can || std::any_of(catalog.items().begin(), catalog.items().end(), [&](const auto& entry) {
            return entry.second.prototype() == can->prototype();
        })) continue;
        auto point=feet+forward*.92f-right*(.12f+.135f*i);
        const auto ground=collision.staticGroundAt(point.x,point.z,feet.y-.5f,feet.y+1);
        if (!ground) continue;
        point.y=ground->height+.105f;
        add(*can,0,{},point);
    }
}
} // namespace viewer
