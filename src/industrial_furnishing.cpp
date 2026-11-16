#include "industrial_furnishing.hpp"
#include "interior_prop_placement.hpp"
#include "house_floorplan.hpp"
#include "house_polygon.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
using Purpose=HouseRoom::Purpose;
using Kind=FurnitureKind;
constexpr std::size_t maximumItems=96;
constexpr float workingAisle=1.20f;
bool operational(Purpose purpose) {
    return purpose==Purpose::Garage || purpose==Purpose::Workshop || purpose==Purpose::Warehouse;
}
std::vector<std::size_t> industrialRooms(const HouseFloorplan& plan) {
    std::vector<std::size_t> result;
    for (std::size_t i=0;i<plan.rooms.size();++i) {
        const auto& room=plan.rooms[i];
        if (!room.apartment && room.polygon.size()>=3 && (operational(room.purpose) ||
                room.purpose==Purpose::UtilityStorage || room.purpose==Purpose::StaffToilet)) result.push_back(i);
    }
    return result;
}
class IndustrialFurnisher {
public:
    IndustrialFurnisher(const HouseFloorplan& plan,const DoorLayer& doors,const CollisionWorld& collision,
            PhysicsScene& scene,GroundItems& items,std::uint32_t seed)
        : plan_(plan),rooms_(industrialRooms(plan)),placement_(plan,doors,collision,scene,items,seed,"/industrial",maximumItems,rooms_) {}
    std::size_t populate() {
        // Preserve central maneuvering space even when the navigation graph
        // itself only needs a narrow pedestrian path through an open garage.
        // This describes open working space, never private bays inferred from
        // facade doors. Cars are not generated or parked by this pass.
        for (const auto room : rooms_) if (plan_.rooms[room].purpose==Purpose::Garage) reserveGarageCenter(room);

        // Spread useful fixtures across rooms/storeys before allocating small
        // contents. A large ground hall cannot consume every body's budget.
        for (const auto room : rooms_) {
            const auto purpose=plan_.rooms[room].purpose;
            if (purpose==Purpose::StaffToilet) {
                placement_.alongWall(room,Kind::Toilet,.06f);
                placement_.alongWall(room,Kind::Washbasin,.06f);
            } else if (purpose==Purpose::Garage || purpose==Purpose::Workshop) {
                if (const auto bench=placement_.alongWall(room,Kind::Workbench,.045f,workingAisle)) benches_.push_back(*bench);
                if (const auto cabinet=placement_.alongWall(room,Kind::ToolCabinet,.045f,.80f)) cabinets_.push_back(*cabinet);
            } else if (purpose==Purpose::Warehouse || purpose==Purpose::UtilityStorage) {
                if (const auto rack=wallRack(room)) racks_.push_back(*rack);
            }
        }
        std::size_t handTrucks=0;
        for (const auto room : rooms_) {
            const auto& area=plan_.rooms[room];
            const float floorArea=house_polygon::area(area.polygon);
            if (area.purpose==Purpose::Workshop) {
                const auto target=std::clamp(int(floorArea/32.f),1,4);
                for (int i=1;i<target;++i) {
                    const auto bench=placement_.alongWall(room,Kind::Workbench,.045f,workingAisle);
                    if (!bench) break;
                    benches_.push_back(*bench);
                }
                if (const auto rack=wallRack(room)) racks_.push_back(*rack);
            } else if (area.purpose==Purpose::Garage) {
                if (const auto rack=placement_.alongWall(room,Kind::ShelvingUnit,.045f,.80f)) racks_.push_back(*rack);
                // A compact garage can still fit a small, separate toolbox
                // when a full bench and its working approach do not fit.
                if (std::none_of(benches_.begin(),benches_.end(),[&](const auto& p) { return p.room==room; }))
                    placement_.alongWall(room,Kind::Toolbox,.045f);
            } else if (area.purpose==Purpose::Warehouse || area.purpose==Purpose::UtilityStorage) {
                const int target=std::clamp(int(std::ceil(floorArea/35.f)),1,5);
                for (int i=1;i<target;++i) {
                    const auto rack=wallRack(room);
                    if (!rack) break;
                    racks_.push_back(*rack);
                }
                if (area.purpose==Purpose::Warehouse && floorArea>=60) {
                    const auto targetGrid=std::min<std::size_t>(6,static_cast<std::size_t>(floorArea/65.f));
                    auto grid=placement_.grid(room,Kind::PalletRack,targetGrid,workingAisle);
                    racks_.insert(racks_.end(),grid.begin(),grid.end());
                }
                const int pallets=std::clamp(int(floorArea/55.f),1,3);
                for (int i=0;i<pallets;++i) {
                    const auto pallet=placement_.alongWall(room,Kind::WoodenPallet,.06f,workingAisle);
                    if (!pallet) break;
                    pallets_.push_back(*pallet);
                }
                if (handTrucks<2 && placement_.alongWall(room,Kind::HandTruck,.06f,.65f)) ++handTrucks;
            }
        }
        for (const auto& bench : benches_) {
            placement_.onSurface(bench,"worktop",Kind::Toolbox,{-.65f,0});
            placement_.onSurface(bench,"worktop",Kind::PartsBin,{.65f,0});
        }
        for (const auto& cabinet : cabinets_) placement_.onSurface(cabinet,"cabinet_top",Kind::PartsBin,{0,0});
        for (const auto& pallet : pallets_) {
            // A shipping crate spans the deck boards; a carton is the compact
            // fallback if the pallet's real supporting surface cannot fit it.
            if (!placement_.onSurface(pallet,"pallet_deck",Kind::ShippingCrate,{0,0}))
                placement_.onSurface(pallet,"pallet_deck",Kind::StockCarton,{0,0});
        }
        for (std::size_t level=0;level<3 && placement_.count()<maximumItems;++level) for (const auto& rack : racks_) {
            const char* part=level==0 ? "shelf_lower" : level==1 ? "shelf_middle" :
                rack.kind==Kind::PalletRack ? "shelf_upper" : "shelf_top";
            const auto role=plan_.rooms[rack.room].purpose;
            const bool tools=role==Purpose::Garage || role==Purpose::Workshop;
            if (rack.kind==Kind::ShelvingUnit) {
                // The compact fallback's .36 m boards cannot hold .40 m
                // parts bins; a separate centered toolbox fits physically.
                placement_.onSurface(rack,part,tools ? Kind::Toolbox : Kind::StockCarton,{0,0});
            } else for (const float side : {-.65f,.65f})
                placement_.onSurface(rack,part,tools ? Kind::PartsBin : Kind::StockCarton,{side,0});
        }
        return placement_.count();
    }
private:
    std::optional<InteriorPropPlacement::Candidate> wallRack(std::size_t room) {
        if (const auto rack=placement_.alongWall(room,Kind::PalletRack,.045f,workingAisle)) return rack;
        return placement_.alongWall(room,Kind::ShelvingUnit,.045f,workingAisle);
    }
    void reserveGarageCenter(std::size_t roomIndex) {
        const auto& room=plan_.rooms[roomIndex];
        std::size_t longest=0;
        for (std::size_t i=1;i<room.polygon.size();++i) if (glm::distance(room.polygon[i],room.polygon[(i+1)%room.polygon.size()])>
            glm::distance(room.polygon[longest],room.polygon[(longest+1)%room.polygon.size()])) longest=i;
        const auto along=glm::normalize(room.polygon[(longest+1)%room.polygon.size()]-room.polygon[longest]);
        const auto across=glm::vec2(along.y,-along.x);
        glm::vec2 low(std::numeric_limits<float>::max()),high(-low);
        for (const auto p : room.polygon) {
            const glm::vec2 q(glm::dot(p,across),glm::dot(p,along)); low=glm::min(low,q); high=glm::max(high,q);
        }
        const auto size=high-low;
        if (size.x<2.8f || size.y<4.4f) return;
        const auto middle=(low+high)*.5f,point=across*middle.x+along*middle.y;
        const glm::vec2 half(std::min(1.2f,(size.x-.8f)*.5f),std::max(1.8f,(size.y-1.2f)*.5f));
        std::vector<glm::vec2> outline;
        for (const auto p : room.polygon) outline.push_back({glm::dot(p-point,across),glm::dot(p-point,along)});
        if (!house_polygon::covers(outline,-half-glm::vec2(.05f),half+glm::vec2(.05f))) return;
        placement_.reserve({{point.x,plan_.roomFloor(room)+.93f,point.y},{half.x,.90f,half.y},
            glm::angleAxis(std::atan2(along.x,along.y),glm::vec3(0,1,0))});
    }
    const HouseFloorplan& plan_;
    std::vector<std::size_t> rooms_;
    InteriorPropPlacement placement_;
    std::vector<InteriorPropPlacement::Candidate> benches_,cabinets_,racks_,pallets_;
};
}
std::size_t populateIndustrialFurniture(const HouseFloorplan& plan,const DoorLayer& doors,const CollisionWorld& collision,
        PhysicsScene& scene,GroundItems& items,std::uint32_t seed) {
    return plan.industrial==HouseFloorplan::IndustrialKind::None ? 0 : IndustrialFurnisher(plan,doors,collision,scene,items,seed).populate();
}
}
