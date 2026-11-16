#include "industrial_floorplan.hpp"
#include "industrial_furnishing.hpp"
#include "interior_audit.hpp"
#include "building_use.hpp"
#include "utility_floorplan.hpp"

#include <array>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
const char* profile(viewer::IndustrialUse use) {
    switch (use) {
    case viewer::IndustrialUse::Garage: return "garage";
    case viewer::IndustrialUse::Workshop: return "workshop";
    case viewer::IndustrialUse::Warehouse: return "warehouse";
    case viewer::IndustrialUse::None: return "none";
    }
    throw std::runtime_error("Unknown industrial profile");
}

std::array<std::size_t,3> roomRoles(const viewer::HouseFloorplan& plan,const viewer::HouseSource& source) {
    using Purpose=viewer::HouseRoom::Purpose;
    const auto main=plan.industrial==viewer::IndustrialUse::Garage ? Purpose::Garage :
        plan.industrial==viewer::IndustrialUse::Workshop ? Purpose::Workshop : Purpose::Warehouse;
    std::array<std::size_t,3> result{};
    for (const auto& room:plan.rooms) {
        if (room.apartment) throw std::runtime_error(source.name+": industrial room has residential ownership");
        if (room.purpose==main) ++result[0];
        else if (room.purpose==Purpose::UtilityStorage || room.purpose==Purpose::StaffToilet) {
            if (room.storey!=0) throw std::runtime_error(source.name+": service room escaped the ground floor");
            ++result[room.purpose==Purpose::UtilityStorage ? 1 : 2];
        } else throw std::runtime_error(source.name+": industrial room has an unrelated purpose");
    }
    if (!result[0] || result[1]>1 || result[2]>1 ||
        (plan.industrial==viewer::IndustrialUse::Garage && (result[1] || result[2])))
        throw std::runtime_error(source.name+": inconsistent industrial room roles");
    if (plan.doors.size()>viewer::industrialDoorCapacity)
        throw std::runtime_error(source.name+": industrial door reservation exceeded");
    for (const auto& door:plan.doors)
        if (door.id<source.firstDoor || door.id-source.firstDoor>=viewer::industrialDoorCapacity)
            throw std::runtime_error(source.name+": industrial door escaped its stable reserved range");
    return result;
}
}

