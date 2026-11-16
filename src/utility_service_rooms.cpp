#include "utility_service_rooms.hpp"
#include "house_layout_rules.hpp"
#include "house_navigation_geometry.hpp"
#include "house_polygon.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
using namespace house_layout;
using namespace house_layout::rules;
using Polygon=house_polygon::Polygon;
using Purpose=HouseRoom::Purpose;

Polygon rectangle(Rectangle bounds) {
    return {bounds.low,{bounds.low.x,bounds.high.y},bounds.high,{bounds.high.x,bounds.low.y}};
}
Rectangle bounds(const Polygon& polygon) {
    Rectangle result{polygon.front(),polygon.front()};
    for (const auto p : polygon) { result.low=glm::min(result.low,p); result.high=glm::max(result.high,p); }
    return result;
}
bool usable(const Polygon& polygon,float minimumArea,float minimumSide) {
    if (polygon.empty() || house_polygon::area(polygon)<minimumArea) return false;
    const auto box=bounds(polygon); const auto size=box.high-box.low;
    return std::min(size.x,size.y)>=minimumSide;
}
std::optional<std::array<Polygon,2>> split(const Polygon& polygon,int axis,float position) {
    auto low=bounds(polygon),high=low; low.high[axis]=position; high.low[axis]=position;
    auto first=house_polygon::clip(polygon,low.low,low.high);
    auto second=house_polygon::clip(polygon,high.low,high.high);
    if (first.empty() || second.empty() ||
        std::abs(house_polygon::area(first)+house_polygon::area(second)-house_polygon::area(polygon))>.05f) return {};
    return std::array<Polygon,2>{std::move(first),std::move(second)};
}
float pointDistance(glm::vec2 p,glm::vec2 a,glm::vec2 b) {
    const auto delta=b-a; const float length=glm::dot(delta,delta);
    return glm::distance(p,a+delta*(length>.00001f ? glm::clamp(glm::dot(p-a,delta)/length,0.f,1.f) : 0.f));
}
bool wallClearsEntrances(const Partition& wall,const std::vector<Entrance>& entrances) {
    const auto a=point(wall.axis,wall.position,wall.low), b=point(wall.axis,wall.position,wall.high);
    for (const auto& entrance : entrances) {
        const glm::vec2 right(entrance.outward.y,-entrance.outward.x);
        const auto hinge=entrance.center-right*(entrance.width*.5f);
        if (pointDistance(hinge,a,b)<entrance.width+.12f) return false;
    }
    return true;
}
bool swingFits(const Polygon& polygon,glm::vec2 center,glm::vec2 outward,float width) {
    const glm::vec2 right(outward.y,-outward.x), hinge=center-right*(width*.5f);
    for (const float angle : {.25f,.65f,1.1f,1.6f,1.9198f}) {
        const glm::vec2 direction(std::cos(angle)*right.x+std::sin(angle)*right.y,
            -std::sin(angle)*right.x+std::cos(angle)*right.y);
        for (const float along : {.15f,.5f,1.f})
            if (!house_polygon::contains(polygon,hinge+direction*(width*along),.003f)) return false;
    }
    return true;
}
std::optional<glm::vec2> center(const HouseNavigationRoom& geometry) {
    const auto box=bounds(geometry.polygon);
    glm::vec2 ideal(0); for (const auto p : geometry.polygon) ideal+=p/float(geometry.polygon.size());
    std::vector<glm::vec2> candidates{ideal};
    for (int x=1;x<17;++x) for (int z=1;z<17;++z)
        candidates.push_back(glm::mix(box.low,box.high,glm::vec2(x/17.f,z/17.f)));
    std::stable_sort(candidates.begin(),candidates.end(),[&](auto a,auto b) {
        return glm::dot(a-ideal,a-ideal)<glm::dot(b-ideal,b-ideal);
    });
    for (const auto p : candidates) if (geometry.walkable(p)) return p;
    return {};
}
HouseNavigationRoom navigation(const Polygon& polygon,const Layout& layout,float floor) {
    HouseNavigationRoom result; result.polygon=polygon;
    for (const auto& stair : layout.stairs) {
        if (std::abs(stair.bottom-floor)<.08f) result.blocked.push_back(rectangle(stair.ramp));
        if (std::abs(stair.top-floor)<.08f) result.blocked.push_back(rectangle(stair.opening));
    }
    return result;
}
bool fitsOpening(Partition& wall,const Polygon& child,const Polygon& parent,float width,
                 const Layout& layout,float floor) {
    constexpr float margin=.18f;
    const float low=wall.low+width*.5f+margin, high=wall.high-width*.5f-margin;
    if (low>high) return false;
    const auto childGeometry=navigation(child,layout,floor), parentGeometry=navigation(parent,layout,floor);
    const auto childCenter=center(childGeometry), parentCenter=center(parentGeometry);
    if (!childCenter || !parentCenter) return false;
    for (const float along : {(low+high)*.5f,low,high}) {
        const auto doorway=point(wall.axis,wall.position,along);
        glm::vec2 outward(0);
        outward[wall.axis]=house_polygon::contains(child,point(wall.axis,wall.position+.1f,along)) ? -1.f : 1.f;
        bool closedFits=true;
        for (const float offset : {-.5f,0.f,.5f}) {
            const auto jamb=point(wall.axis,wall.position,along+offset*width);
            closedFits &= house_polygon::contains(child,jamb-outward*.03f) &&
                house_polygon::contains(parent,jamb+outward*.03f);
        }
        if (!closedFits) continue;
        if (childGeometry.path(*childCenter,doorway-outward*.45f).empty() ||
            parentGeometry.path(*parentCenter,doorway+outward*.45f).empty() ||
            !swingFits(child,doorway,outward,width)) continue;
        wall.openings={{along-width*.5f,along+width*.5f,outward,{}}}; return true;
    }
    return false;
}
bool stairsStayInMain(const Layout& layout,const Polygon& main,float floor) {
    for (const auto& stair : layout.stairs) {
        if (std::abs(stair.bottom-floor)>.08f && std::abs(stair.top-floor)>.08f) continue;
        // Reserve both ends of the unchanged flight, not just its ramp plane.
        auto occupied=std::abs(stair.top-floor)<.08f ? stair.opening : stair.ramp;
        occupied.low[stair.axis]-=.8f; occupied.high[stair.axis]+=.8f;
        if (!house_polygon::covers(main,occupied.low-glm::vec2(.05f),occupied.high+glm::vec2(.05f))) return false;
    }
    return true;
}
bool assignEntrances(std::vector<Room>& rooms,const std::vector<Entrance>& entrances,const Layout& layout,float floor,Purpose mainPurpose) {
    std::vector<std::vector<glm::vec2>> anchors(rooms.size());
    for (const auto& entrance : entrances) {
        const auto anchor=entrance.center-entrance.outward*.45f;
        bool assigned=false;
        for (std::size_t i=0;i<rooms.size();++i) {
            if (!house_polygon::contains(rooms[i].polygon,anchor)) continue;
            // Prepared facade leaves do not establish which opening is a
            // delivery/staff entrance. Preserve all of them as main-room access.
            if (rooms[i].purpose!=mainPurpose) return false;
            rooms[i].entrances.push_back(entrance.id); anchors[i].push_back(anchor); assigned=true; break;
        }
        if (!assigned) return false;
    }
    if (rooms.front().entrances.empty()) return false;
    for (const auto& stair : layout.stairs) {
        const int axis=stair.axis;
        auto bottom=(stair.ramp.low+stair.ramp.high)*.5f, top=bottom;
        bottom[axis]=stair.ascending ? stair.ramp.low[axis] : stair.ramp.high[axis];
        top[axis]=stair.ascending ? stair.ramp.high[axis] : stair.ramp.low[axis];
        glm::vec2 direction(0); direction[axis]=stair.ascending ? 1.f : -1.f;
        if (std::abs(stair.bottom-floor)<.08f) anchors.front().push_back(bottom-direction*.45f);
        if (std::abs(stair.top-floor)<.08f) anchors.front().push_back(top+direction*.45f);
    }
    for (std::size_t i=0;i<rooms.size();++i) {
        const auto geometry=navigation(rooms[i].polygon,layout,floor);
        const auto middle=center(geometry); if (!middle) return false;
        for (const auto anchor : anchors[i]) if (geometry.path(*middle,anchor).empty()) return false;
    }
    return true;
}
} // namespace

