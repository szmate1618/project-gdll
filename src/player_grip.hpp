#pragma once

#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <optional>

namespace viewer {
class PlayerInteraction;
class BoxLayer;
class GroundItems;
class Camera;
class Item;
struct ItemGrip;

// A replicated rigid body carries its contact in local metres. Other props
// supply a world point without exposing process-local physics handles.
struct PlayerGrip {
    // Door, sash and vehicle panel contacts use world metres too, but have
    // distinct mouse controls from loose props without a replicated body.
    enum class Space : std::uint8_t { World = 1, Box, GroundItem, WorldPanel };
    Space space = Space::World;
    std::uint64_t id = 0;
    glm::vec3 point{0};
    bool worldSpace() const { return space == Space::World || space == Space::WorldPanel; }
};

struct PalmContact {
    glm::vec3 palm;
    std::optional<glm::quat> orientation; // +X across the palm, +Y towards the fingers, +Z into the surface.
    // Nonzero half-widths along Z and Y wrap the fingers around a shaft along X.
    glm::vec2 radii{0};
};
struct HandContacts {
    std::optional<PalmContact> left, right;
};

// Model space. Use the same handle centre and thickness while dragging and equipping.
PalmContact fittedItemGrip(const Item& item, const ItemGrip& grip);

// Store the picked point in the moving object's frame, then resolve against
// the pose displayed this frame. Shoulder centre and lateral axis are world-space.
std::optional<PlayerGrip> playerGrip(const PlayerInteraction& interaction, const BoxLayer& boxes,
                                     const GroundItems& items);
HandContacts propContacts(const PlayerGrip& grip, const BoxLayer* boxes, const GroundItems* items,
                          glm::vec3 shoulders, glm::vec3 right);
HandContacts handlingContacts(const std::optional<PlayerGrip>& grip, const Camera& camera,
                              const BoxLayer& boxes, const GroundItems& items);
} // namespace viewer
