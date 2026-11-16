#include "apartment_rooms.hpp"
#include "house_layout_rules.hpp"
#include "house_polygon.hpp"
#include "house_navigation_geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <map>
#include <optional>

namespace viewer::apartment_layout {
namespace {
using namespace house_layout;
using namespace house_layout::rules;
using Polygon = house_polygon::Polygon;
using Purpose = HouseRoom::Purpose;
struct Piece { Polygon polygon; Purpose purpose; };
struct Access { std::size_t wall, opening; glm::vec2 center, outward; float width; };
struct Wall { Partition partition; std::size_t first, second; };
struct Rooms { std::vector<Piece> pieces; std::vector<Partition> walls; };

Rectangle bounds(const Polygon& polygon) {
    Rectangle result{polygon.front(),polygon.front()};
    for (const auto p : polygon) { result.low=glm::min(result.low,p); result.high=glm::max(result.high,p); }
    return result;
}
float segmentDistance(glm::vec2 p,glm::vec2 a,glm::vec2 b) {
    const auto edge=b-a;
    return glm::distance(p,a+edge*glm::clamp(glm::dot(p-a,edge)/glm::dot(edge,edge),0.f,1.f));
}
bool standingSpace(const Polygon& polygon,float side=.70f) {
    if (polygon.empty()) return false;
    const auto box=bounds(polygon);
    for (const float x : {.5f,.25f,.75f}) for (const float y : {.5f,.25f,.75f}) {
        const auto p=glm::mix(box.low,box.high,glm::vec2(x,y));
        if (house_polygon::covers(polygon,p-glm::vec2(side*.5f),p+glm::vec2(side*.5f))) return true;
    }
    return false;
}
bool useful(const Polygon& polygon,float minimumArea,float minimumSide) {
    if (polygon.empty() || house_polygon::area(polygon)<minimumArea) return false;
    const auto size=bounds(polygon).high-bounds(polygon).low;
    return std::min(size.x,size.y)>=minimumSide && standingSpace(polygon);
}
bool hasWindow(const Polygon& polygon,const std::vector<Rectangle>& windows) {
    return std::any_of(windows.begin(),windows.end(),[&](const auto& window) {
        return house_polygon::contains(polygon,(window.low+window.high)*.5f,.02f);
    });
}
std::optional<std::array<Polygon,2>> split(const Polygon& polygon,int axis,float cut) {
    auto low=bounds(polygon),high=low;
    low.high[axis]=cut; high.low[axis]=cut;
    auto first=house_polygon::clip(polygon,low.low,low.high),second=house_polygon::clip(polygon,high.low,high.high);
    if (first.empty() || second.empty() ||
        std::abs(house_polygon::area(first)+house_polygon::area(second)-house_polygon::area(polygon))>.02f) return {};
    return std::array<Polygon,2>{std::move(first),std::move(second)};
}
std::vector<float> cuts(const Polygon& polygon,int axis,float minimum,float preferred,
                        const std::vector<Rectangle>& windows) {
    const auto box=bounds(polygon);
    return partitionPositions(axis,box.low[axis]+minimum,box.high[axis]-minimum,preferred,
        box.low[1-axis],box.high[1-axis],windows);
}

std::vector<Wall> wallsBetween(const std::vector<Piece>& pieces) {
    std::vector<Wall> result;
    for (std::size_t first=0;first<pieces.size();++first) for (std::size_t second=first+1;second<pieces.size();++second) {
        std::map<std::pair<int,float>,std::vector<std::pair<float,float>>> spans;
        const auto& a=pieces[first].polygon; const auto& b=pieces[second].polygon;
        for (std::size_t i=0;i<a.size();++i) for (int axis=0;axis<2;++axis) {
            const auto start=a[i],end=a[(i+1)%a.size()];
            if (std::abs(start[axis]-end[axis])>.0005f || glm::distance(start,end)<.001f) continue;
            for (std::size_t j=0;j<b.size();++j) {
                const auto c=b[j],d=b[(j+1)%b.size()];
                if (std::abs(c[axis]-start[axis])>.0005f || std::abs(d[axis]-start[axis])>.0005f) continue;
                const int along=1-axis;
                const float low=std::max(std::min(start[along],end[along]),std::min(c[along],d[along]));
                const float high=std::min(std::max(start[along],end[along]),std::max(c[along],d[along]));
                if (high-low>.001f) spans[{axis,start[axis]}].push_back({low,high});
            }
        }
        for (auto& [key,intervals] : spans) {
            std::sort(intervals.begin(),intervals.end());
            std::vector<std::pair<float,float>> merged;
            for (const auto& span : intervals) {
                if (!merged.empty() && span.first<=merged.back().second+.0005f) merged.back().second=std::max(merged.back().second,span.second);
                else merged.push_back(span);
            }
            for (const auto& span : merged) result.push_back({{key.first,key.second,span.first,span.second,{}},first,second});
        }
    }
    return result;
}
bool swingFits(const Polygon& room,glm::vec2 doorway,glm::vec2 outward,float width,bool inward=true) {
    const glm::vec2 right(outward.y,-outward.x),hinge=doorway-right*(width*.5f);
    for (const float amount : {.25f,.65f,1.1f,1.6f,1.9198f}) {
        const float angle=inward ? amount : -amount;
        const glm::vec2 direction(std::cos(angle)*right.x+std::sin(angle)*right.y,
                                 -std::sin(angle)*right.x+std::cos(angle)*right.y);
        for (const float along : {.15f,.5f,1.f})
            if (!house_polygon::contains(room,hinge+direction*(width*along),.005f)) return false;
    }
    return true;
}
bool entryClear(const Wall& wall,const Access& access) {
    const glm::vec2 right(access.outward.y,-access.outward.x),hinge=access.center-right*(access.width*.5f);
    return segmentDistance(hinge,point(wall.partition.axis,wall.partition.position,wall.partition.low),
        point(wall.partition.axis,wall.partition.position,wall.partition.high))>=access.width+.10f;
}
std::optional<glm::vec2> navigationCenter(const HouseNavigationRoom& room) {
    glm::vec2 ideal(0);
    for (const auto p : room.polygon) ideal+=p/float(room.polygon.size());
    const auto box=bounds(room.polygon);
    std::vector<glm::vec2> candidates{ideal};
    for (int x=1;x<17;++x) for (int z=1;z<17;++z)
        candidates.push_back(glm::mix(box.low,box.high,glm::vec2(x/17.f,z/17.f)));
    std::stable_sort(candidates.begin(),candidates.end(),[&](auto a,auto b) {
        return glm::dot(a-ideal,a-ideal)<glm::dot(b-ideal,b-ideal);
    });
    for (const auto point : candidates) if (room.walkable(point)) return point;
    return {};
}
bool connect(Rooms& rooms,const Access& access,const std::vector<Rectangle>& windows) {
    const auto entry=access.center-access.outward*.35f;
    std::size_t root=rooms.pieces.size();
    for (std::size_t i=0;i<rooms.pieces.size();++i)
        if (house_polygon::contains(rooms.pieces[i].polygon,entry) && rooms.pieces[i].purpose!=Purpose::Bathroom &&
            rooms.pieces[i].purpose!=Purpose::Bedroom) { root=i; break; }
    if (root==rooms.pieces.size()) return false;
    std::vector<HouseNavigationRoom> geometry(rooms.pieces.size());
    std::vector<glm::vec2> centers;
    for (std::size_t i=0;i<rooms.pieces.size();++i) {
        geometry[i].polygon=rooms.pieces[i].polygon;
        const auto center=navigationCenter(geometry[i]); if (!center) return false;
        centers.push_back(*center);
    }
    // The runtime graph stands 45 cm inside each doorway and applies a 35 cm
    // body/wall margin. Polygon inclusion alone can admit anchors too close to
    // a clipped facade or a concave neck, leaving an otherwise real door idle.
    const auto publicAnchor=access.center-access.outward*.45f;
    if (geometry[root].path(centers[root],publicAnchor).empty()) return false;
    auto walls=wallsBetween(rooms.pieces);
    for (const auto& wall : walls)
        if (!entryClear(wall,access) || !clearsWindows(wall.partition.axis,wall.partition.position,
            wall.partition.low,wall.partition.high,windows)) return false;
    std::vector<bool> reached(rooms.pieces.size()); reached[root]=true;
    for (std::size_t connected=1;connected<rooms.pieces.size();) {
        bool changed=false;
        for (auto& wall : walls) {
            if (reached[wall.first]==reached[wall.second]) continue;
            const auto child=reached[wall.first] ? wall.second : wall.first;
            const auto parent=reached[wall.first] ? wall.first : wall.second;
            const auto& childPolygon=rooms.pieces[child].polygon;
            const auto& parentPolygon=rooms.pieces[parent].polygon;
            auto& partition=wall.partition;
            constexpr float halfWidth=.40f,edgeMargin=.15f;
            if (partition.high-partition.low<2*(halfWidth+edgeMargin)) continue;
            const float low=partition.low+halfWidth+edgeMargin,high=partition.high-halfWidth-edgeMargin;
            const std::array<float,3> positions{{(low+high)*.5f,low,high}};
            for (const auto position : positions) {
                const auto doorway=point(partition.axis,partition.position,position);
                glm::vec2 outward(0);
                outward[partition.axis]=house_polygon::contains(childPolygon,
                    point(partition.axis,partition.position+.1f,position)) ? -1.f : 1.f;
                bool clear=true;
                for (const float offset : {-.30f,0.f,.30f}) {
                    const auto p=point(partition.axis,partition.position,position+offset);
                    clear &= house_polygon::contains(childPolygon,p-outward*.35f) &&
                        house_polygon::contains(parentPolygon,p+outward*.35f);
                }
                if (!clear) continue;
                if (geometry[parent].path(centers[parent],doorway+outward*.45f).empty() ||
                    geometry[child].path(centers[child],doorway-outward*.45f).empty()) continue;
                const bool outwardBathroom=rooms.pieces[child].purpose==Purpose::Bathroom &&
                    rooms.pieces[parent].purpose==Purpose::Hall &&
                    swingFits(parentPolygon,doorway,outward,halfWidth*2,false);
                if (!outwardBathroom && !swingFits(childPolygon,doorway,outward,halfWidth*2)) continue;
                partition.openings={{position-halfWidth,position+halfWidth,outward,std::nullopt,!outwardBathroom}};
                reached[child]=true; ++connected; changed=true; break;
            }
        }
        if (!changed) return false;
    }
    rooms.walls.clear();
    for (auto& wall : walls) rooms.walls.push_back(std::move(wall.partition));
    return true;
}

bool splitLiving(Rooms& rooms,Purpose purpose,float preferredArea,float minimumArea,float minimumSide,
                 float reserve,const Access& access,const std::vector<Rectangle>& windows,bool windowRequired) {
    auto found=std::find_if(rooms.pieces.begin(),rooms.pieces.end(),[](const auto& piece) { return piece.purpose==Purpose::Living; });
    if (found==rooms.pieces.end()) return false;
    const auto original=found->polygon;
    const auto box=bounds(original);
    const auto entry=access.center-access.outward*.35f;
    struct Option { Polygon room,remaining; float score; };
    std::vector<Option> options;
    for (int axis=0;axis<2;++axis) for (const bool high : {false,true}) {
        const float width=box.high[1-axis]-box.low[1-axis];
        const float preferred=high ? box.high[axis]-preferredArea/width : box.low[axis]+preferredArea/width;
        for (const float cut : cuts(original,axis,minimumSide,preferred,windows)) {
            auto divided=split(original,axis,cut); if (!divided) continue;
            auto room=(*divided)[high ? 1 : 0],remaining=(*divided)[high ? 0 : 1];
            if (!useful(room,minimumArea,minimumSide) || !useful(remaining,reserve,2.35f) ||
                house_polygon::contains(room,entry) || (windowRequired && !hasWindow(room,windows))) continue;
            const float score=std::abs(house_polygon::area(room)-preferredArea);
            options.push_back({std::move(room),std::move(remaining),score});
        }
    }
    std::stable_sort(options.begin(),options.end(),[](const auto& a,const auto& b) { return a.score<b.score; });
    for (auto& option : options) {
        auto trial=rooms;
        trial.pieces[std::size_t(found-rooms.pieces.begin())].polygon=option.remaining;
        trial.pieces.push_back({option.room,purpose});
        if (!connect(trial,access,windows)) continue;
        rooms=std::move(trial); return true;
    }
    return false;
}

std::optional<Rooms> subdivide(const Polygon& polygon,const Access& access,const std::vector<Rectangle>& windows) {
    const auto box=bounds(polygon);
    const auto size=box.high-box.low;
    const float area=house_polygon::area(polygon);
    const int preferredAxis=size.x>=size.y ? 0 : 1;
    // First fit a bathroom and short service hall at one end. Corner choice
    // keeps the existing public doorway and its full inward sweep untouched.
    for (int direction=0;direction<2;++direction) {
        const int axis=(preferredAxis+direction)%2,across=1-axis;
        for (const bool high : {false,true}) {
            const float stripWidth=area>=36 ? 2.15f : 2.f;
            const float preferred=high ? box.high[axis]-stripWidth : box.low[axis]+stripWidth;
            for (const float cut : cuts(polygon,axis,1.6f,preferred,windows)) {
                auto first=split(polygon,axis,cut); if (!first) continue;
                const auto& strip=(*first)[high ? 1 : 0]; const auto& living=(*first)[high ? 0 : 1];
                if (!useful(living,10.f,2.35f)) continue;
                const auto stripBounds=bounds(strip);
                for (const bool far : {false,true}) {
                    const float bathWidth=area>=36 ? 2.15f : 2.f;
                    const float bathPreferred=far ? stripBounds.high[across]-bathWidth : stripBounds.low[across]+bathWidth;
                    for (const float bathCut : cuts(strip,across,1.15f,bathPreferred,windows)) {
                        auto second=split(strip,across,bathCut); if (!second) continue;
                        const auto& bathroom=(*second)[far ? 1 : 0]; const auto& hall=(*second)[far ? 0 : 1];
                        if (!useful(bathroom,2.65f,1.5f) || !useful(hall,1.3f,1.05f)) continue;
                        Rooms trial{{{bathroom,Purpose::Bathroom},{hall,Purpose::Hall},{living,Purpose::Living}}, {}};
                        if (!connect(trial,access,windows)) continue;
                        const bool availableWindows=hasWindow(polygon,windows);
                        int bedrooms=area>=76 ? 2 : area>=43 ? 1 : 0;
                        for (;bedrooms>0;--bedrooms) {
                            auto complete=trial;
                            bool fitted=true;
                            for (int bedroom=0;bedroom<bedrooms;++bedroom)
                                fitted &= splitLiving(complete,Purpose::Bedroom,area>=76 ? 13.f : 11.f,8.5f,2.35f,
                                    12.f+float(bedrooms-bedroom-1)*8.5f,access,windows,availableWindows);
                            if (!fitted) continue;
                            splitLiving(complete,Purpose::Kitchen,7.5f,4.f,1.7f,10.f,access,windows,false);
                            return complete;
                        }
                        // Studios retain their living/sleeping space. A kitchen
                        // can share it when a dedicated kitchen cannot fit.
                        splitLiving(trial,Purpose::Kitchen,6.f,4.f,1.7f,10.f,access,windows,false);
                        return trial;
                    }
                }
            }
        }
    }
    // Safe narrow/awkward-shell fallback: a separate bathroom and one studio
    // living space, with their own usable door rather than an invented hallway.
    for (int direction=0;direction<2;++direction) {
        const int axis=(preferredAxis+direction)%2;
        for (const bool high : {false,true}) {
            const float preferred=high ? box.high[axis]-1.8f : box.low[axis]+1.8f;
            for (const float cut : cuts(polygon,axis,1.5f,preferred,windows)) {
                auto divided=split(polygon,axis,cut); if (!divided) continue;
                const auto& bath=(*divided)[high ? 1 : 0]; const auto& living=(*divided)[high ? 0 : 1];
                if (!useful(bath,2.65f,1.5f) || !useful(living,10.f,2.35f)) continue;
                Rooms trial{{{bath,Purpose::Bathroom},{living,Purpose::Living}}, {}};
                if (connect(trial,access,windows)) return trial;
            }
        }
    }
    return {};
}

std::optional<Access> findEntry(const Room& room,const std::vector<Partition>& partitions) {
    for (std::size_t wall=0;wall<partitions.size();++wall) {
        const auto& partition=partitions[wall]; if (partition.storey!=room.storey) continue;
        for (std::size_t door=0;door<partition.openings.size();++door) {
            const auto& opening=partition.openings[door];
            const auto center=point(partition.axis,partition.position,(opening.low+opening.high)*.5f);
            if (house_polygon::contains(room.polygon,center-opening.outward*.35f))
                return Access{wall,door,center,opening.outward,opening.high-opening.low};
        }
    }
    return {};
}
}

bool subdivideRooms(Layout& layout,const std::vector<Rectangle>& windows) {
    auto result=layout; result.rooms.clear(); result.apartments.clear();
    std::vector<std::size_t> remap(layout.rooms.size());
    struct Stack { Polygon polygon; glm::vec2 entrance; std::size_t index; Rooms rooms; };
    std::vector<Stack> stacks;
    for (std::size_t index=0;index<layout.rooms.size();++index) {
        const auto& room=layout.rooms[index]; remap[index]=result.rooms.size();
        if (room.kind!=HouseRoom::Kind::Apartment) {
            auto common=room; common.purpose=Purpose::Hall;
            result.rooms.push_back(std::move(common)); continue;
        }
        const auto entry=findEntry(room,layout.partitions); if (!entry) return false;
        auto stack=std::find_if(stacks.begin(),stacks.end(),[&](const auto& value) {
            return value.polygon==room.polygon && value.entrance==entry->center;
        });
        if (stack==stacks.end()) {
            auto rooms=subdivide(room.polygon,*entry,windows);
            if (!rooms) return false;
            stacks.push_back({room.polygon,entry->center,stacks.size(),std::move(*rooms)});
            stack=std::prev(stacks.end());
        }
        const auto owner=result.apartments.size();
        Apartment apartment; apartment.storey=room.storey; apartment.stack=stack->index; apartment.polygon=room.polygon;
        for (const auto& piece : stack->rooms.pieces) {
            apartment.rooms.push_back(result.rooms.size());
            result.rooms.push_back({HouseRoom::Kind::Apartment,bounds(piece.polygon),{},room.storey,piece.polygon,piece.purpose,owner});
        }
        result.apartments.push_back(std::move(apartment));
        result.partitions[entry->wall].openings[entry->opening].apartmentEntrance=owner;
        for (auto wall : stack->rooms.walls) { wall.storey=room.storey; result.partitions.push_back(std::move(wall)); }
    }
    for (auto& stair : result.stairs) stair.room=remap.at(stair.room);
    layout=std::move(result); return true;
}
}
