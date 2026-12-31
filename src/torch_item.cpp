#include "torch_item.hpp"
#include "weapons.hpp"
#include "inventory/player_inventory.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
bool burningPart(const ItemModelPart& part) {
    return part.isAbsorbent() && !part.hasTag("soaked_water") &&
        (part.hasTag("soaked_gasoline") || part.hasTag("soaked_alcohol") ||
         part.hasTag("soaked_ethanol") || part.hasTag("soaked_isopropyl_alcohol"));
}
}
bool itemHasTorchParts(const Item& item) {
    const auto& parts=item.inventory().model.parts;
    return std::any_of(parts.begin(),parts.end(),burningPart);
}
const Item* equippedTorchItem(const Weapons& weapons,const PlayerInventory& inventory) {
    const Item* item=weapons.slot()<weaponIds.size() ? inventory.find(weapons.equipped().itemId) : weapons.meleeItem();
    return item && itemHasTorchParts(*item) ? item : nullptr;
}
std::vector<TorchFlame> itemTorchFlames(const Item& item,const glm::mat4& modelToSpace,glm::vec3 up) {
    std::vector<TorchFlame> result;
    up=glm::normalize(up);
    const auto& parts=item.inventory().model.parts;
    for (std::size_t index=0;index<parts.size();++index) {
        const auto& part=parts[index];
        if (!burningPart(part)) continue;
        const auto center=glm::vec3(modelToSpace*glm::vec4(part.center,1));
        float height=0,span=0;
        for (int corner=0;corner<8;++corner) {
            const auto top=part.shape==ItemModelShape::Frustum && (corner&2) ? part.topSize : glm::vec2(part.size.x,part.size.z);
            const auto offset=part.rotation*glm::vec3((corner&1 ? .5f : -.5f)*top.x,
                (corner&2 ? .5f : -.5f)*part.size.y,(corner&4 ? .5f : -.5f)*top.y);
            const auto delta=glm::vec3(modelToSpace*glm::vec4(offset,0));
            height=std::max(height,glm::dot(up,delta)); span=std::max(span,glm::length(delta)*2);
        }
        std::uint32_t seed=2166136261u;
        for (const auto character:item.id()) { seed^=static_cast<unsigned char>(character); seed*=16777619u; }
        result.push_back({center+up*(height+.003f),std::clamp(span*1.5f,.16f,.35f),seed+std::uint32_t(index)*1013904223u});
    }
    return result;
}
std::vector<MuzzleFlashLight> torchLights(const std::vector<TorchFlame>& flames,double seconds) {
    std::vector<MuzzleFlashLight> result;
    if (!std::isfinite(seconds)) return result;
    for (const auto& flame:flames) {
        if (result.size()==8) break;
        const float phase=float(flame.seed%1024u);
        const float flicker=1+.07f*std::sin(float(seconds)*17+phase)+.04f*std::sin(float(seconds)*29+phase);
        result.push_back({flame.point+glm::vec3(0,.08f,0),glm::vec3(4,1.8f,.4f)*flicker,7});
    }
    return result;
}
} // namespace viewer
