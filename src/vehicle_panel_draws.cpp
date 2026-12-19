#include "vehicle_panel_draws.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <stdexcept>

namespace viewer {
void VehiclePanelDraws::update(const VehiclePanelLayout& layout,const VehiclePanels& next) {
    if (state==next) return;
    state=next;
    cuts.clear();
    passes.clear();
    if (!state.changed()) return;
    constexpr float uncut=-100;
    passes.push_back({glm::mat4(1),0,uncut});
    for (const auto& a:layout.areas) {
        const bool broken=state.brokenPane(a.part);
        const float slide=state.slide(a.part);
        const bool moving=a.hinge!=VehiclePart::None && state.travel[partIndex(a.hinge)];
        if (!moving && !broken && !slide) continue;
        const float pass=broken ? -1.f : float(1+partIndex(slide ? a.part : a.hinge));
        // Rows map the original chassis position to fractional width, height
        // and signed depth. Pane masks take priority over metal underneath.
        const auto row=[&](glm::vec3 axis){ cuts.emplace_back(axis,-glm::dot(a.base,axis)); };
        row(a.across/glm::dot(a.across,a.across));
        row(a.heightAxis());
        row(a.normal()/a.depth);
        cuts.emplace_back(a.left,a.right-1.f,pass,0);
        if (broken || std::any_of(passes.begin(),passes.end(),[&](const Pass& p){return p.id==pass;})) continue;
        const auto hinge=layout.hingeTransform(a.hinge,state);
        passes.push_back({glm::translate(hinge,-slide*a.up),pass,slide ? a.base.y+slide*a.up.y : uncut});
    }
    if (cuts.size()>80) throw std::logic_error("Too many vehicle panel masks");
}
}
