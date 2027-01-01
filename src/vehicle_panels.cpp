#include "vehicle_panels.hpp"
#include "vehicle_config.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace viewer {
namespace {
using Part = VehiclePart;
using V = glm::vec3;
Part paired(Part first, unsigned side) { return Part(partIndex(first) + side); }

// Measured on the fitted LOD0 shells (X right, Y up, Z aft, metres).
// Side glass runs from the sloping A pillar to the back of the last light.
// Two-door cars have a fixed rear quarter frame, independent of seat count.
enum class Lid { Hatch, Boot, Front, None };
struct Fit {
    std::string_view id;
    float low, high, width, topWidth;
    float front, frontTop, back, backTop; // windscreen and backlight Z
    float doorStart, pillar, doorEnd, glassEnd;
    Lid lid;
    float center = 0;
};
constexpr Fit fits[] = {
    {"toyota_corolla_1999", .243f,.634f,.81f,.54f, -.8f,-.27f,1.98f,1.52f, -.69f,.65f,.65f,1.43f,Lid::Hatch,-.001f},
    {"volkswagen_golf_v_2006", .319f,.746f,.761f,.485f, -.91f,-.15f,1.98f,1.67f, -.76f,.47f,1.43f,1.43f,Lid::Hatch},
    {"mercedes_benz_s_500_1995", .293f,.743f,.928f,.745f, -1.08f,-.33f,1.95f,1.17f, -.94f,.16f,1.33f,1.33f,Lid::Boot,.003f},
    {"volvo_v70", .263f,.684f,.876f,.785f, -1.001f,-.351f,2.384f,2.203f, -.911f,.28f,1.142f,2.073f,Lid::Hatch,.003f},
    {"suzuki_grand_vitara_2000", .471f,1.008f,.889f,.669f, -.98f,-.37f,1.85f,1.58f, -.9f,.22f,1.1f,1.53f,Lid::Hatch,-.002f},
    {"ford_focus_2005", .255f,.625f,.829f,.829f, -1.26f,-.4f,2.21f,1.94f, -.94f,.21f,1.12f,1.82f,Lid::Hatch},
    {"volkswagen_golf_mk1_1983", .225f,.636f,.759f,.6f, -.88f,-.36f,1.79f,1.37f, -.73f,.52f,.52f,1.38f,Lid::Hatch,-.004f},
    {"lada_2107", .243f,.644f,.724f,.619f, -1.1f,-.71f,1.32f,.95f, -.97f,.04f,.98f,.98f,Lid::Boot},
    {"opel_astra_2008", .276f,.657f,.787f,.605f, -1.1f,-.38f,1.97f,1.65f, -.83f,.3f,1.28f,1.28f,Lid::Hatch},
    {"opel_corsa_b", .237f,.655f,.725f,.574f, -.96f,-.21f,1.69f,1.29f, -.75f,.45f,.45f,1.26f,Lid::Hatch},
    {"fiat_126p_maluch_basic", .173f,.543f,.634f,.489f, -.83f,-.44f,1.35f,.97f, -.67f,.33f,.33f,1.04f,Lid::Front,.035f},
    {"fiat_126p_maluch_flat", .182f,.546f,.631f,.485f, -.82f,-.43f,1.33f,.96f, -.66f,.33f,.33f,1.03f,Lid::Front,.034f},
    {"fiat_126p_maluch_tuned", .14f,.498f,.613f,.464f, -.82f,-.41f,1.39f,1.f, -.66f,.34f,.34f,1.05f,Lid::Front,.041f},
    {"volkswagen_passat_b8", .312f,.692f,.83f,.615f, -1.3f,-.46f,2.01f,1.11f, -1.02f,.15f,1.27f,1.27f,Lid::Boot},
    {"suzuki_swift_2024", .343f,.687f,.75f,.592f, -.99f,-.46f,1.79f,1.45f, -.74f,.39f,1.07f,1.07f,Lid::Hatch},
    {"skoda_octavia_2001", .286f,.685f,.784f,.537f, -1.09f,-.35f,2.02f,1.08f, -.91f,.14f,1.22f,1.22f,Lid::Hatch},
    {"japanese_kei_truck_1990s", .49f,.93f,.70f,.70f, -1.58f,-1.39f,-.45f,-.45f, -1.48f,-.52f,-.52f,-.52f,Lid::None},
    {"ural_4320", 1.42f,1.85f,.88f,.84f, -1.87f,-1.93f,-.97f,-.97f, -1.92f,-1.01f,-1.01f,-1.01f,Lid::None}
};
}