std::optional<Layout> fitUtilityServiceRooms(const Layout& original,const building_shell::Shell& shell,
        const std::vector<Entrance>& entrances,const std::vector<Rectangle>& windows,float floor,Purpose mainPurpose) {
    if (mainPurpose!=Purpose::SalesFloor && mainPurpose!=Purpose::Workshop && mainPurpose!=Purpose::Warehouse) return {};
    const bool shop=mainPurpose==Purpose::SalesFloor;
    const auto storagePurpose=shop ? Purpose::Stockroom : Purpose::UtilityStorage;
    const float mainArea=shop ? 12.f : 24.f, mainSide=shop ? 2.7f : 3.4f;
    if (original.rooms.empty() || entrances.empty()) return {};
    const auto outline=shell.outline.empty() ? rectangle({shell.low,shell.high}) : shell.outline;
    const int primary=std::abs(entrances.front().outward.x)>std::abs(entrances.front().outward.y) ? 0 : 1;
    for (const bool toilet : {true,false}) for (int direction=0;direction<2;++direction) {
        const int axis=(primary+direction)%2, across=1-axis;
        const bool preferredHigh=entrances.front().outward[axis]<=0;
        for (const bool high : {preferredHigh,!preferredHigh}) {
            const float preferred=high ? shell.high[axis]-2.6f : shell.low[axis]+2.6f;
            for (const auto cut : partitionPositions(axis,shell.low[axis]+2.1f,shell.high[axis]-2.1f,
                    preferred,shell.low[across],shell.high[across],windows)) {
                const auto divided=split(outline,axis,cut); if (!divided) continue;
                const auto& main=(*divided)[high ? 0 : 1]; const auto& service=(*divided)[high ? 1 : 0];
                if (!usable(main,mainArea,mainSide) || !usable(service,toilet ? 8.f : 4.5f,1.8f) ||
                    !stairsStayInMain(original,main,floor)) continue;
                const auto serviceBounds=bounds(service);
                const auto attempt=[&](const Polygon& storage,const Polygon& toiletRoom,float toiletCut) -> std::optional<Layout> {
                    if (!usable(storage,4.5f,1.8f) || (!toiletRoom.empty() && !usable(toiletRoom,2.65f,1.7f))) return {};
                    std::vector<Room> rooms{{HouseRoom::Kind::OpenRoom,bounds(main),{},0,main,mainPurpose},
                        {HouseRoom::Kind::OpenRoom,bounds(storage),{},0,storage,storagePurpose}};
                    if (!toiletRoom.empty()) rooms.push_back({HouseRoom::Kind::OpenRoom,bounds(toiletRoom),{},0,toiletRoom,Purpose::StaffToilet});
                    if (!assignEntrances(rooms,entrances,original,floor,mainPurpose)) return {};
                    const auto storageBounds=bounds(storage);
                    Partition storageWall{axis,cut,storageBounds.low[across],storageBounds.high[across],{}};
                    if (!wallClearsEntrances(storageWall,entrances) || !fitsOpening(storageWall,storage,main,.9f,original,floor)) return {};
                    // The complete main/service boundary includes the WC
                    // frontage, but its only door leads into the storage.
                    storageWall.low=serviceBounds.low[across]; storageWall.high=serviceBounds.high[across];
                    std::vector<Partition> walls{std::move(storageWall)};
                    if (!toiletRoom.empty()) {
                        Partition wcWall{across,toiletCut,serviceBounds.low[axis],serviceBounds.high[axis],{}};
                        if (!wallClearsEntrances(wcWall,entrances) || !clearsWindows(wcWall.axis,wcWall.position,wcWall.low,wcWall.high,windows) ||
                            !fitsOpening(wcWall,toiletRoom,storage,.8f,original,floor)) return {};
                        walls.push_back(std::move(wcWall));
                    }
                    for (const auto& wall : walls) if (!openingsFit(wall,outline)) return {};
                    auto result=original; result.rooms.front()=std::move(rooms.front());
                    for (std::size_t i=1;i<rooms.size();++i) result.rooms.push_back(std::move(rooms[i]));
                    for (auto& wall : walls) result.partitions.push_back(std::move(wall));
                    return result;
                };
                if (!toilet) { if (auto fitted=attempt(service,{},0)) return fitted; continue; }
                // Search each corner of the service strip. Door and window
                // tests determine which corner can actually hold the WC.
                for (const bool toiletHigh : {false,true}) {
                    const float preferredToilet=toiletHigh ? serviceBounds.high[across]-2.1f : serviceBounds.low[across]+2.1f;
                    for (const auto toiletCut : partitionPositions(across,serviceBounds.low[across]+1.7f,
                            serviceBounds.high[across]-1.7f,preferredToilet,serviceBounds.low[axis],serviceBounds.high[axis],windows)) {
                        const auto rooms=split(service,across,toiletCut); if (!rooms) continue;
                        if (auto fitted=attempt((*rooms)[toiletHigh ? 0 : 1],(*rooms)[toiletHigh ? 1 : 0],toiletCut)) return fitted;
                    }
                }
            }
        }
    }
    return {};
}
} // namespace viewer
