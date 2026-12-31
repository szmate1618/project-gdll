#include "item.hpp"
#include "item_mass.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include <set>

namespace viewer {
namespace {
bool finite(glm::vec3 value) { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); }
bool validRotation(glm::quat q) {
    return std::isfinite(q.w) && std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::abs(glm::length(q)-1)<.001f;
}
void validateModel(ItemModelConfig& model) {
    if (model.parts.empty() || model.parts.size()>64 || model.mesh.size()>4095 || model.mesh.size()%3 ||
        !std::isfinite(model.massKg) || model.massKg<=0 || model.massKg>1000)
        throw std::invalid_argument("Invalid custom model");
    glm::vec3 minimum(std::numeric_limits<float>::infinity()), maximum(-minimum);
    std::set<std::string> names;
    (void)itemPartMasses(model);
    for (auto& part:model.parts) {
        validateItemTags(part.tags);
        if (part.name.empty() || part.name.size()>128 || !names.insert(part.name).second || part.material.empty() || part.material.size()>64 ||
            !finite(part.center) || glm::any(glm::greaterThan(glm::abs(part.center),glm::vec3(4))) ||
            !finite(part.size) || glm::any(glm::lessThanEqual(part.size,glm::vec3(0))) || glm::any(glm::greaterThan(part.size,glm::vec3(4))) ||
            !finite(part.color) || glm::any(glm::lessThan(part.color,glm::vec3(0))) || glm::any(glm::greaterThan(part.color,glm::vec3(1))) ||
            !validRotation(part.rotation) || (part.shape!=ItemModelShape::Box && part.shape!=ItemModelShape::Frustum))
            throw std::invalid_argument("Invalid custom model part");
        if (!std::isfinite(part.topSize.x) || !std::isfinite(part.topSize.y) ||
            glm::any(glm::lessThanEqual(part.topSize,glm::vec2(0))) || glm::any(glm::greaterThan(part.topSize,glm::vec2(4))))
            throw std::invalid_argument("Invalid custom part footprint");
        validateMeleeColliders(part);
        part.rotation=glm::normalize(part.rotation);
        const auto top=part.shape==ItemModelShape::Frustum ? part.topSize : glm::vec2(part.size.x,part.size.z);
        for (int level=0;level<2;++level) for (int corner=0;corner<4;++corner) {
            const auto footprint=level ? top : glm::vec2(part.size.x,part.size.z);
            const auto point=part.center+part.rotation*glm::vec3((corner&1 ? .5f : -.5f)*footprint.x,
                (level ? .5f : -.5f)*part.size.y,(corner&2 ? .5f : -.5f)*footprint.y);
            minimum=glm::min(minimum,point); maximum=glm::max(maximum,point);
        }
    }
    for (auto& vertex:model.mesh) {
        if (!finite(vertex.position) || glm::any(glm::greaterThan(glm::abs(vertex.position),glm::vec3(4))) ||
            !finite(vertex.normal) || std::abs(glm::length(vertex.normal)-1)>.001f || !finite(vertex.color) ||
            glm::any(glm::lessThan(vertex.color,glm::vec3(0))) || glm::any(glm::greaterThan(vertex.color,glm::vec3(1))))
            throw std::invalid_argument("Invalid custom mesh vertex");
        vertex.normal=glm::normalize(vertex.normal);
        minimum=glm::min(minimum,vertex.position); maximum=glm::max(maximum,vertex.position);
    }
    for (std::size_t first=0;first<model.mesh.size();first+=3)
        if (glm::length(glm::cross(model.mesh[first+1].position-model.mesh[first].position,
            model.mesh[first+2].position-model.mesh[first].position))<=1e-12f)
            throw std::invalid_argument("Degenerate custom mesh triangle");
    if (glm::any(glm::greaterThan(maximum-minimum,glm::vec3(4))))
        throw std::invalid_argument("Custom model exceeds the 4 metre body limit");
}
}
void validateMeleeColliders(const ItemModelPart& part) {
    // Both primitives are convex. Checking the endpoints bounds the whole edge.
    const auto inside=[&](glm::vec3 p) {
        constexpr float tolerance=1e-5f; // Metres, allowing for float round-off.
        if (!finite(p) || std::abs(p.y) > part.size.y*.5f+tolerance) return false;
        auto footprint=glm::vec2(part.size.x,part.size.z);
        if (part.shape==ItemModelShape::Frustum)
            footprint=glm::mix(footprint,part.topSize,std::clamp(p.y/part.size.y+.5f,0.f,1.f));
        return std::abs(p.x)<=footprint.x*.5f+tolerance && std::abs(p.z)<=footprint.y*.5f+tolerance;
    };
    if (part.bladeEdges.size()>maxBladeEdgesPerPart)
        throw std::invalid_argument(part.name+" has too many blade_edges");
    for (const auto& edge:part.bladeEdges)
        if (!inside(edge[0]) || !inside(edge[1]) || glm::distance(edge[0],edge[1])<1e-6f)
            throw std::invalid_argument(part.name+".blade_edges requires distinct endpoints within the part");
    if (part.thrustPoint && !inside(*part.thrustPoint))
        throw std::invalid_argument(part.name+".thrust_point must lie within the part");
}
bool validItemTag(std::string_view tag) {
    return !tag.empty() && tag.size()<=64 && std::all_of(tag.begin(),tag.end(),[](unsigned char c) {
        return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c=='-';
    });
}
void validateItemTags(const std::vector<std::string>& tags) {
    if (tags.size()>32) throw std::invalid_argument("Too many item tags");
    std::set<std::string> unique;
    for (const auto& tag:tags)
        if (!validItemTag(tag) || !unique.insert(tag).second) throw std::invalid_argument("Invalid or duplicate item tag");
}
int itemQuantityScale(const ItemInventoryConfig& inventory) {
    return inventory.quantityUnit == "m" ? 1000 : 1;
}
std::optional<int> itemQuantityFromDisplay(const ItemInventoryConfig& inventory, double amount) {
    if (!std::isfinite(amount) || amount < 0 ||
        (inventory.quantityUnit != "count" && inventory.quantityUnit != "m")) return {};
    const double scaled = amount * itemQuantityScale(inventory);
    if (!std::isfinite(scaled) || scaled > std::numeric_limits<int>::max()) return {};
    const double rounded = std::round(scaled);
    // TOML decimals pass through binary floating point. Tolerate representation
    // error, not an authored fraction of the item's smallest quantum.
    if (std::abs(scaled - rounded) > 1e-6) return {};
    return static_cast<int>(rounded);
}
std::string formatItemQuantity(const ItemInventoryConfig& inventory, int amount) {
    if (amount < 0) throw std::invalid_argument("Cannot format a negative item quantity");
    if (inventory.quantityUnit != "m") return std::to_string(amount);
    auto result = std::to_string(amount / 1000);
    if (const int remainder = amount % 1000) {
        auto decimals = std::to_string(1000 + remainder).substr(1);
        while (decimals.back() == '0') decimals.pop_back();
        result += "." + decimals;
    }
    return result + " m";
}
Item::Item(std::string id, ItemInventoryConfig inventory, WeaponConfig gameplay, std::vector<std::string> tags)
    : id_(std::move(id)), prototype_(id_), inventory_(std::move(inventory)), gameplay_(std::move(gameplay)), tags_(std::move(tags)) {
    const bool weapon = inventory_.type == "weapon" && gameplay_.id == id_ &&
        inventory_.ammoType.empty() && !inventory_.stackable && inventory_.maxStack == 1;
    const bool ammo = inventory_.type == "ammo" && gameplay_.id.empty() &&
        !inventory_.ammoType.empty() && inventory_.maxStack > 0 &&
        (inventory_.stackable || (inventory_.liquidContainer && inventory_.maxStack==1));
    const bool medical = inventory_.type == "medical" && gameplay_.id.empty() &&
        inventory_.ammoType.empty() && inventory_.stackable && inventory_.maxStack > 0;
    const bool equipment = (inventory_.type == "equipment" || inventory_.type == "liquid_container") && gameplay_.id.empty() &&
        inventory_.ammoType.empty() && inventory_.maxStack > 0 &&
        (inventory_.stackable || inventory_.maxStack == 1);
    const bool quantity = inventory_.quantityUnit == "count" ||
        (inventory_.quantityUnit == "m" && equipment && inventory_.stackable);
    if (id_.empty() || inventory_.name.empty() || (!weapon && !ammo && !medical && !equipment) ||
        !quantity || (inventory_.meleeDamage && (!std::isfinite(*inventory_.meleeDamage) ||
            *inventory_.meleeDamage<0 || *inventory_.meleeDamage>1)) ||
        inventory_.width < 1 || inventory_.width > 16 || inventory_.height < 1 || inventory_.height > 16)
        throw std::invalid_argument("Invalid inventory/gameplay components for item " + id_);
    if (inventory_.type=="liquid_container" && !inventory_.liquidContainer)
        throw std::invalid_argument("Liquid container item needs a cavity definition");
    if (sprayColor()!=noSprayColor) {
        if (!equipment || inventory_.stackable || inventory_.liquidContainer)
            throw std::invalid_argument("Invalid spray can");
        liquidFillLitres_=sprayCapacityLitres;
    }
    if (inventory_.liquidContainer) {
        if (inventory_.stackable) throw std::invalid_argument("Liquid containers cannot stack");
        validateLiquidContainer(*inventory_.liquidContainer);
        liquidFillLitres_=inventory_.liquidContainer->initialFillLitres;
    }
}
Item Item::renamed(const std::string& id) const {
    if (id.empty()) throw std::invalid_argument("Empty inventory instance ID");
    // The constructor validates a definition against its gameplay ID.
    // A second instance retains that definition and all runtime metadata.
    auto result = *this;
    result.id_ = id;
    return result;
}
Item Item::withFootprint(int width,int height) const {
    if (width<1 || width>16 || height<1 || height>16) throw std::invalid_argument("Invalid item footprint");
    auto result=*this;
    result.inventory_.width=width; result.inventory_.height=height;
    return result;
}
Item Item::withLiquidFill(float litres) const {
    const float capacity=inventory_.liquidContainer ? inventory_.liquidContainer->capacityLitres : sprayCapacityLitres;
    if (!hasLiquidFill() || !std::isfinite(litres) || litres<0 || litres>capacity)
        throw std::invalid_argument("Invalid liquid container fill");
    auto result=*this;
    result.liquidFillLitres_=litres;
    return result;
}
Item Item::withModel(ItemModelConfig model) const {
    validateModel(model);
    auto inventory=inventory_;
    inventory.type="equipment"; inventory.ammoType.clear(); inventory.stackable=false; inventory.maxStack=1;
    inventory.quantityUnit="count"; inventory.model=std::move(model);
    inventory.liquidContainer.reset();
    inventory.chop.reset(); // Rebuilt assemblies use their own part-local contacts.
    auto tags=tags_;
    tags.erase(std::remove(tags.begin(),tags.end(),"canopy"),tags.end());
    auto result=Item(id_,std::move(inventory),WeaponConfig{},std::move(tags));
    result.prototype_=prototype_; result.grips_=grips_; result.custom_=true;
    return result;
}
Item Item::withCrafting(ItemModelConfig model, std::vector<ItemGrip> grips) const {
    if (grips.empty() || grips.size()>8) throw std::invalid_argument("Invalid crafted grip count");
    for (auto& grip:grips) {
        if (!finite(grip.position) || glm::any(glm::greaterThan(glm::abs(grip.position),glm::vec3(4))) || !validRotation(grip.rotation))
            throw std::invalid_argument("Invalid crafted grip");
        grip.rotation=glm::normalize(grip.rotation);
    }
    auto result=withModel(std::move(model));
    auto tags=tags_;
    tags.erase(std::remove_if(tags.begin(),tags.end(),[](const std::string& tag) {
        return tag=="canopy" || tag=="nail" || tag=="bind" || tag=="binding_marker" || tag=="stake" || tag=="throwable" ||
            tag=="replenishable" || tag=="wall_mounted";
    }),tags.end());
    for (const auto* tag:{"crafted","melee","crafting"})
        if (std::find(tags.begin(),tags.end(),tag)==tags.end()) tags.emplace_back(tag);
    if (tags.size()>32) throw std::invalid_argument("Too many crafted item tags");
    result.tags_=std::move(tags);
    result.grips_=std::move(grips);
    return result;
}
bool ItemModelPart::hasTag(std::string_view tag) const {
    return std::find(tags.begin(), tags.end(), tag) != tags.end();
}
bool ItemModelPart::isAbsorbent() const {
    return hasTag("absorbent") || hasTag("rag") || hasTag("bandage");
}
bool Item::hasTag(std::string_view tag) const {
    return std::find(tags_.begin(), tags_.end(), tag) != tags_.end();
}
Item Item::withTag(std::string tag) const {
    auto result=*this;
    if (!result.hasTag(tag)) result.tags_.push_back(std::move(tag));
    validateItemTags(result.tags_);
    result.runtimeTags_=true;
    return result;
}
Item Item::withPartTag(std::size_t part,std::string tag) const {
    auto result=*this;
    auto& tags=result.inventory_.model.parts.at(part).tags;
    if (std::find(tags.begin(),tags.end(),tag)==tags.end()) tags.push_back(std::move(tag));
    validateItemTags(tags);
    result.runtimeTags_=true;
    return result;
}
ItemTagState Item::tagState() const {
    ItemTagState result{tags_,{}};
    for (const auto& part:inventory_.model.parts) result.partTags.push_back(part.tags);
    return result;
}
Item Item::withTagState(const ItemTagState& state) const {
    validateItemTags(state.tags);
    if (state.partTags.size()!=inventory_.model.parts.size()) throw std::invalid_argument("Item part tag count disagrees with its geometry");
    auto result=*this;
    result.tags_=state.tags;
    for (std::size_t index=0;index<state.partTags.size();++index) {
        validateItemTags(state.partTags[index]);
        result.inventory_.model.parts[index].tags=state.partTags[index];
    }
    result.runtimeTags_=true;
    return result;
}
bool itemStacksCompatible(const Item& source, const Item& target) {
    const auto& a = source.inventory();
    const auto& b = target.inventory();
    if (!a.stackable || !b.stackable || a.type != b.type || a.quantityUnit != b.quantityUnit) return false;
    if (a.type == "ammo") return a.ammoType == b.ammoType;
    if (source.tags()!=target.tags() || a.model.parts.size()!=b.model.parts.size()) return false;
    // Two different supplies can have identical tags and impact sounds.
    const bool replenish = source.hasTag("replenishable");
    if (replenish && source.prototype() != target.prototype()) return false;
    for (std::size_t part=0;part<a.model.parts.size();++part)
        if (a.model.parts[part].tags!=b.model.parts[part].tags) return false;
    return (replenish || !a.acoustics.empty()) && a.acoustics == b.acoustics;
}
} // namespace viewer
