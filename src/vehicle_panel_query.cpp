#include "vehicle_layer.hpp"
#include "vehicle_collision.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
// The box-shaped truck cabs sit up to 7 cm beyond the sloping windshield's
// fitted depth. Use this extra margin only to find possible apertures.
constexpr float sightHullMargin=.075f;

std::optional<float> panelDistance(const VehiclePanelLayout& layout, const VehiclePanels& state,
                                   const VehiclePanelArea& area, glm::vec3 start, glm::vec3 ray, float reach) {
    const auto leaf=layout.posed(area,state);
    const auto d=leaf.intersect(start,ray,reach);
    if (!d || vehicleGlass(area.part)) return d;
    // Test the aperture in the closed frame. Glass moves with the door
    // but sliding or breaking it never changes the surrounding metal.
    const auto point=area.base+glm::transpose(glm::mat3(layout.hingeTransform(area.hinge,state)))*
        (start+ray*(*d)-leaf.base);
    for (const auto& glass:layout.areas)
        if (vehicleGlass(glass.part) && glass.hinge==area.hinge && glass.contains(point)) return {};
    return d;
}

b3RayCastInput hullRay(glm::vec3 start, glm::vec3 delta) {
    b3RayCastInput input{};
    input.origin={start.x,start.y,start.z};
    input.translation={delta.x,delta.y,delta.z};
    input.maxFraction=1;
    return input;
}

bool internalFace(const VehicleCollision& car, const b3CastOutput& hit) {
    // The upper and lower hulls meet inside the cabin. Test a point 1 mm
    // outside this face so their join doesn't become a shelf across the seats.
    b3RayCastInput probe{};
    probe.origin=b3MulAdd(hit.point,.001f,hit.normal);
    for (const auto& part:car.body)
        if (b3AABB_Contains(part.bounds,{probe.origin,probe.origin}) &&
            b3RayCastHull(part.hull.get(),&probe).hit) return true;
    return false;
}
}

bool VehicleLayer::blocksSight(glm::vec3 origin, glm::vec3 target) const {
    if (!count()) return false;
    const auto length=glm::distance(origin,target);
    if (!(length>.002f && std::isfinite(length))) return false;
    for (const auto id:panelCandidates(origin,target,.65f)) {
        const auto& car=collision(id);
        const auto& layout=car.panels;
        const auto& state=panels(id);
        const auto chassis=pose(id).chassis;
        const auto inverse=glm::conjugate(chassis.rotation);
        const auto start=inverse*(origin-chassis.center), end=inverse*(target-chassis.center);
        const auto ray=(end-start)/length;
        const auto forward=hullRay(start,end-start), backward=hullRay(end,start-end);
        const auto opaque=[&](const b3CastOutput& hit) {
            // Fraction zero is initial overlap, e.g. the driver inside the cab.
            if (!hit.hit || hit.fraction==0) return false;
            // Only cut the walking hull where the ray crosses an original
            // aperture. The hull tolerance alone would see through sills.
            const glm::vec3 point(hit.point.x,hit.point.y,hit.point.z);
            for (const auto& a:layout.areas)
                if (a.contains(point,sightHullMargin) && a.intersect(start,ray,length)) return false;
            return !internalFace(car,hit);
        };
        for (const auto& body:car.body) {
            const auto entry=b3RayCastHull(body.hull.get(),&forward);
            if (!entry.hit) continue;
            // A clear near window can still line up with a far pillar or roof.
            if (opaque(entry) || opaque(b3RayCastHull(body.hull.get(),&backward))) return true;
        }
        for (const auto& area:layout.areas)
            if (!vehicleGlass(area.part) && panelDistance(layout,state,area,start,ray,length)) return true;
    }
    return false;
}

std::optional<VehiclePanelHit> VehicleLayer::panelHit(glm::vec3 origin,glm::vec3 direction,float reach,
                                                       std::optional<std::size_t> raisedGlassCar) const {
    const float length=glm::length(direction);
    if (!(length>0 && std::isfinite(length) && reach>0 && std::isfinite(reach) && std::isfinite(glm::length(origin))))
        return {};
    direction/=length;
    std::optional<VehiclePanelHit> nearest;
    for (const auto id:panelCandidates(origin,origin+direction*reach,.65f)) {
        const auto& layout=panelLayout(id);
        if (layout.areas.empty()) continue;
        auto state=panels(id);
        if (id==raisedGlassCar) {
            for (auto i=partIndex(VehiclePart::LeftGlass);i<state.travel.size();++i)
                state.travel[i]=0;
        }
        const auto chassis=pose(id).chassis;
        const auto inverse=glm::conjugate(chassis.rotation);
        const auto start=inverse*(origin-chassis.center), ray=inverse*direction;
        auto input=hullRay(start,ray*reach);
        const float range=reach;
        for (const auto& body:collision(id).body) {
            const auto hit=b3RayCastHull(body.hull.get(),&input);
            if (!hit.hit) continue;
            float distance=hit.fraction*range;
            if (hit.fraction==0) {
                // Box3D reports initial overlap for a ray from a seat.
                // Intersect the actual exit face so the roof and pillars
                // still stop the ray while a pane can be hit from inside.
                const float span=2*collision(id).radius+.1f;
                const auto back=hullRay(start+ray*span,-ray*span);
                const auto exit=b3RayCastHull(body.hull.get(),&back);
                if (!exit.hit) continue;
                distance=(1-exit.fraction)*span;
                if (distance>reach) continue;
            }
            const auto point=start+ray*distance;
            if (std::any_of(layout.areas.begin(),layout.areas.end(),
                    [&](const auto& a){return a.contains(point,.045f);})) continue;
            input.maxFraction=distance/range;
            reach=distance;
            nearest=VehiclePanelHit{id,VehiclePart::None,origin+direction*reach,reach};
        }
        for (const auto& area:layout.areas) {
            // A broken slider still owns this control area. It consumes
            // Enter without falling through to the driver's controls.
            if (state.brokenPane(area.part) && !(id==raisedGlassCar && vehicleSlider(area.part))) continue;
            const auto d=panelDistance(layout,state,area,start,ray,reach);
            if (!d || (nearest && *d>=reach)) continue;
            reach=*d;
            nearest=VehiclePanelHit{id,area.part,origin+direction*reach,reach};
        }
    }
    return nearest;
}
}
