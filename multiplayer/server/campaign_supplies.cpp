#include "campaign_session.hpp"
#include "collision_box.hpp"
#include "item_model_geometry.hpp"
#include <glm/gtc/constants.hpp>
#include <stdexcept>
#include <string>

namespace multiplayer {
namespace {
constexpr const char* firearms="supply_firearms_crate";
constexpr const char* ammo="supply_ammo_crate";
constexpr const char* gear="supply_gear_crate";
constexpr glm::vec3 up{0,1,0};

struct CrateSite {
    std::string prototype;
    glm::vec2 anchor;
};
std::vector<CrateSite> crateSites(const CampaignConfig& config) {
    const auto shoulder=config.cache+glm::vec2(0,-3.6f);
    std::vector<CrateSite> sites{
        {firearms,shoulder-glm::vec2(3.25f,0)},
        {ammo,shoulder},
        {gear,shoulder+glm::vec2(3.25f,0)}
    };
    for (std::size_t i=0;i<config.supplyStops.size();++i) {
        const auto& stop=config.supplyStops[i];
        const bool yard=i+1==config.supplyStops.size();
        sites.push_back({yard ? firearms : ammo,stop.crates[0]});
        sites.push_back({gear,stop.crates[1]});
    }
    return sites;
}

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
struct SupplyItem {
    std::size_t rack;
    const char* prototype;
    glm::quat rotation;
    int quantity;
    std::optional<viewer::WeaponItem> weapon;
};

std::vector<SupplyItem> supplyItems() {
    std::vector<SupplyItem> result;
    const auto add=[&](std::size_t rack,const char* id,glm::quat rotation,
                       int quantity=0,std::optional<viewer::WeaponItem> weapon={}) {
        result.push_back({rack,id,rotation,quantity,weapon});
    };
    const auto across=glm::angleAxis(glm::half_pi<float>(),up);
    const auto gun=glm::inverse(across)*glm::angleAxis(glm::half_pi<float>(),glm::vec3(0,0,1));
    const auto flat=across*glm::angleAxis(glm::half_pi<float>(),glm::vec3(1,0,0));
    for (int i=0;i<2;++i) add(0,"submachine_gun",gun,0,viewer::WeaponItem{1,30,0});
    for (int i=0;i<4;++i) add(0,"pistol",gun,0,viewer::WeaponItem{0,12,0});
    for (int i=0;i<6;++i) add(2,"he_grenade",{1,0,0,0},0,viewer::WeaponItem{4,1,0});
    for (int i=0;i<2;++i) add(2,"hunting_knife",flat);
    for (int i=0;i<6;++i) add(1,i<4?"smg_rounds":"pistol_rounds",flat,60);

    const glm::quat upright{1,0,0,0};
    add(3,"shotgun_shells",flat,12);
    add(3,"pistol_rounds",flat,60);
    add(4,"bandage",upright,6);
    add(4,"painkiller",upright,4);
    add(5,"smg_rounds",flat,60);
    add(5,"shotgun_shells",flat,12);
    add(6,"advanced_bandage",upright,4);
    add(6,"splint",upright,2);
    for (int i=0;i<2;++i) add(7,"submachine_gun",gun,0,viewer::WeaponItem{1,30,0});
    for (int i=0;i<5;++i) add(8,"he_grenade",upright,0,viewer::WeaponItem{4,1,0});
    add(8,"advanced_bandage",upright,6);
    return result;
}
} // namespace

void CampaignSession::prepareSupplies() {
    const auto sites=crateSites(config_);
    auto& items=*scene_.groundItems;
    std::mt19937 random(seed("supply/crates"));
    const auto sample=[&](float range) { return std::uniform_real_distribution<float>(-range,range)(random); };
    const auto footing=[&](glm::vec2 p,float yaw) {
        const auto hit=scene_.collision->groundAt(p.x,p.y,scene_.model.boundsMin.y-1,scene_.model.boundsMax.y+1,true);
        if (!hit || hit->normal.y<.9f) throw std::runtime_error("Unsupported campaign crate");
        return Placement{{p.x,hit->height+.015f,p.y},glm::quat(up,hit->normal)*glm::angleAxis(yaw,up)};
    };
    std::vector<SupplyDrop> drops;
    for (std::size_t i=0; i<sites.size(); ++i) {
        const auto& prototype=sites[i].prototype;
        const auto p=sites[i].anchor+glm::vec2(sample(.45f),sample(.70f));
        const auto site=footing(p,sample(glm::pi<float>()));
        const auto crate=makeItem(prototype);
        const auto size=modelSize(crate);
        drops.push_back({site,size});
        const auto center=site.point(up*(size.y*.5f));
        for (const auto& contact:scene_.collision->contacts(viewer::CollisionBox{center,size*.5f,site.rotation}))
            if (!contact.terrain && contact.depth>0) throw std::runtime_error("Obstructed campaign crate");
        items.place(crate,0,{},center,{},site.rotation);

        const auto lid=makeItem(prototype+"_lid");
        const auto lidSize=modelSize(lid);
        if (i==2) {
            // Leave room for both footprints at any relative yaw.
            const auto radius=[](glm::vec3 s) { return glm::length(glm::vec2(s.x,s.z))*.5f; };
            const float distance=radius(size)+radius(lidSize)+.1f;
            const auto ground=footing(p+glm::vec2(distance,sample(.4f)),sample(glm::pi<float>()));
            items.place(lid,0,{},ground.point(up*(lidSize.y*.5f)),{},ground.rotation);
        } else {
            // Above the last falling item, with one corner overhanging the rim.
            const float side=prototype==firearms ? 1.f : -1.f;
            const float releaseHeight=size.y+(prototype==firearms?.66f:.44f)+lidSize.y*.5f;
            const auto offset=glm::vec3(side*size.x*(.22f+sample(.04f)),releaseHeight,sample(size.z*.12f));
            const auto turn=glm::angleAxis(side*(.4f+sample(.15f)),up);
            items.place(lid,0,{},site.point(offset),{},site.rotation*turn);
        }
    }

    std::vector<int> layer(sites.size());
    for (const auto& supply:supplyItems()) {
        const auto rack=supply.rack;
        const int n=layer[rack]++;
        const auto& [site,size]=drops[rack];
        // Split the fall into short, non-overlapping layers. The long guns
        // enter lengthwise, then the pistols fall in pairs from opposite ends.
        glm::vec3 offset;
        float yaw=sample(glm::pi<float>());
        if (sites[rack].prototype==firearms && n<2) {
            offset={sample(size.x*.08f),.08f+n*.15f,sample(size.z*.10f)};
            yaw=(yaw<0 ? 0.f : glm::pi<float>())+sample(.26f);
        } else if (sites[rack].prototype==firearms) {
            offset={(n%2 ? 1.f : -1.f)*size.x*(.21f+sample(.06f)),.37f+(n-2)/2*.11f,sample(size.z*.22f)};
        } else if (rack==2 || rack==8) {
            // Drop individual grenades in two rows after the knives or
            // bandages, below the release height of the yard crate lid.
            if (supply.weapon)
                offset={.20f*(n%3-1),.31f,n<3 ? -.11f : .11f};
            else
                offset={sample(size.x*.18f),rack==2 && n==7 ? .18f : .07f,sample(size.z*.10f)};
        } else if (rack>=3) {
            // Separate stacks across the bottom so the dressing packs and
            // splints land flat without falling on the smaller items.
            offset={(n ? 1.f : -1.f)*size.x*.20f,.09f+sample(.02f),sample(.025f)};
            yaw=sample(.15f);
        } else {
            offset={sample(size.x*.37f),.05f+n*.045f,sample(size.z*.32f)};
        }
        offset.y+=size.y;
        const auto position=site.point(offset);
        const auto rotation=site.rotation*glm::angleAxis(yaw,up)*glm::quat(glm::vec3(sample(.12f),0,sample(.12f)))*supply.rotation;
        items.place(makeItem(supply.prototype),supply.quantity,supply.weapon,position,{},rotation);
    }
}
} // namespace multiplayer
