#include "vehicle_physics.hpp"
#include "vehicle_collision.hpp"
#include <algorithm>

namespace viewer {
namespace {
using glm::vec3;
constexpr auto cabinContents = ragdollBodyCategory | interiorBoxCategory;

// The broad phase alone can also cover the cargo bed or an item beside a
// tilted door. Test the oriented box against the actual shapes, even asleep.
bool overlapsBox(b3WorldId world, vec3 origin, glm::quat rotation, vec3 half,
                 std::uint64_t category, std::uint64_t mask) {
    b3Vec3 corners[8];
    for (int i=0;i<8;++i) {
        const auto p=rotation*vec3(i&1 ? half.x : -half.x, i&2 ? half.y : -half.y, i&4 ? half.z : -half.z);
        corners[i]={p.x,p.y,p.z};
    }
    const b3ShapeProxy proxy{corners,8,0};
    auto query=b3DefaultQueryFilter();
    query.categoryBits=category;
    query.maskBits=mask;
    bool found=false;
    b3World_OverlapShape(world,{origin.x,origin.y,origin.z},&proxy,query,
        [](b3ShapeId,void* context) {
            *static_cast<bool*>(context)=true;
            return false;
        },&found);
    return found;
}
} // namespace

bool VehiclePhysics::cabinHasContents() const {
    if (!collision.cabin) return false;
    const auto& cabin=*collision.cabin;
    const auto center=(cabin.maximum+cabin.minimum)*.5f;
    const auto p=b3Body_GetWorldPoint(body,{center.x,center.y,center.z});
    const auto q=b3Body_GetRotation(body);
    return overlapsBox(world.id(),{p.x,p.y,p.z},{q.s,q.v.x,q.v.y,q.v.z},
        (cabin.maximum-cabin.minimum)*.5f,vehicleCabinCategory,cabinContents);
}

void VehiclePhysics::setCabinContacts(bool enabled) {
    const bool active=!cabinSurfaces.empty();
    if (!collision.cabin || active==enabled) return;
    // Keep the solid exterior for walking, scene and vehicle collisions.
    // Cloth and canopy props carry extra classification bits on the same shape.
    auto exterior=filter;
    if (enabled) exterior.maskBits &= ~(cabinContents | absorbentBodyCategory | canopyBodyCategory);
    for (auto shape:cabinSolids) b3Shape_SetFilter(shape,exterior,true);
    if (enabled) {
        auto def=b3DefaultShapeDef();
        def.filter={vehicleCabinCategory,cabinContents,filter.groupIndex};
        def.baseMaterial.friction=.55f;
        def.density=0;
        def.updateBodyMass=false;
        for (const auto& hull:collision.cabin->surfaces)
            cabinSurfaces.push_back(b3CreateHullShape(body,&def,hull.get()));
    } else {
        for (auto shape:cabinSurfaces) b3DestroyShape(shape,false);
        cabinSurfaces.clear();
    }
    // As with door panels, refresh shape extents without changing inertia.
    if (detailed) b3Body_SetMassData(body,b3Body_GetMassData(body));
}

std::optional<BoxPose> VehicleLayer::cabinDrop(std::size_t car, std::size_t seat, vec3 size) const {
    const auto& cabin=collision(car).cabin;
    if (!cabin || seat>=config(car).seats.size()) return {};
    const auto chassis=pose(car).chassis;
    const auto world=physicsWorld()->id();
    const float x=config(car).seats[seat].eyePosition.x;

    // Lay the item flat. Long gear can span the cab instead of poking through
    // the front wall. The returned rotation still uses the item's own axes.
    std::array<int,3> axes{0,1,2};
    std::sort(axes.begin(),axes.end(),[&](int a,int b){return size[a]<size[b];});
    const auto up=glm::mat3(1)[axes[0]];
    const auto along=glm::mat3(1)[axes[2]];
    const auto flat=glm::quat_cast(glm::transpose(glm::mat3(glm::cross(up,along),up,along)));
    const vec3 half=vec3(size[axes[1]],size[axes[0]],size[axes[2]])*.5f;
    const auto at=[&](vec3 p,glm::quat orientation) {
        return BoxPose{car,chassis.center+chassis.rotation*p,size*.5f,chassis.rotation*orientation};
    };
    for (bool across:{false,true}) {
        const auto h=across ? vec3(half.z,half.y,half.x) : half;
        const auto lo=cabin->minimum+h+.015f, hi=cabin->maximum-h-.015f;
        if (glm::any(glm::greaterThan(lo,hi))) continue;
        const auto orientation=across ? glm::angleAxis(glm::half_pi<float>(),vec3(0,1,0))*flat : flat;
        // Search from the footwell upwards. Check seats, the fallen operator
        // and previously placed items before inserting the next physical body.
        for (float y=lo.y;y<=hi.y;y+=std::max(.10f,2*h.y+.01f))
            for (float side:{x,0.f,-x,lo.x,hi.x})
                for (float z=lo.z;z<=hi.z;z+=std::max(.12f,2*h.z+.01f)) {
                    const auto drop=at({std::clamp(side,lo.x,hi.x),y,z},orientation);
                    if (!overlapsBox(world,drop.center,chassis.rotation,h+.005f,
                                     interiorBoxCategory,cabinContents | vehicleCabinCategory)) return drop;
                }
    }
    // Never lose an oversized equippable or bury it in the chassis.
    auto deck=cabin->overflowDeck;
    deck.y+=half.y+.04f;
    while (deck.y<cabin->maximum.y && overlapsBox(world,at(deck,flat).center,chassis.rotation,
            half,interiorBoxCategory,cabinContents)) deck.y+=2*half.y+.04f;
    return at(deck,flat);
}
} // namespace viewer
