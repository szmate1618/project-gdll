#include "vehicle_panel_draws.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <stdexcept>

namespace viewer {
void VehiclePanelDraws::update(const VehiclePanelLayout& layout,const VehiclePanels& next,bool fromInside) {
    if (state==next && inside==fromInside) return;
    state=next;
    inside=fromInside;
    cuts.clear();
    passes.clear();
    if (!state.changed() && !inside) return;
    constexpr float uncut=-100;
    passes.push_back({glm::mat4(1),0,uncut});
    for (const auto& a:layout.areas) {
        // The painted glass is opaque from both sides. Only mask it for
        // the cabin camera. Physical pane state and exterior views persist.
        const bool hidden=state.brokenPane(a.part) || (inside && vehicleGlass(a.part));
        const float slide=state.slide(a.part);
        const bool moving=a.hinge!=VehiclePart::None && state.travel[partIndex(a.hinge)];
        if (!moving && !hidden && !slide) continue;
        const float pass=hidden ? -1.f : float(1+partIndex(slide ? a.part : a.hinge));
        // Rows map the original chassis position to fractional width, height
        // and signed depth. Pane masks take priority over metal underneath.
        const auto row=[&](glm::vec3 axis){ cuts.emplace_back(axis,-glm::dot(a.base,axis)); };
        row(a.across/glm::dot(a.across,a.across));
        row(a.heightAxis());
        row(a.normal()/a.depth);
        cuts.emplace_back(a.left,a.right-1.f,pass,0);
        if (hidden || std::any_of(passes.begin(),passes.end(),[&](const Pass& p){return p.id==pass;})) continue;
        const auto hinge=layout.hingeTransform(a.hinge,state);
        passes.push_back({glm::translate(hinge,-slide*a.up),pass,slide ? a.base.y+slide*a.up.y : uncut});
    }
    if (cuts.size()>80) throw std::logic_error("Too many vehicle panel masks");
}
}
