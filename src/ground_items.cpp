#include "ground_items.hpp"
#include "inventory/item_mass.hpp"
#include "inventory/pickup_placement.hpp"
#include "canopy.hpp"
#include "camera.hpp"
#include "door_layer.hpp"
#include "collision_world.hpp"
#include "physics_scene.hpp"
#include "item_model_geometry.hpp"
#include "nail_placement.hpp"
#include "binding_placement.hpp"
#include "grip_placement.hpp"
#include "object_interaction.hpp"
#include "physics_mount.hpp"
#include "vehicle_access.hpp"
#include "vehicle_layer.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace viewer {
namespace {
std::vector<PropCollider> modelColliders(const Item& item,int quantity,bool nailPreview=false) {
    const auto model=itemStackModel(item,quantity);
    const auto bounds=itemModelBounds(model);
    const auto center=(bounds.minimum+bounds.maximum)*.5f;
    if (nailPreview && item.hasTag("nail")) {
        const float radius=glm::length((bounds.maximum-bounds.minimum)*.5f);
        return {{PropColliderShape::Sphere,{},glm::vec3(radius),0}};
    }
    if (!item.custom() && item.prototype()=="furniture_rug")
        return {{PropColliderShape::Box,{},(bounds.maximum-bounds.minimum)*.5f,propMaterialId("fiber")}};
    std::vector<PropCollider> parts;
    const auto masses=itemPartMasses(model);
    for (std::size_t index=0;index<model.parts.size();++index) {
        const auto& part=model.parts[index];
        auto size=part.size;
        if (part.shape==ItemModelShape::Frustum) {
            size.x=std::max(size.x,part.topSize.x); size.z=std::max(size.z,part.topSize.y);
        }
        auto material = propMaterialId(part.material);
        if (!item.custom() && !material && item.hasTag("wood")) material = propMaterialId("wood");
        else if (!item.custom() && !material && item.hasTag("cardboard")) material = propMaterialId("cardboard");
        parts.push_back({PropColliderShape::Box,part.center-center,size*.5f,material,part.rotation,masses[index]});
    }
    return parts;
}
bool previewSphere(const Item& item,glm::vec3 halfExtents) {
    if (!item.hasTag("nail") || item.inventory().model.parts.empty()) return false;
    const auto bounds=itemModelBounds(item.inventory().model);
    const float radius=glm::length((bounds.maximum-bounds.minimum)*.5f);
    return glm::all(glm::lessThan(glm::abs(halfExtents-glm::vec3(radius)),glm::vec3(1e-5f)));
}
bool insertGroundItem(const GroundItem& entry, PlayerInventory& inventory, Weapons& weapons,
    const ItemPlacement& destination) {
    if (entry.weapon.has_value() != (entry.item.inventory().type == "weapon")) return false;
    if (!inventory.insert(entry.item, entry.quantity, destination)) return false;
    if (entry.weapon && !weapons.storeWeapon(entry.item, *entry.weapon)) return false;
    inventory.assignPickupShortcut(entry.item);
    weapons.syncAmmo(inventory);
    return true;
}
}
GroundItems::GroundItems(std::shared_ptr<PhysicsWorld> world, bool replica)
    : bodies_(std::move(world)), nextId_(replica ? std::uint64_t(1) << 63 : 1), replica_(replica) {
    sizes_.fill(glm::vec3(.15f, .1f, .3f));
    sizes_[stakeSlot] = {.06f, .04f, 1.5f};
    liquidEffects_=std::make_unique<LiquidEffects>(bodies_.physicsWorld(),replica);
    liquidEffects_->setAbsorber([this](const PhysicsProp& prop,b3ShapeId shape,std::string_view liquid) {
        return absorbLiquid(prop,shape,liquid);
    });
    if (!replica_) {
        bodies_.physicsWorld()->registerStepCallbacks(this,[this] { prepareLiquids(); },[] {});
        try {
            bodies_.physicsWorld()->registerGrabCallback(this, [this](b3BodyId body, bool) { releaseMount(body); });
        } catch (...) {
            bodies_.physicsWorld()->unregisterStepCallbacks(this);
            throw;
        }
    }
}
GroundItems::~GroundItems() {
    if (!replica_) {
        bodies_.physicsWorld()->unregisterGrabCallback(this);
        bodies_.physicsWorld()->unregisterStepCallbacks(this);
    }
    // Binding cleanup removes owned marker items and still needs these maps.
    // Release the controllers before automatic member destruction begins.
    grips_.reset();
    nails_.reset();
    bindings_.reset();
    mounts_.clear();
}
void GroundItems::appendPhysicsSupportPositions(std::vector<glm::vec3>& positions) const {
    positions.reserve(positions.size() + bodies_.count());
    for (std::size_t i = 0; i < bodies_.count(); ++i)
        if (bodies_.active(i)) positions.push_back(bodies_.pose(i).center);
    for (const auto& entry : canopies_)
        for (const auto& panel : entry.second->poses()) positions.push_back(panel.center);
}
void GroundItems::setModels(const std::array<Model, weaponIds.size()>& models) {
    for (std::size_t i = 0; i < models.size(); ++i) {
        centers_[i] = (models[i].boundsMin + models[i].boundsMax) * .5f;
        sizes_[i] = glm::max(models[i].boundsMax - models[i].boundsMin, glm::vec3(.04f));
        auto& points=storageModelPoints_[i]; points.clear();
        for (const auto& draw:models[i].draws)
            for (const auto& vertex:models[i].primitives.at(draw.primitive).vertices)
                points.push_back(glm::vec3(draw.transform*glm::vec4(vertex.position,1)));
    }
}
glm::vec3 GroundItems::boxSize(const Item& item, std::optional<WeaponItem> weapon) const {
    if (item.inventory().model.parts.empty() && item.hasTag("stake")) return sizes_[stakeSlot];
    if (weapon) return sizes_.at(weapon->slot);
    return {.16f,.08f,.12f};
}
std::uint64_t GroundItems::add(const Item& definition, int quantity, std::optional<WeaponItem> weapon,
    glm::vec3 center, glm::vec3 velocity, glm::quat rotation, glm::vec3 angularVelocity) {
    return place(instances_.create(definition), quantity, weapon, center, velocity, rotation, angularVelocity);
}
std::uint64_t GroundItems::splitOne(const Item& stack, glm::vec3 center) {
    const auto id = add(stack, 1, {}, center);
    entries_.back().sourceStack = stack.id();
    return id;
}
std::uint64_t GroundItems::place(const Item& item, int quantity, std::optional<WeaponItem> weapon,
    glm::vec3 center, glm::vec3 velocity, glm::quat rotation, glm::vec3 angularVelocity) {
    const auto id = nextId_++;
    spawn(id,item,quantity,weapon,center,velocity,rotation,angularVelocity);
    return id;
}
void GroundItems::spawn(std::uint64_t id, const Item& item, int quantity, std::optional<WeaponItem> weapon,
    glm::vec3 center, glm::vec3 velocity, glm::quat rotation, glm::vec3 angularVelocity) {
    if (!item.id()) throw std::invalid_argument("Ground items require an instance ID");
    if (item.gameplay().grenade && (quantity || !weapon || weapon->slot != nativeWeaponSlot(item) ||
        !item.gameplay().validLoad(weapon->loaded)))
        throw std::invalid_argument("Expected a single throwable weapon");
    BoxSpawnMotion motion;
    motion.velocity = velocity;
    motion.rotation = rotation;
    motion.angularVelocity = angularVelocity;
    motion.acoustics = item.inventory().acoustics.empty() ? "crate" : item.inventory().acoustics;
    motion.mass = itemMassKg(item,quantity);
    // A weapon's broad pickup box is mostly air. A bottle displaces its shell
    // and enclosed volume even as pouring changes its mass.
    if (item.hasTag("stake")) motion.displacement = motion.mass / 650.f;
    else if (weapon) motion.displacement = motion.mass / 3200.f;
    if (const auto& container = item.inventory().liquidContainer)
        motion.displacement = .001f * container->capacityLitres;
    if (motion.mass<=0) throw std::invalid_argument("Cannot spawn an empty item stack");
    motion.friction = 1;
    motion.continuous = true;
    if (item.hasTag("wood")) motion.materialId=propMaterialId("wood");
    else if (item.hasTag("cardboard")) motion.materialId=propMaterialId("cardboard");
    auto size = boxSize(item,weapon);
    if (item.hasTag("canopy")) {
        auto cloth = Canopy::motion(bodies_.physicsWorld(),replica_);
        cloth.velocity = velocity; cloth.angularVelocity = angularVelocity; cloth.rotation = rotation;
        motion = cloth;
        center += rotation*Canopy::panelOffset(Canopy::rootPanel);
        size = {Canopy::panelSize,Canopy::thickness,Canopy::panelSize};
    }
    const bool modeled=!item.inventory().model.parts.empty() && !item.hasTag("canopy");
    const auto index = modeled ? bodies_.addCompound(center,modelColliders(item,quantity),motion) : bodies_.add(center,size,motion);
    try {
        if (item.hasTag("canopy")) canopies_.emplace(id,std::make_unique<Canopy>(bodies_.prop(index),replica_));
        entries_.push_back({id,item,quantity,weapon});
        refreshMount(index);
        syncLiquidContainer(index);
        refreshAbsorbentShapes(index);
    } catch (...) {
        if (entries_.size()>index) entries_.pop_back();
        mounts_.erase(id); liquidOpenings_.erase(id); canopies_.erase(id); bodies_.remove(index); throw;
    }
}
void GroundItems::spawnSaved(const GroundItemPose& pose) {
    const auto& entry = pose.entry;
    auto center = pose.body.center;
    if (!pose.panels.empty()) center -= pose.body.rotation*Canopy::panelOffset(Canopy::rootPanel);
    spawn(entry.id,entry.item,entry.quantity,entry.weapon,center,{},pose.body.rotation,{});
    if (!pose.panels.empty()) canopies_.at(entry.id)->synchronize(pose.panels);
}
std::uint64_t GroundItems::addDropped(const Item& item, int quantity, std::optional<WeaponItem> weapon,
    glm::vec3 center, const CollisionWorld& collision, const VehicleSeatRef* seat) {
    const auto* cars=collision.vehicles();
    if (seat && cars) {
        auto size=boxSize(item,weapon);
        if (item.hasTag("canopy")) {
            const float span=Canopy::side*Canopy::panelSize;
            size={span,Canopy::thickness,span};
        } else if (!item.inventory().model.parts.empty()) {
            const auto bounds=itemModelBounds(itemStackModel(item,quantity));
            size=bounds.maximum-bounds.minimum;
        }
        if (const auto drop=cars->cabinDrop(seat->car,seat->seat,size))
            return place(item,quantity,weapon,drop->center,cars->pointVelocity(seat->car,drop->center),drop->rotation);
    }
    return place(item,quantity,weapon,center);
}
bool GroundItems::drop(PlayerInventory& inventory, InventoryDrag& drag, Weapons& weapons,
    glm::vec3 feet, glm::vec3 forward, const CollisionWorld& collision, const VehicleSeatRef* seat) {
    if (!drag.canRelease() || weapons.reloading()) return false;
    forward.y = 0;
    const float length = glm::length(forward);
    forward = length > .001f ? forward / length : glm::vec3(0, 0, -1);
    const auto center = feet + glm::vec3(0, .65f, 0) + forward * .55f;
    if (!collision.lineOfSight(feet + glm::vec3(0, .65f, 0), center + forward * .3f)) return false;
    const auto& item = inventory.items().at(drag.held()->item);
    if (itemMassKg(item,inventory.quantity(item.id()))<=0) return false;
    const auto weapon = weapons.carriedWeapon(item.id());
    if (weapon.has_value() != (item.inventory().type == "weapon")) return false;
    const auto itemId = item.id();
    const auto groundId = addDropped(withoutWallMount(item),inventory.quantity(item.id()),weapon,center,collision,seat);
    if (weapons.craftedItem() && weapons.craftedItem()->id()==item.id()) weapons.clearCrafted();
    if (weapon) weapons.discardItem(itemId);
    drag.release();
    inventory.rememberGroundShortcut(itemId, groundId);
    weapons.syncAmmo(inventory);
    return true;
}
bool GroundItems::inReach(std::size_t index, glm::vec3 feet) const {
    const auto canopy = canopies_.find(entries_[index].id);
    // Test distance to the oriented collider, including vertical separation.
    const auto withinReach = [&](const BoxPose& pose) {
        const auto local = glm::inverse(pose.rotation)*(feet-pose.center);
        return glm::length(local-glm::clamp(local,-pose.halfExtents,pose.halfExtents))<=reach;
    };
    if (canopy==canopies_.end()) return withinReach(bodies_.pose(index));
    for (const auto& pose : canopy->second->poses()) if (withinReach(pose)) return true;
    return false;
}
bool GroundItems::grabbed(std::size_t index) const {
    const auto found=canopies_.find(entries_[index].id);
    return found==canopies_.end() ? bodies_.prop(index).grabbed() : found->second->grabbed();
}
std::vector<GroundItem> GroundItems::nearby(glm::vec3 feet) const {
    std::vector<GroundItem> result;
    for (std::size_t i = 0; i < entries_.size(); ++i) if (inReach(i, feet)) result.push_back(entries_[i]);
    return result;
}
bool GroundItems::take(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
    const ItemPlacement& destination, glm::vec3 reachOrigin) {
    return takeImpl(id, inventory, weapons, destination, reachOrigin, false);
}
bool GroundItems::takeImpl(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
    const ItemPlacement& destination, glm::vec3 reachOrigin, bool gripped, bool reserved) {
    if (pending(id) || (reserved_.count(id) && !reserved)) return false;
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.id == id; });
    if (found == entries_.end() || inventory.owns(found->item.id()) || inventory.held() || weapons.reloading()) return false;
    const auto index = std::size_t(found - entries_.begin());
    if (found->item.hasTag("furniture") && itemMassKg(found->item, found->quantity) > ObjectInteraction::maximumLiftMass)
        return false;
    if (grabbed(index) && !gripped) return false;
    if (!inReach(index, reachOrigin)) return false;
    auto candidateInventory = inventory;
    auto candidateWeapons = weapons;
    for (const auto& [targetId, placement] : inventory.placements()) {
        if (placement.storage != destination.storage || placement.x != destination.x || placement.y != destination.y) continue;
        if (!canMergePickup(inventory, found->item, found->quantity, targetId)) continue;
        if (!candidateInventory.setQuantity(targetId, inventory.quantity(targetId) + found->quantity)) return false;
        // Ammunition stacks merge by ammo type. Preserve instance tags (e.g.
        // supply pickup credit) before the incoming stack loses its identity.
        if (found->item.hasRuntimeTagState() && found->item.inventory().type=="ammo") {
            auto merged=*inventory.find(targetId);
            try {
                for (const auto& tag:found->item.tags())
                    if (!merged.hasTag(tag)) merged=merged.withTag(tag);
            } catch (const std::invalid_argument&) { return false; } // Combined tag limit.
            if (!candidateInventory.setItemTags(merged)) return false;
        }
        inventory = std::move(candidateInventory);
        weapons.syncAmmo(inventory);
        remove(index);
        return true;
    }
    auto detached = *found;
    detached.item = withoutWallMount(found->item);
    if (!insertGroundItem(detached, candidateInventory, candidateWeapons, destination)) return false;
    inventory = std::move(candidateInventory);
    weapons = std::move(candidateWeapons);
    remove(index);
    return true;
}
void GroundItems::remove(std::size_t index) {
    mounts_.erase(entries_[index].id);
    reserved_.erase(entries_[index].id);
    liquidOpenings_.erase(entries_[index].id);
    canopies_.erase(entries_[index].id);
    bodies_.remove(index);
    absorbentItems_.erase(index);
    if (index + 1 < entries_.size()) {
        entries_[index] = std::move(entries_.back());
        if (auto last = absorbentItems_.extract(entries_.size()-1)) {
            last.value() = index;
            absorbentItems_.insert(std::move(last));
        }
    }
    entries_.pop_back();
}
void GroundItems::reserve(std::uint64_t id, bool reserved) {
    if (reserved) reserved_.insert(id); else reserved_.erase(id);
}
std::optional<GroundItemBody> GroundItems::rootBody(std::uint64_t id) const {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].id == id) return GroundItemBody{entries_[i].item, bodies_.pose(i)};
    return std::nullopt;
}
std::optional<PhysicsProp> GroundItems::prop(std::uint64_t id) const {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].id == id) return bodies_.prop(i);
    return std::nullopt;
}
std::optional<std::uint64_t> GroundItems::idOf(const PhysicsProp& prop) const {
    const auto index = bodies_.indexOf(prop);
    if (index) return entries_[*index].id;
    for (const auto& [id,canopy] : canopies_) if (canopy->owns(prop)) return id;
    return {};
}
const GroundItem* GroundItems::find(const PhysicsProp& prop) const {
    const auto id=idOf(prop);
    if (!id) return nullptr;
    for (const auto& entry:entries_) if (entry.id==*id) return &entry;
    return nullptr;
}
void GroundItems::setNailPreviewSphere(const PhysicsProp& prop,bool enabled) {
    const auto index=bodies_.indexOf(prop);
    if (!index || !entries_[*index].item.hasTag("nail") || entries_[*index].item.inventory().model.parts.empty()) return;
    const auto& item=entries_[*index].item;
    if (previewSphere(item,bodies_.pose(*index).halfExtents)==enabled) return;
    bodies_.replaceColliders(*index,modelColliders(item,entries_[*index].quantity,enabled));
    refreshAbsorbentShapes(*index);
}
NailPlacement& GroundItems::nails() {
    if (!nails_) nails_=std::make_unique<NailPlacement>(*this,bodies_.physicsWorld());
    return *nails_;
}
BindingPlacement& GroundItems::bindings() {
    if (!bindings_) bindings_=std::make_unique<BindingPlacement>(*this,bodies_.physicsWorld());
    return *bindings_;
}
GripPlacement& GroundItems::grips(BoxLayer* boxes,const std::filesystem::path& directory) {
    if (!grips_) grips_=std::make_unique<GripPlacement>(*this,bodies_.physicsWorld(),directory);
    grips_->setBoxes(boxes); return *grips_;
}
const std::vector<GripPreviewPose>& GroundItems::gripPreviews() const {
    static const std::vector<GripPreviewPose> empty;
    if (gripPreviewsOverride_) return *gripPreviewsOverride_;
    return grips_ ? grips_->previews() : empty;
}
void GroundItems::setGripPreviews(std::vector<GripPreviewPose> poses) {
    if (poses.size()>32) throw std::invalid_argument("Too many grip previews");
    for (const auto& pose:poses) if (!std::isfinite(pose.position.x) || !std::isfinite(pose.position.y) ||
        !std::isfinite(pose.position.z) || !std::isfinite(glm::length(pose.rotation)) || std::abs(glm::length(pose.rotation)-1)>.001f)
        throw std::invalid_argument("Invalid grip preview");
    gripPreviewsOverride_=std::move(poses);
}
const std::vector<glm::vec3>& GroundItems::bindingLines() const {
    static const std::vector<glm::vec3> empty;
    if (bindingLinesOverride_) return *bindingLinesOverride_;
    return bindings_ ? bindings_->lines() : empty;
}
void GroundItems::setBindingLines(std::vector<glm::vec3> lines) {
    if (lines.size()%2 || lines.size()>2048 || std::any_of(lines.begin(),lines.end(),[](glm::vec3 point) {
        return !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z);
    })) throw std::invalid_argument("Invalid binding intersection lines");
    bindingLinesOverride_=std::move(lines);
}
bool GroundItems::erase(std::uint64_t id) {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].id == id) { remove(i); return true; }
    return false;
}
bool GroundItems::discard(Weapons& weapons, PlayerInventory& inventory, const Camera& camera,
    const CollisionWorld& collision, glm::vec3 velocity) {
    const auto* tool = spraySlot(weapons.slot()) ? inventory.find(weapons.equipped().itemId) :
        weapons.slot()==craftedSlot ? weapons.craftedItem() : nullptr;
    if (tool && !inventory.held()) {
        const auto item=*tool;
        const auto center=camera.position()+camera.direction()*.75f;
        if (!collision.lineOfSight(camera.position(),center)) return false;
        InventoryDrag drag(inventory);
        if (inventory.owns(item.id()) && !drag.pickUp(item.id())) return false;
        const auto groundId = place(withoutWallMount(item),0,{},center,velocity+camera.direction()*4.f,glm::normalize(glm::quat_cast(glm::mat3(glm::inverse(camera.view())))));
        if (drag.held()) drag.release();
        inventory.rememberGroundShortcut(item.id(), groundId);
        if (spraySlot(weapons.slot())) weapons.syncAmmo(inventory);
        else weapons.clearCrafted();
        return true;
    }
    if (weapons.slot() >= weaponIds.size() || weapons.reloading() || inventory.held()) return false;
    const auto slot = weapons.slot();
    const auto* item = inventory.find(weapons.equipped().itemId);
    const auto center = camera.position() + camera.direction() * .75f;
    if (!item || !collision.lineOfSight(camera.position(), center + camera.direction() * glm::length(sizes_[slot]) * .5f)) return false;
    InventoryDrag drag(inventory);
    if (!drag.pickUp(item->id())) return false;
    const auto& weapon = weapons.state(slot);
    const auto itemId = item->id();
    const auto groundId = place(withoutWallMount(*item), 0, WeaponItem{slot, weapon.loaded, weapon.readyAt}, center, velocity + camera.direction() * 12.5f + glm::vec3(0,2,0),
        glm::normalize(glm::quat_cast(glm::mat3(glm::inverse(camera.view())))), {0,14,0});
    weapons.discard(slot);
    drag.release();
    weapons.syncAmmo(inventory);
    inventory.rememberGroundShortcut(itemId, groundId);
    return true;
}
bool GroundItems::pickUp(Weapons& weapons, PlayerInventory& inventory, const Camera& camera, const CollisionWorld& collision) {
    const auto hit = raycastPhysicsProp(bodies_.physicsWorld(),camera.position(),camera.direction(),reach);
    if (!hit || hit->prop.grabbed() || !collision.lineOfSight(camera.position(), hit->point)) return false;
    if (const auto* item=find(hit->prop); item && !item->item.grips().empty())
        return equipCrafted(weapons,inventory,camera,collision,hit->prop);
    return storeProp(hit->prop,inventory,weapons,false);
}
bool GroundItems::store(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
    glm::vec3 reachOrigin, bool gripped, bool reserved) {
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.id == id; });
    if (found == entries_.end()) return false;
    const auto destination = pickupPlacement(inventory, found->item, found->quantity);
    return destination && takeImpl(id, inventory, weapons, *destination, reachOrigin, gripped, reserved);
}
bool GroundItems::equip(Weapons& weapons, PlayerInventory& inventory, const Camera& camera,
    const CollisionWorld& collision, glm::vec3 velocity, std::optional<PhysicsProp> held) {
    auto prop=held;
    if (!prop) {
        const auto hit=raycastPhysicsProp(bodies_.physicsWorld(),camera.position(),camera.direction(),reach);
        if (!hit || !collision.lineOfSight(camera.position(),hit->point)) return false;
        prop=hit->prop;
    }
    if (!prop->valid() || glm::distance(prop->center(),camera.position())>5 || (!held && prop->grabbed())) return false;
    const auto* entry=find(*prop);
    if (entry && entry->item.sprayColor()!=noSprayColor) {
        const auto id=entry->item.id();
        if (weapons.reloading() || !storeProp(*prop,inventory,weapons,held.has_value())) return false;
        return weapons.equipSpray(*inventory.find(id));
    }
    if (entry && entry->weapon) return equipImpl(weapons,inventory,camera,collision,velocity,held,false);
    if (entry && !entry->item.grips().empty()) return equipCrafted(weapons,inventory,camera,collision,held);
    return storeProp(*prop,inventory,weapons,held.has_value());
}
bool GroundItems::equipCrafted(Weapons& weapons,PlayerInventory& inventory,const Camera& camera,
    const CollisionWorld& collision,std::optional<PhysicsProp> held,bool reserved) {
    if (inventory.held() || weapons.reloading()) return false;
    auto prop=held;
    if (!prop) {
        const auto hit=raycastPhysicsProp(bodies_.physicsWorld(),camera.position(),camera.direction(),reach);
        if (!hit || !collision.lineOfSight(camera.position(),hit->point)) return false;
        prop=hit->prop;
    }
    const auto id=idOf(*prop); if (!id || pending(*id) || (reserved_.count(*id) && !reserved)) return false;
    const auto* source=find(*prop);
    if (!source || source->item.grips().empty() || glm::distance(prop->center(),camera.position())>5 || (!held && prop->grabbed())) return false;
    const auto item=withoutWallMount(source->item);
    if (inventory.owns(item.id())) return false;
    const auto old=weapons.craftedItem() ? std::optional<Item>(*weapons.craftedItem()) : std::nullopt;
    auto candidate=weapons;
    if (!candidate.equipCrafted(item)) return false;
    // Prefer inventory ownership, but full storage must still allow the
    // equipped hand slot to own this complete immutable custom definition.
    if (!store(*id,inventory,candidate,prop->center(),held.has_value(),reserved)) {
        if (!erase(*id)) return false;
        inventory.assignPickupShortcut(item);
    }
    if (old && old->id()!=item.id() && !inventory.owns(old->id())) {
        const auto dropped = place(withoutWallMount(*old),0,{},camera.position()+camera.direction()*.8f);
        inventory.rememberGroundShortcut(old->id(), dropped);
    }
    weapons=std::move(candidate);
    return true;
}
bool GroundItems::equipImpl(Weapons& weapons, PlayerInventory& inventory, const Camera& camera,
    const CollisionWorld& collision, glm::vec3 velocity, std::optional<PhysicsProp> held, bool reserved) {
    if (inventory.held() || weapons.reloading()) return false;
    std::size_t index;
    if (held) {
        const auto found = bodies_.indexOf(*held);
        if (!found || glm::distance(held->center(), camera.position()) > 5) return false;
        index = *found;
    } else {
        const auto hit = bodies_.raycast(camera.position(), camera.direction(), reach);
        if (!hit || !collision.lineOfSight(camera.position(), hit->point)) return false;
        index = hit->box;
        if (!inReach(index, camera.position() - glm::vec3(0,1.65f,0))) return false;
    }
    const auto entry = entries_[index];
    if (!entry.weapon || inventory.owns(entry.item.id()) || pending(entry.id) || (reserved_.count(entry.id) && !reserved) ||
        (bodies_.prop(index).grabbed() && !held)) return false;
    auto candidateInventory = inventory;
    auto candidateWeapons = weapons;
    std::optional<GroundItem> dropped;
    const auto center = camera.position() + camera.direction() * .75f;
    if (weapons.slot() < weaponIds.size()) {
        const auto slot = weapons.slot();
        const auto* item = inventory.find(weapons.equipped().itemId);
        if (!item || !collision.lineOfSight(camera.position(), center + camera.direction() * glm::length(sizes_[slot]) * .5f)) return false;
        const auto state = weapons.state(slot);
        dropped = GroundItem{0, *item, inventory.quantity(item->id()), WeaponItem{slot,state.loaded,state.readyAt}};
        InventoryDrag outgoing(candidateInventory);
        if (!outgoing.pickUp(item->id()) || !outgoing.release() || !candidateWeapons.discard(slot)) return false;
    }
    const auto destination = pickupPlacement(candidateInventory, entry.item, entry.quantity);
    if (!destination || !insertGroundItem(entry, candidateInventory, candidateWeapons, *destination) ||
        !candidateWeapons.equip(entry.weapon->slot, entry.item.id())) return false;
    if (dropped) {
        const auto id = place(dropped->item, dropped->quantity, dropped->weapon, center, velocity,
            glm::normalize(glm::quat_cast(glm::mat3(glm::inverse(camera.view())))));
        candidateInventory.rememberGroundShortcut(dropped->item.id(), id);
    }
    inventory = std::move(candidateInventory);
    weapons = std::move(candidateWeapons);
    remove(index);
    return true;
}
void GroundItems::removeBelow(float cutoffY) {
    for (std::size_t i = 0; i < entries_.size();)
        if (bodies_.belowHeight(i, cutoffY)) remove(i); else ++i;
}
void GroundItems::prepare(PhysicsScene& scene, DoorLayer* doors) {
    if (!replica_) wetCloth(scene.water());
    scene.prepare(bodies_);
    liquidEffects_->prepare(scene);
    bodies_.dampOnGroundContact(12, 14);
    for (auto& [id,canopy] : canopies_) { (void)id; canopy->prepare(scene); }
    if (doors) for (std::size_t i=0; i<entries_.size(); ++i) doors->activateNear(bodies_.pose(i).center,8);
}
GroundItemPose GroundItems::pose(std::size_t index) const {
    const auto canopy=canopies_.find(entries_[index].id);
    return {entries_[index],bodies_.pose(index),canopy==canopies_.end() ? std::vector<BoxPose>{} : canopy->second->poses()};
}
std::vector<GroundItemPose> GroundItems::poses() const {
    std::vector<GroundItemPose> result;
    result.reserve(entries_.size());
    for (std::size_t i=0; i<entries_.size(); ++i) result.push_back(pose(i));
    return result;
}
void GroundItems::synchronize(const std::vector<GroundItemPose>& poses) {
    std::map<std::uint64_t,const GroundItemPose*> incoming;
    for (const auto& pose : poses) {
        if (itemMassKg(pose.entry.item,pose.entry.quantity)<=0)
            throw std::invalid_argument("Cannot replicate an empty item stack");
        incoming.emplace(pose.entry.id,&pose);
    }
    for (std::size_t i=0; i<entries_.size();)
        if (!incoming.count(entries_[i].id)) remove(i); else ++i;
    std::map<std::uint64_t,std::size_t> slots;
    for (std::size_t i=0; i<entries_.size(); ++i) slots.emplace(entries_[i].id,i);
    for (const auto& pose : poses) {
        const auto found=slots.find(pose.entry.id);
        const auto index=found==slots.end() ? entries_.size() : found->second;
        const bool articulated=pose.entry.item.hasTag("canopy");
        if (found==slots.end()) {
            auto motion=articulated ? Canopy::motion(bodies_.physicsWorld(),true) : BoxSpawnMotion{};
            motion.rotation=pose.body.rotation;
            if (!articulated) motion.mass=itemMassKg(pose.entry.item,pose.entry.quantity);
            motion.acoustics=pose.entry.item.inventory().acoustics.empty() ? "crate" : pose.entry.item.inventory().acoustics;
            const bool modeled=!pose.entry.item.inventory().model.parts.empty() && !articulated;
            if (modeled) bodies_.addCompound(pose.body.center,modelColliders(pose.entry.item,pose.entry.quantity,
                previewSphere(pose.entry.item,pose.body.halfExtents)),motion);
            else bodies_.add(pose.body.center,pose.body.halfExtents*2.f,motion);
            if (articulated)
                canopies_.emplace(pose.entry.id,std::make_unique<Canopy>(bodies_.prop(index),true));
            entries_.push_back(pose.entry);
        } else if (articulated) {
            // The root is one panel. The folded inventory model and total
            // mass never describe its deployed collider.
            entries_[index]=pose.entry;
        } else {
            const auto& previousModel=entries_[index].item.inventory().model;
            const auto& model=pose.entry.item.inventory().model;
            const float mass=itemMassKg(pose.entry.item,pose.entry.quantity);
            const bool changedModel=itemModelGeometryKey(previousModel)!=itemModelGeometryKey(model);
            const bool changedMass=bodies_.mass(index)!=mass || (!model.parts.empty() && (previousModel.parts.empty() ||
                itemPartMasses(previousModel)!=itemPartMasses(model)));
            if (!model.parts.empty() && (changedModel || changedMass ||
                (pose.entry.item.hasTag("nail") && previewSphere(pose.entry.item,bodies_.pose(index).halfExtents)!=
                    previewSphere(pose.entry.item,pose.body.halfExtents))))
                bodies_.replaceColliders(index,modelColliders(pose.entry.item,pose.entry.quantity,previewSphere(pose.entry.item,pose.body.halfExtents)),mass);
            else if (model.parts.empty() && changedMass)
                bodies_.replaceColliders(index,bodies_.colliders(index),mass);
            entries_[index]=pose.entry;
        }
        bodies_.setPose(index,pose.body.center,pose.body.rotation);
        refreshMount(index);
        syncLiquidContainer(index);
        refreshAbsorbentShapes(index);
        if (const auto canopy=canopies_.find(pose.entry.id); canopy!=canopies_.end()) canopy->second->synchronize(pose.panels);
        nextId_=std::max(nextId_,pose.entry.id+1);
    }
}
}
