#pragma once

#include "box_layer.hpp"
#include "ground_item_state.hpp"
#include "inventory/inventory_drag.hpp"
#include "inventory/item_instances.hpp"
#include "weapons.hpp"
#include "grip_preview.hpp"
#include "prop_item_geometry.hpp"
#include "liquid_effects.hpp"
#include <functional>
#include <cstdint>
#include <set>
#include <map>

namespace viewer {
class Camera;
class DoorLayer;
class FloorplanLayer;
class CollisionWorld;
struct VehicleSeatRef;
class WaterWorld;
class PhysicsScene;
class Canopy;
class NailPlacement;
class BindingPlacement;
class GripPlacement;
class PhysicsMount;
struct GroundItem {
    std::uint64_t id;
    Item item;
    int quantity;
    std::optional<WeaponItem> weapon;
    std::string sourceStack{}; // Local return target for a split crafting supply.
};
struct GroundItemPose {
    GroundItem entry;
    BoxPose body;
    std::vector<BoxPose> panels{}; // Canopy only; 36 row-major articulated poses.
};
// A single displayed root and its borrowed item, valid until the next mutation.
struct GroundItemBody {
    const Item& item;
    BoxPose pose;
};
struct GroundWeaponShortcut {
    GroundItem entry;
    ItemPlacement destination;
};
// Shared world ownership of items and acquisition of borrowed liftable props.
// Grid coordinates are presentation only; ground-query reach uses world metres.
class GroundItems {
public:
    static constexpr float reach = 2;
    explicit GroundItems(std::shared_ptr<PhysicsWorld> world, bool replica = false);
    ~GroundItems();
    bool pending(std::uint64_t id) const { return replica_ && id >= (std::uint64_t(1) << 63); }
    void setModels(const std::array<Model, weaponIds.size()>& models);
    // Native authored footprints calibrate inferred world props once per loadout.
    void calibrateStorage(const PlayerInventory& inventory);
    using PropCapture = std::function<std::optional<PropItemGeometry>(const PhysicsProp&)>;
    using PropRemoval = std::function<bool(const PhysicsProp&)>;
    // Sources are borrowed for acquisition; capture is read-only, removal runs
    // only after a complete candidate inventory transaction has succeeded.
    void registerPropSource(const void* owner,PropCapture capture,PropRemoval remove);
    void setWorldBoxes(BoxLayer& boxes);
    ItemInstances& instances() { return instances_; }
    // add creates a new physical copy. place transfers an already issued item
    // into the world. Both return the new body ID used for physics and reach.
    std::uint64_t add(const Item& definition, int quantity, std::optional<WeaponItem> weapon,
        glm::vec3 center, glm::vec3 velocity = {}, glm::quat rotation = {1,0,0,0}, glm::vec3 angularVelocity = {});
    std::uint64_t place(const Item& item, int quantity, std::optional<WeaponItem> weapon,
        glm::vec3 center, glm::vec3 velocity = {}, glm::quat rotation = {1,0,0,0}, glm::vec3 angularVelocity = {});
    // Both inventory transfers and death drops use the occupied cabin when
    // available. The walking controller's feet can be below the vehicle floor.
    std::uint64_t addDropped(const Item& item, int quantity, std::optional<WeaponItem> weapon,
        glm::vec3 center, const CollisionWorld& collision, const VehicleSeatRef* seat);
    bool drop(PlayerInventory& inventory, InventoryDrag& drag, Weapons& weapons,
        glm::vec3 feet, glm::vec3 forward, const CollisionWorld& collision, const VehicleSeatRef* seat = nullptr);
    // For hand-to-storage transfers, the caller may use a validated grip as
    // the reach origin, since a held item can be lifted beyond ground reach.
    bool take(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
        const ItemPlacement& destination, glm::vec3 reachOrigin);
    std::vector<GroundItem> nearby(glm::vec3 feet) const;
    std::vector<GroundItemPose> poses() const;
    bool discard(Weapons& weapons, PlayerInventory& inventory, const Camera& camera,
        const CollisionWorld& collision, glm::vec3 velocity);
    // G stores ordinary items; a saved grip also enables custom melee equipment.
    bool pickUp(Weapons& weapons, PlayerInventory& inventory, const Camera& camera, const CollisionWorld& collision);
    // H equips weapons/gripped items and stores other liftable objects. A rejected
    // weapon swap leaves both ownership and the grip untouched.
    bool equip(Weapons& weapons, PlayerInventory& inventory, const Camera& camera,
        const CollisionWorld& collision, glm::vec3 velocity, std::optional<PhysicsProp> held = {});
    bool equipCrafted(Weapons&,PlayerInventory&,const Camera&,const CollisionWorld&,
        std::optional<PhysicsProp> held={},bool reserved=false);
    // Bound native weapon or gripped item. Normal interaction reach/visibility, no aim requirement.
    std::optional<GroundWeaponShortcut> shortcutWeapon(std::size_t slot, const PlayerInventory& inventory,
        const Camera& camera, const CollisionWorld& collision, const std::string& item = {}) const;
    bool takeShortcutWeapon(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
        const ItemPlacement& destination, const Camera& camera, const CollisionWorld& collision);
    void removeBelow(float cutoffY);
    void prepare(PhysicsScene& scene, DoorLayer* doors = nullptr);
    // Replace a replica's complete visible set. Never advances replica physics.
    void synchronize(const std::vector<GroundItemPose>& poses);
    // Authoritative contents. Only resident entries have body indices, appear
    // in poses() or count towards count(). Checkpoints also include dormant IDs.
    void clear();
    void restore(const PlayerInventory& catalog, const FloorplanLayer& floors,
                 const std::vector<GroundItemState>& saved);
    void appendDormant(std::vector<GroundItemState>& saved) const;
    std::size_t totalCount() const;
    const auto& centers() const { return centers_; }
    // Borrowed by CollisionWorld for walking, support and sight queries.
    BoxLayer& collisionBodies() { return bodies_; }
    // For owners that retain every body instead of streaming dormant records.
    void appendPhysicsSupportPositions(std::vector<glm::vec3>& positions) const;
    std::size_t count() const { return entries_.size(); }
    std::optional<GroundItemBody> rootBody(std::uint64_t id) const;
    std::optional<PhysicsProp> prop(std::uint64_t id) const;
    std::optional<std::uint64_t> idOf(const PhysicsProp& prop) const;
    const GroundItem* find(const PhysicsProp& prop) const;
    void setNailPreviewSphere(const PhysicsProp& prop, bool enabled);
    NailPlacement& nails(); // Lazy authoritative placement controller; owned before its bodies.
    BindingPlacement& bindings();
    const std::vector<glm::vec3>& bindingLines() const;
    void setBindingLines(std::vector<glm::vec3> lines); // Accepted replica snapshot or preview fixture.
    // An explicit directory selects durable definition storage on first use.
    GripPlacement& grips(BoxLayer* editingBoxes=nullptr,const std::filesystem::path& saveDirectory={});
    const std::vector<GripPreviewPose>& gripPreviews() const;
    void setGripPreviews(std::vector<GripPreviewPose>);
    bool erase(std::uint64_t id); // Invalidates any grip on this body.
    void reserve(std::uint64_t id, bool reserved);
    bool setLiquidFill(std::uint64_t id, float litres);
    std::vector<LiquidDropPose> liquidDrops() const;
    std::vector<LiquidStain> liquidStains() const;
    void setLiquidEffects(std::vector<LiquidDropPose> drops, std::vector<LiquidStain> stains);
    void addStartingLiquids(const PlayerInventory& catalog, const CollisionWorld& collision, glm::vec3 feet,
        glm::vec3 forward = {0,0,-1});
private:
    friend class HandInventory;
    friend class GripPlacement;
    friend class InteriorObjects;
    std::uint64_t splitOne(const Item& stack, glm::vec3 center);
    void spawn(std::uint64_t id, const Item& item, int quantity, std::optional<WeaponItem> weapon,
               glm::vec3 center, glm::vec3 velocity, glm::quat rotation, glm::vec3 angularVelocity);
    void spawnSaved(const GroundItemPose& pose);
    bool canUnload(std::size_t index) const;
    GroundItemPose pose(std::size_t index) const;
    glm::vec3 boxSize(const Item& item, std::optional<WeaponItem> weapon) const;
    bool storeProp(const PhysicsProp&,PlayerInventory&,Weapons&,bool gripped);
    bool store(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
        glm::vec3 reachOrigin, bool gripped, bool reserved = false);
    bool takeImpl(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
        const ItemPlacement& destination, glm::vec3 reachOrigin, bool gripped, bool reserved = false);
    bool equipImpl(Weapons& weapons, PlayerInventory& inventory, const Camera& camera,
        const CollisionWorld& collision, glm::vec3 velocity, std::optional<PhysicsProp> held, bool reserved);
    bool inReach(std::size_t index, glm::vec3 feet) const;
    bool shortcutReach(std::size_t index, const Camera& camera, const CollisionWorld& collision) const;
    bool grabbed(std::size_t index) const;
    void remove(std::size_t index);
    void prepareLiquids();
    void wetCloth(const WaterWorld& water);
    void syncLiquidContainer(std::size_t index);
    void refreshAbsorbentShapes(std::size_t index);
    static Item withoutWallMount(const Item& item);
    void refreshMount(std::size_t index);
    void releaseMount(b3BodyId body);
    bool absorbLiquid(const PhysicsProp& prop, b3ShapeId shape, std::string_view liquidId);
    BoxLayer bodies_;
    std::vector<GroundItem> entries_;
    std::map<std::string,std::vector<GroundItemState>> dormant_;
    std::set<std::size_t> absorbentItems_; // Body indices with at least one cloth collider.
    std::map<std::uint64_t, std::unique_ptr<PhysicsMount>> mounts_;
    std::map<std::uint64_t,std::unique_ptr<Canopy>> canopies_;
    std::uint64_t nextId_ = 1;
    bool replica_ = false;
    std::set<std::uint64_t> reserved_; // Physical previews still owned by a hand transaction.
    std::array<glm::vec3, weaponIds.size()> centers_{}, sizes_{};
    std::array<std::vector<glm::vec3>,weaponIds.size()> storageModelPoints_;
    struct PropSource { const void* owner; PropCapture capture; PropRemoval remove; };
    std::vector<PropSource> propSources_;
    float storageCellsPerMetre_=6.f/1.3f; // Starter broom scale before a native loadout is available.
    bool storageCalibrated_=false;
    ItemInstances instances_;
    std::unique_ptr<NailPlacement> nails_; // Destroy callbacks before entries/canopies/bodies_.
    std::unique_ptr<BindingPlacement> bindings_;
    std::optional<std::vector<glm::vec3>> bindingLinesOverride_;
    std::unique_ptr<GripPlacement> grips_;
    std::optional<std::vector<GripPreviewPose>> gripPreviewsOverride_;
    struct LiquidOpening {
        b3ShapeId sensor{};
        glm::quat rotation{1,0,0,0};
        float fill = -1;
        bool wet = false;
        glm::vec3 pourPoint{0};
    };
    std::map<std::uint64_t,LiquidOpening> liquidOpenings_;
    std::unique_ptr<LiquidEffects> liquidEffects_;
};
}