// Read-only verification of an existing publication, including native prop
// physics and original walking routes when --furnish is selected.
int main(int argc,char** argv) {
    try {
        if (argc<2) throw std::runtime_error("Usage: audit_industrial_interiors MAP.glb [BUILDING] [--furnish]");
        std::string requested;
        bool furnish=false;
        for (int i=2;i<argc;++i) {
            const std::string argument=argv[i];
            if (argument=="--furnish") furnish=true;
            else if (requested.empty() && argument.rfind("--",0)!=0) requested=argument;
            else throw std::runtime_error("Unknown industrial audit argument: "+argument);
        }
        auto model=viewer::loadModel(argv[1]);
        const auto panels=viewer::prepareDoorPanels(model);
        auto physics=std::make_shared<viewer::PhysicsWorld>();
        viewer::DoorLayer doors(panels,physics);
        std::unique_ptr<viewer::CollisionWorld> collision;
        if (furnish) collision=std::make_unique<viewer::CollisionWorld>(model,std::vector<viewer::TrunkCollider>{},&doors);
        const viewer::BuildingFootprints footprints(model);
        auto sources=interior_audit::collectSources(model,panels);
        // Allocate every eligible source before filtering. Doorless/rejected
        // candidates cannot shift the audit's other reserved identity ranges.
        for (auto& [name,source]:sources)
            if (viewer::industrialBuildingUse(viewer::buildingUse(model,name))!=viewer::IndustrialUse::None)
                source.firstDoor=doors.reserveRuntimeDoors(viewer::industrialDoorCapacity);
        std::size_t tagged=0,candidates=0,generated=0,accepted=0,rejected=0,unreachable=0,authored=0;
        std::size_t openRetries=0,genericConnected=0,withStorage=0,withToilet=0,empty=0;
        std::array<std::size_t,3> profiles{};
        interior_audit::FurnishStats furnishings;
        for (const auto& [name,use]:model.buildingUses)
            if ((requested.empty() || name==requested) && viewer::industrialBuildingUse(use)!=viewer::IndustrialUse::None) ++tagged;
        std::cout << std::fixed << std::setprecision(2);
        for (const auto& [name,source]:sources) {
            if (!requested.empty() && name!=requested) continue;
            const auto use=viewer::industrialBuildingUse(viewer::buildingUse(model,name));
            if (use==viewer::IndustrialUse::None) continue;
            ++candidates;
            std::cout << name << ",profile=" << profile(use);
            if (model.authoredFloorplans.count(name)) {
                ++authored; std::cout << ",authored override retained\n"; continue;
            }
            const auto sections=viewer::prepareBuildingSections(model,source,footprints,1);
            const auto* prepared=sections ? &*sections : nullptr;
            auto plan=viewer::generateIndustrialFloorplan(model,source,panels,prepared);
            bool reachable=false;
            if (plan) {
                ++generated;
                reachable=interior_audit::connected(*plan,doors,source.doors);
                if (!reachable && !plan->doors.empty()) {
                    // Mirror streaming: preserve the operational profile when
                    // optional service rooms cannot connect on this shell.
                    plan=viewer::generateIndustrialFloorplan(model,source,panels,prepared,false);
                    reachable=plan && interior_audit::connected(*plan,doors,source.doors);
                    if (reachable) ++openRetries;
                }
            }
            if (plan) {
                if (plan->industrial!=use) throw std::runtime_error(name+": industrial profile disagrees with direct evidence");
                const auto roles=roomRoles(*plan,source);
                accepted+=reachable; unreachable+=!reachable;
                if (reachable) {
                    withStorage+=roles[1]>0; withToilet+=roles[2]>0;
                    ++profiles[use==viewer::IndustrialUse::Garage ? 0 : use==viewer::IndustrialUse::Workshop ? 1 : 2];
                }
                std::cout << ",area=" << interior_audit::groundArea(*plan) << "m2,floors=" << plan->upperFloors.size()+1
                          << ",operational_rooms=" << roles[0] << ",storage=" << roles[1] << ",staff_wc=" << roles[2]
                          << ",internal_doors=" << plan->doors.size() << ',' << (reachable ? "connected" : "unreachable");
                if (reachable) {
                    if (furnish) {
                        const auto contents=interior_audit::inspectFurniture(*plan,doors,*collision,physics,model,
                            &viewer::populateIndustrialFurniture,96,false);
                        furnishings.items+=contents.items; furnishings.samples+=contents.samples; empty+=contents.items==0;
                        std::cout << ",items=" << contents.items << ",clear_prop_samples=" << contents.samples;
                    }
                    std::cout << '\n'; continue;
                }
            } else {
                ++rejected;
                std::cout << ",industrial rejected,exterior_doors=" << source.doors.size();
            }
            const auto fallback=viewer::generateUtilityFloorplan(model,source,panels,prepared);
            if (fallback) {
                const bool connected=interior_audit::connected(*fallback,doors,source.doors);
                genericConnected+=connected;
                std::cout << ",generic_area=" << interior_audit::groundArea(*fallback) << "m2,generic_floors=" << fallback->upperFloors.size()+1
                          << ",generic_fallback=" << (connected ? "connected" : "unreachable");
            } else std::cout << ",generic_fallback=rejected";
            std::cout << '\n';
        }
        std::cout << "Industrial audit: " << tagged << " eligible metadata records, " << candidates << " building sources, "
                  << generated << " layouts, " << accepted << " connected, " << rejected << " rejected, "
                  << unreachable << " unreachable, " << authored << " authored overrides\n";
        std::cout << "Connected profiles: " << profiles[0] << " garages, " << profiles[1] << " workshops, " << profiles[2]
                  << " warehouses; " << withStorage << " with storage, " << withToilet << " with staff toilets, "
                  << openRetries << " open-layout navigation retries; " << genericConnected << " neutral connected fallbacks\n";
        if (furnish) std::cout << "Industrial furnishing: " << furnishings.items << " initial bodies, " << furnishings.samples
                              << " standing-capsule samples clear, " << empty << " safely empty layouts (seed 42, before simulation)\n";
        return accepted ? 0 : 1;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
