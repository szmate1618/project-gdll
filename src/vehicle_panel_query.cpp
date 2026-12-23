#include "vehicle_layer.hpp"
#include "vehicle_collision.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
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
        // The standing/prop hull stays solid for walking. For hands and
        // bullets only, let rays through its original door and glass openings.
        // This keeps the roof, bonnet and pillars in front of far-side glass.
        b3RayCastInput input{};
        input.origin={start.x,start.y,start.z};
        input.translation={ray.x*reach,ray.y*reach,ray.z*reach};
        input.maxFraction=1;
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
                const auto outside=start+ray*span;
                b3RayCastInput back{};
                back.origin={outside.x,outside.y,outside.z};
                back.translation={-ray.x*span,-ray.y*span,-ray.z*span};
                back.maxFraction=1;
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
            const auto leaf=layout.posed(area,state);
            const auto d=leaf.intersect(start,ray,reach);
            if (!d || (nearest && *d>=reach)) continue;
            if (!vehicleGlass(area.part)) {
                // A frame must never fill a hole left by a broken or lowered
                // pane. Test its original aperture in the closed frame.
                const auto point=area.base+glm::transpose(glm::mat3(layout.hingeTransform(area.hinge,state)))*
                    (start+ray*(*d)-leaf.base);
                if (std::any_of(layout.areas.begin(),layout.areas.end(),[&](const auto& glass){
                    return vehicleGlass(glass.part) && glass.hinge==area.hinge && glass.contains(point);
                })) continue;
            }
            reach=*d;
            nearest=VehiclePanelHit{id,area.part,origin+direction*reach,reach};
        }
    }
    return nearest;
}
}
