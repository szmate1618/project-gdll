#include "shop_furnishing.hpp"
#include "interior_prop_placement.hpp"
#include "house_floorplan.hpp"
#include "house_polygon.hpp"
#include <algorithm>
#include <array>

namespace viewer {
namespace {
using Purpose=HouseRoom::Purpose;
std::vector<std::size_t> shopRooms(const HouseFloorplan& plan) {
    std::vector<std::size_t> result;
    for (std::size_t i=0;i<plan.rooms.size();++i) {
        const auto& room=plan.rooms[i];
        if (room.storey==0 && !room.apartment && room.polygon.size()>=3 &&
                (room.purpose==Purpose::SalesFloor || room.purpose==Purpose::Stockroom || room.purpose==Purpose::StaffToilet)) result.push_back(i);
    }
    return result;
}
class ShopFurnisher {
public:
    ShopFurnisher(const HouseFloorplan& plan,const DoorLayer& doors,const CollisionWorld& collision,
            PhysicsScene& scene,GroundItems& items,std::uint32_t seed)
        : plan_(plan),rooms_(shopRooms(plan)),placement_(plan,doors,collision,scene,items,seed,"/shop",80,rooms_) {}
    std::size_t populate() {
        std::vector<std::size_t> sales;
        for (const auto room : rooms_) if (plan_.rooms[room].purpose==Purpose::SalesFloor) sales.push_back(room);
        if (sales.empty()) return 0;
        // Prefer the room containing the first mapped entrance. A narrow entry
        // section can delegate the single checkout to a connected sales room.
        auto main=sales.front();
        for (const auto room : sales) if (!plan_.rooms[room].entrances.empty()) { main=room; break; }
        std::rotate(sales.begin(),std::find(sales.begin(),sales.end(),main),sales.end());
        for (const auto room : sales) if (const auto counter=placement_.alongWall(room,FurnitureKind::CheckoutCounter,.85f,0,true)) {
            placement_.onSurface(*counter,"register_top",FurnitureKind::CashRegister,{0,0},true); break;
        }
        if (plan_.shop==HouseFloorplan::ShopKind::Convenience) for (const auto room : sales)
            if (const auto fridge=placement_.alongWall(room,FurnitureKind::ShopRefrigerator,.04f,1.10f)) { displays_.push_back(*fridge); break; }

        std::size_t wallShelves=0,gondolas=0;
        for (const auto room : sales) {
            const float area=house_polygon::area(plan_.rooms[room].polygon);
            const int target=std::clamp(int(std::ceil(area/12.f)),1,6);
            for (int i=0;i<target && wallShelves<8;++i) {
                const auto shelf=placement_.alongWall(room,FurnitureKind::ShopShelf,.04f,1.10f);
                if (!shelf) break;
                displays_.push_back(*shelf); ++wallShelves;
            }
            const auto targetGondolas=area>=36 ? static_cast<std::size_t>(std::max(1,int(area/45.f))) : std::size_t(0);
            const auto placed=placement_.grid(room,FurnitureKind::ShopGondola,std::min(6-gondolas,targetGondolas),1.10f);
            displays_.insert(displays_.end(),placed.begin(),placed.end());
            gondolas+=placed.size();
        }
        // Sanitary fixtures and storage are placed before optional shelf goods
        // so the shared item budget cannot be consumed by small packets first.
        for (const auto room : rooms_) if (plan_.rooms[room].purpose==Purpose::StaffToilet) {
            placement_.alongWall(room,FurnitureKind::Toilet,.06f);
            placement_.alongWall(room,FurnitureKind::Washbasin,.06f);
        }
        for (const auto room : rooms_) if (plan_.rooms[room].purpose==Purpose::Stockroom) {
            const int racks=std::clamp(int(std::ceil(house_polygon::area(plan_.rooms[room].polygon)/12.f)),1,3);
            for (int rack=0;rack<racks;++rack) {
                const auto shelf=placement_.alongWall(room,FurnitureKind::ShelvingUnit,.04f,1.10f);
                if (!shelf) break;
                for (const auto* part : {"shelf_lower","shelf_middle","shelf_top"})
                    for (const float side : {-.8f,.8f}) placement_.onSurface(*shelf,part,FurnitureKind::StockCarton,{side,0});
            }
            for (int i=0;i<3;++i) if (!placement_.alongWall(room,FurnitureKind::StockCarton,.05f)) break;
        }
        stockDisplays();
        return placement_.count();
    }

private:
    void stockDisplays() {
        constexpr std::array<const char*,4> shelves{{"shelf_lower","shelf_middle","shelf_upper","shelf_top"}};
        constexpr std::array<const char*,4> front{{"front_shelf_lower","front_shelf_middle","front_shelf_upper","front_shelf_top"}};
        constexpr std::array<const char*,4> back{{"back_shelf_lower","back_shelf_middle","back_shelf_upper","back_shelf_top"}};
        for (std::size_t level=0;level<shelves.size() && placement_.count()<80;++level) for (const auto& fixture : displays_) {
            if (fixture.kind==FurnitureKind::ShopGondola) {
                placement_.onSurface(fixture,front[level],FurnitureKind::ProductPacket,{0,0});
                placement_.onSurface(fixture,back[level],FurnitureKind::ProductPacket,{0,0},true);
            } else for (const float side : {-.65f,.65f})
                placement_.onSurface(fixture,shelves[level],FurnitureKind::ProductPacket,{side,0});
        }
    }

    const HouseFloorplan& plan_;
    std::vector<std::size_t> rooms_;
    InteriorPropPlacement placement_;
    std::vector<InteriorPropPlacement::Candidate> displays_;
};
}

std::size_t populateShopFurniture(const HouseFloorplan& plan,const DoorLayer& doors,const CollisionWorld& collision,
        PhysicsScene& scene,GroundItems& items,std::uint32_t seed) {
    return plan.shop==HouseFloorplan::ShopKind::None ? 0 : ShopFurnisher(plan,doors,collision,scene,items,seed).populate();
}
}