bool VehiclePanelArea::contains(V p, float margin) const {
    const auto offset=p-base;
    // Contact points on the collision hull can be off the panel plane.
    // Project those onto the posed leaf, even when a hatch is horizontal.
    const float v=glm::dot(offset,up)/glm::dot(up,up);
    const float u=glm::dot(offset,across)/glm::dot(across,across);
    const float dv=margin/glm::length(up), du=margin/glm::length(across);
    return v>=-dv && v<=1+dv && u>=left*v-du && u<=1+(right-1)*v+du &&
        std::abs(glm::dot(offset,normal()))<=depth+margin;
}
std::optional<float> VehiclePanelArea::intersect(V origin, V direction, float reach) const {
    const auto n=normal();
    const float denom=glm::dot(n,direction);
    if (std::abs(denom)<1.e-6f) return {};
    const float d=glm::dot(n,base-origin)/denom;
    if (d<0 || d>reach || !contains(origin+direction*d)) return {};
    return d;
}

VehiclePanelLayout::VehiclePanelLayout(const VehicleConfig& c) {
    const auto it=std::find_if(std::begin(fits),std::end(fits),[&](const Fit& f){return f.id==c.id;});
    if (it==std::end(fits)) return; // The box fallback has no authored panels.
    const auto& f=*it;
    const float height=f.high-f.low;
    const bool rearDoors=f.doorEnd>f.pillar;
    const bool hatch=f.lid==Lid::Hatch;
    const bool truck=f.lid==Lid::None;
    const bool ural=c.id=="ural_4320";
    const float sill=ural?.49f:truck?-.12f:-.30f;
    const float frontTop=std::max(f.doorStart+.06f,f.frontTop+.06f);
    const float rearTop=std::min(f.glassEnd-.04f,f.backTop-.10f);
    const float rearBase=std::min(f.glassEnd,f.back-.06f);
    for (unsigned side=0;side<2;++side) {
        const float sign=side?1.f:-1.f;
        const float x=f.center+sign*f.width;
        const V slope{sign*(f.topWidth-f.width),height,0};
        const auto sideArea=[&](Part p,Part hinge,float start,float end,float topStart,float topEnd,float depth) {
            const float length=end-start;
            areas.push_back({p,hinge,{x,f.low,start},{0,0,length},slope,
                             (topStart-start)/length,(topEnd-start)/length,depth});
        };
        const auto first=paired(Part::FrontLeft,side), second=paired(Part::RearLeft,side);
        const auto door=[&](Part part,float a,float b,float topA,float topB) {
            hinges[partIndex(part)]={{x,f.low,a},{0,sign,0},glm::radians(72.f)};
            // Taper the bottom of rear doors in front of the wheel arch.
            const float bottomEnd=part==second ? std::min(b,c.wheels[2].z-c.tireRadius-.035f) : b;
            const float width=std::max(.25f,bottomEnd-a);
            areas.push_back({part,part,{x,sill,a},{0,0,width},{0,f.low-sill,0},0,(b-a)/width,.20f});
            sideArea(part,part,a,b,topA,topB,.14f);
            // Carry the strip above the glass with the door, including the
            // upper corners on bodies that have a single atlas triangle.
            areas.back().up.y+=.038f;
        };
        door(first,f.doorStart,f.pillar,frontTop-.045f,f.pillar);
        if (rearDoors) door(second,f.pillar,f.doorEnd,f.pillar,std::min(f.doorEnd,rearTop+.04f));
        sideArea(paired(Part::LeftGlass,side),first,f.doorStart+.055f,f.pillar-.04f,
                 frontTop,f.pillar-.04f,.105f);
        if (!truck) {
            const auto part=paired(Part::RearLeftGlass,side);
            const float end=rearDoors ? f.doorEnd-.04f : rearBase-.04f;
            sideArea(part,rearDoors?second:Part::None,f.pillar+.04f,end,f.pillar+.04f,
                     std::min(end,rearTop),.105f);
            if (rearDoors && f.glassEnd>f.doorEnd)
                sideArea(paired(Part::LeftQuarter,side),Part::None,f.doorEnd+.04f,rearBase,
                         f.doorEnd+.04f,rearTop,.105f);
        }
        const auto windscreen=[&](Part part,Part hinge,float z,float roofZ) {
            const float width=f.width-(hinge==Part::Trunk ? .145f : .09f);
            areas.push_back({paired(part,side),hinge,{f.center,f.low,z},{sign*width,0,0},
                             {0,height,roofZ-z},0,(f.topWidth-.08f)/width,.145f});
        };
        windscreen(Part::WindshieldLeft,Part::None,f.front,f.frontTop);
        if (!ural) windscreen(Part::BackLeft,hatch?Part::Trunk:Part::None,f.back,f.backTop);
    }
    if (!truck) {
        const float sign=f.lid==Lid::Front ? -1.f : 1.f;
        const float z=sign*(c.dimensions.z*.5f-.06f);
        const float edge=f.lid==Lid::Front ? f.front-.04f : f.back+.03f;
        const float width=f.width-(hatch?.075f:.105f);
        const float top=f.low-.035f;
        const float bottom=f.lid==Lid::Front ? top-.12f : -.11f;
        const auto hinge=hatch ? V(f.center,f.high+.02f,f.backTop) : V(f.center,top,edge);
        hinges[partIndex(Part::Trunk)]={hinge,{-sign,0,0},glm::radians(hatch?78.f:66.f)};
        areas.push_back({Part::Trunk,Part::Trunk,{f.center-width,bottom,z},{2*width,0,0},
                         {0,f.low-bottom,0},0,1,.17f});
        if (hatch) {
            const float inset=(width-f.topWidth+.01f)/(2*width);
            areas.push_back({Part::Trunk,Part::Trunk,{f.center-width,f.low,f.back},{2*width,0,0},
                             {0,height+.035f,f.backTop-f.back},inset,1-inset,.19f});
        } else {
            areas.push_back({Part::Trunk,Part::Trunk,{f.center-width,top,edge},{2*width,0,0},
                             {0,0,z-edge},0,1,.13f});
        }
    }
    std::stable_partition(areas.begin(),areas.end(),[](const auto& a){return vehicleGlass(a.part);});
}

