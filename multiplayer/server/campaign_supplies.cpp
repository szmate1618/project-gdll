#include "campaign_session.hpp"
#include "collision_box.hpp"
#include "item_model_geometry.hpp"
#include <algorithm>
#include <glm/gtc/constants.hpp>
#include <stdexcept>
#include <string>

namespace multiplayer {
namespace {
constexpr std::array<const char*,3> crateIds{"supply_firearms_crate","supply_ammo_crate","supply_gear_crate"};
constexpr glm::vec3 up{0,1,0};

glm::vec3 modelSize(const viewer::Item& item) {
    const auto& model=item.inventory().model;
    if (model.parts.empty()) throw std::runtime_error("Missing supply model: "+item.prototype());
    const auto bounds=viewer::itemModelBounds(model);
    return bounds.maximum-bounds.minimum;
}

struct Placement {
    glm::vec3 base;
    glm::quat rotation;
    glm::vec3 point(glm::vec3 offset) const { return base+rotation*offset; }
};

struct SupplyDrop {
    Placement site;
    glm::vec3 size;
};
} // namespace

glm::vec3 CampaignSession::rackPosition(std::size_t rack) const {
    const auto& location=racks_[rack];
    const auto prop=scene_.groundItems->prop(location.crate);
    return prop ? prop->center() : location.origin;
}

void CampaignSession::placeSupplies(const CampaignCheckpoint* saved) {
    auto& items=*scene_.groundItems;
    std::mt19937 random(seed("supply/crates"));
    const auto sample=[&](float range) { return std::uniform_real_distribution<float>(-range,range)(random); };
    const auto footing=[&](glm::vec2 p,float yaw) {
        const auto hit=scene_.collision->groundAt(p.x,p.y,scene_.model.boundsMin.y-1,scene_.model.boundsMax.y+1,true);
        if (!hit || hit->normal.y<.9f) throw std::runtime_error("Unsupported campaign crate");
        return Placement{{p.x,hit->height+.015f,p.y},glm::quat(up,hit->normal)*glm::angleAxis(yaw,up)};
    };
    // Catalog crates and earlier five-panel custom crates both have loose
    // lids. Never recreate a box or lid someone moved off the ground.
    const bool restored=saved && std::any_of(saved->ground.begin(),saved->ground.end(),[](const auto& entry) {
        for (const std::string prototype:crateIds)
            if (entry.prototype==prototype || entry.prototype==prototype+"_lid") return true;
        return entry.item.rfind("campaign_lid_",0)==0 ||
            (entry.item.rfind("campaign_crate_",0)==0 && (!entry.crafted || entry.crafted->model.parts.size()==5));
    });
    std::array<std::optional<SupplyDrop>,crateIds.size()> drops;
    for (std::size_t i=0; i<racks_.size(); ++i) {
        const std::string prototype=crateIds[i];
        auto& rack=racks_[i];
        const auto anchor=config_.cache+glm::vec2((float(i)-1)*3.25f,-3.6f);
        const auto p=anchor+glm::vec2(sample(.45f),sample(.70f));
        if (saved) {
            const auto legacyId="campaign_crate_"+std::to_string(i);
            const auto existing=std::find_if(saved->ground.begin(),saved->ground.end(),
                [&](const auto& entry) { return entry.prototype==prototype || entry.item==legacyId; });
            if (restored) {
                rack=existing!=saved->ground.end() ? Rack{existing->center,existing->id} : Rack{footing(p,0).base,0};
                continue;
            }
            // Replace the previous fixed-lid version if present.
            if (existing!=saved->ground.end()) items.erase(existing->id);
        }
        // Scatter on the north shoulder, clear of the truck and its doors.
        const auto site=footing(p,sample(glm::pi<float>()));
        const auto crate=makeItem(prototype);
        const auto size=modelSize(crate);
        drops[i]=SupplyDrop{site,size};
        const auto center=site.point(up*(size.y*.5f));
        if (!saved) {
            for (const auto& contact:scene_.collision->contacts(viewer::CollisionBox{center,size*.5f,site.rotation}))
                if (!contact.terrain && contact.depth>0) throw std::runtime_error("Obstructed campaign crate");
        }
        rack={site.base,items.add(crate,0,{},center,{},site.rotation)};

        const auto lid=makeItem(prototype+"_lid");
        const auto lidSize=modelSize(lid);
        if (i==2) {
            // Leave room for both footprints at any relative yaw.
            const auto radius=[](glm::vec3 s) { return glm::length(glm::vec2(s.x,s.z))*.5f; };
            const float distance=radius(size)+radius(lidSize)+.1f;
            const auto ground=footing(p+glm::vec2(distance,sample(.4f)),sample(glm::pi<float>()));
            items.add(lid,0,{},ground.point(up*(lidSize.y*.5f)),{},ground.rotation);
        } else {
            // Above the last falling item, with one corner overhanging the rim.
            const float side=i==0 ? 1.f : -1.f;
            const float releaseHeight=size.y+(i==0?.66f:.44f)+lidSize.y*.5f;
            const auto offset=glm::vec3(side*size.x*(.22f+sample(.04f)),releaseHeight,sample(size.z*.12f));
            const auto turn=glm::angleAxis(side*(.4f+sample(.15f)),up);
            items.add(lid,0,{},site.point(offset),{},site.rotation*turn);
        }
    }

    // Order is part of the save format. The same index identifies a supply
    // in the item tag and in the collected bitmask, independent of its crate.
    std::array<int,crateIds.size()> layer{};
    const auto drop=[&](std::size_t rack,const char* id,const char* name,glm::quat flat,
                        int quantity=0,std::optional<viewer::WeaponItem> weapon={}) {
        const auto index=supplies_.size();
        const auto tag="campaign_supply_"+std::to_string(index);
        supplies_.push_back({tag,name,rack});
        const int n=layer[rack]++;
        if (!drops[rack] || (saved && (saved->collected & (1u<<index)))) return;
        const auto& [site,size]=*drops[rack];
        // Split the fall into short, non-overlapping layers. The long guns
        // enter lengthwise, then the pistols fall in pairs from opposite ends.
        glm::vec3 offset;
        float yaw=sample(glm::pi<float>());
        if (rack==0 && n<2) {
            offset={sample(size.x*.08f),.08f+n*.15f,sample(size.z*.10f)};
            yaw=(yaw<0 ? 0.f : glm::pi<float>())+sample(.26f);
        } else if (rack==0) {
            offset={(n%2 ? 1.f : -1.f)*size.x*(.21f+sample(.06f)),.37f+(n-2)/2*.11f,sample(size.z*.22f)};
        } else if (rack==1) {
            offset={sample(size.x*.37f),.05f+n*.045f,sample(size.z*.32f)};
        } else {
            // Let the knives land flat before the bulkier grenades fall on top.
            constexpr float heights[]={.34f,.49f,.07f,.18f};
            offset={sample(size.x*.22f),heights[n],sample(size.z*.11f)};
        }
        offset.y+=size.y;
        const auto position=site.point(offset);
        const auto rotation=site.rotation*glm::angleAxis(yaw,up)*glm::quat(glm::vec3(sample(.12f),0,sample(.12f)))*flat;
        if (saved) {
            // Lift only uncollected entries at the old cache, keeping their IDs.
            for (const auto& entry:items.nearby(site.base)) if (entry.item.hasTag(tag)) {
                items.collisionBodies().setPose(items.rootBody(entry.id)->pose.index,position,rotation);
                break;
            }
        } else items.add(makeItem(id).withTag(tag),quantity,weapon,position,{},rotation);
    };
    const auto across=glm::angleAxis(glm::half_pi<float>(),up);
    const auto gun=glm::inverse(across)*glm::angleAxis(glm::half_pi<float>(),glm::vec3(0,0,1));
    const auto flat=across*glm::angleAxis(glm::half_pi<float>(),glm::vec3(1,0,0));
    for (int i=0;i<2;++i) drop(0,"submachine_gun","SMG",gun,0,viewer::WeaponItem{1,30,0});
    for (int i=0;i<4;++i) drop(0,"pistol","pistol",gun,0,viewer::WeaponItem{0,12,0});
    drop(2,"he_grenade","grenade",{1,0,0,0},0,viewer::WeaponItem{4,1,0});
    drop(2,"he_grenades","grenade stack",{1,0,0,0},5);
    for (int i=0;i<2;++i) drop(2,"hunting_knife","knife",flat);
    for (int i=0;i<6;++i) drop(1,i<4?"smg_rounds":"pistol_rounds",i<4?"SMG ammo":"pistol ammo",flat,60);
}
} // namespace multiplayer
