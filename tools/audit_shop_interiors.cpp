#include "shop_floorplan.hpp"
#include "interior_audit.hpp"
#include "building_use.hpp"
#include "shop_furnishing.hpp"
#include "utility_floorplan.hpp"

#include <array>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
const char* profile(viewer::ShopUse use) {
    return use==viewer::ShopUse::Convenience ? "convenience" : "general retail";
}
std::array<std::size_t,3> roomRoles(const viewer::HouseFloorplan& plan,const viewer::HouseSource& source) {
    using Purpose=viewer::HouseRoom::Purpose;
    std::array<std::size_t,3> result{};
    for (const auto& room:plan.rooms) {
        std::size_t role;
        if (room.purpose==Purpose::SalesFloor) role=0;
        else if (room.purpose==Purpose::Stockroom) role=1;
        else if (room.purpose==Purpose::StaffToilet) role=2;
        else continue;
        if (room.storey!=0 || room.apartment)
            throw std::runtime_error(source.name+": shop room role escaped the unowned ground floor");
        ++result[role];
    }
    if (!result[0] || result[1]>1 || result[2]>1)
        throw std::runtime_error(source.name+": inconsistent shop room roles");
    if (plan.doors.size()>viewer::shopDoorCapacity)
        throw std::runtime_error(source.name+": shop door reservation exceeded");
    for (const auto& door:plan.doors)
        if (door.id<source.firstDoor || door.id-source.firstDoor>=viewer::shopDoorCapacity)
            throw std::runtime_error(source.name+": shop door escaped its stable reserved range");
    return result;
}
}

// Read-only audit of an existing publication; no generator or source-cache IO.
int main(int argc,char** argv) {
    try {
        if (argc<2) throw std::runtime_error("Usage: audit_shop_interiors MAP.glb [BUILDING] [--furnish]");
        std::string requested;
        bool furnish=false;
        for (int i=2;i<argc;++i) {
            const std::string arg=argv[i];
            if (arg=="--furnish") furnish=true;
            else if (requested.empty() && arg.rfind("--",0)!=0) requested=arg;
            else throw std::runtime_error("Unknown shop audit argument: "+arg);
        }
        auto model=viewer::loadModel(argv[1]);
        const auto panels=viewer::prepareDoorPanels(model);
        auto physics=std::make_shared<viewer::PhysicsWorld>();
        viewer::DoorLayer doors(panels,physics);
        std::unique_ptr<viewer::CollisionWorld> collision;
        if (furnish) collision=std::make_unique<viewer::CollisionWorld>(model,std::vector<viewer::TrunkCollider>{},&doors);
        const viewer::BuildingFootprints footprints(model);
        auto sources=interior_audit::collectSources(model,panels);
        // Allocate before fitting and filtering, so failed candidates and
        // selecting one building cannot shift another shop's audit door IDs.
        for (auto& [name,source]:sources) {
            source.name=name;
            if (viewer::smallShopUse(viewer::buildingUse(model,name))!=viewer::ShopUse::None)
                source.firstDoor=doors.reserveRuntimeDoors(viewer::shopDoorCapacity);
        }
        std::size_t tagged=0,candidates=0,generated=0,accepted=0,rejected=0,unreachable=0,authored=0;
        std::size_t genericConnected=0,withStockroom=0,withToilet=0;
        interior_audit::FurnishStats furnishings;
        for (const auto& [name,use]:model.buildingUses)
            if ((requested.empty() || name==requested) && viewer::smallShopUse(use)!=viewer::ShopUse::None) ++tagged;
        std::cout << std::fixed << std::setprecision(2);
        for (const auto& [name,source]:sources) {
            if (!requested.empty() && name!=requested) continue;
            const auto use=viewer::smallShopUse(viewer::buildingUse(model,name));
            if (use==viewer::ShopUse::None) continue;
            ++candidates;
            std::cout << name << ",profile=" << profile(use);
            if (model.authoredFloorplans.count(name)) {
                ++authored; std::cout << ",authored override retained\n"; continue;
            }
            const auto sections=viewer::prepareBuildingSections(model,source,footprints,1);
            const auto* prepared=sections ? &*sections : nullptr;
            const auto plan=viewer::generateShopFloorplan(model,source,panels,prepared);
            if (plan) {
                ++generated;
                if (plan->shop!=use) throw std::runtime_error(name+": shop profile disagrees with source evidence");
                const auto roles=roomRoles(*plan,source);
                const bool reachable=interior_audit::connected(*plan,doors,source.doors);
                accepted+=reachable; unreachable+=!reachable;
                if (reachable) { withStockroom+=roles[1]>0; withToilet+=roles[2]>0; }
                std::cout << ",area=" << interior_audit::groundArea(*plan) << "m2,floors=" << plan->upperFloors.size()+1
                          << ",sales=" << roles[0] << ",stockrooms=" << roles[1] << ",staff_wc=" << roles[2]
                          << ",internal_doors=" << plan->doors.size() << ',' << (reachable ? "connected" : "unreachable");
                if (reachable) {
                    if (furnish) {
                        const auto content=interior_audit::inspectFurniture(*plan,doors,*collision,physics,model,
                            &viewer::populateShopFurniture,80,true);
                        furnishings.items+=content.items; furnishings.samples+=content.samples;
                        std::cout << ",items=" << content.items << ",clear_prop_samples=" << content.samples;
                    }
                    std::cout << '\n'; continue;
                }
            } else {
                ++rejected;
                std::cout << ",shop rejected,exterior_doors=" << source.doors.size();
            }
            const auto fallback=viewer::generateUtilityFloorplan(model,source,panels,prepared);
            if (fallback) {
                const bool reachable=interior_audit::connected(*fallback,doors,source.doors);
                genericConnected+=reachable;
                std::cout << ",generic_area=" << interior_audit::groundArea(*fallback) << "m2,generic_floors=" << fallback->upperFloors.size()+1
                          << ",generic_fallback=" << (reachable ? "connected" : "unreachable");
            } else std::cout << ",generic_fallback=rejected";
            std::cout << '\n';
        }
        std::cout << "Shop audit: " << tagged << " eligible metadata records, " << candidates << " building sources, "
                  << generated << " shop layouts, " << accepted << " connected shops, " << rejected << " rejected, "
                  << unreachable << " unreachable, " << authored << " authored overrides\n";
        std::cout << "Connected shops: " << withStockroom << " with stockrooms, " << withToilet << " with staff toilets; "
                  << genericConnected << " other candidates retain a connected generic fallback\n";
        if (furnish) std::cout << "Shop furnishing: " << furnishings.items << " initial bodies, " << furnishings.samples
                              << " standing-capsule samples clear (seed 42, before simulation)\n";
        return accepted ? 0 : 1;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