glm::mat4 VehiclePanelLayout::hingeTransform(Part hinge, const VehiclePanels& state) const {
    if (partIndex(hinge)>=hinges.size() || !state.travel[partIndex(hinge)]) return glm::mat4(1);
    const auto& h=hinges[partIndex(hinge)];
    const float angle=h.radians*state.travel[partIndex(hinge)]/255.f;
    return glm::translate(glm::rotate(glm::translate(glm::mat4(1),h.pivot),angle,h.axis),-h.pivot);
}
VehiclePart VehiclePanelLayout::glassAt(V point, V normal, const VehiclePanels& state) const {
    for (const auto& area : areas) {
        if (!vehicleGlass(area.part)) break;
        const auto pane = posed(area,state);
        if (pane.contains(point,.015f) && std::abs(glm::dot(normal,pane.normal())) > .5f) return area.part;
    }
    return Part::None;
}
VehiclePanelArea VehiclePanelLayout::posed(const VehiclePanelArea& a, const VehiclePanels& state) const {
    auto result=a;
    const float t=state.slide(a.part);
    if (t>0) {
        const float width=glm::mix(1.f,a.right-a.left,t);
        result.base+=a.across*(a.left*t);
        result.across*=width;
        result.up*=1-t;
        result.left=a.left*(1-t)/width;
        result.right=1+(a.right-1)*(1-t)/width;
    }
    const auto m=hingeTransform(a.hinge,state);
    result.base=V(m*glm::vec4(result.base,1));
    result.across=glm::mat3(m)*result.across;
    result.up=glm::mat3(m)*result.up;
    return result;
}
}
