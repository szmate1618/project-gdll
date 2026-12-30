#pragma once

#include "player_grip.hpp"
#include "player_clothing.hpp"
#include <vector>

namespace viewer {
class Item;
struct ChopGeometry;

// Eye space in metres. Axis points from little finger to index finger,
// back runs from the centre of the grip towards the heel of the hand.
struct ViewHand {
    enum class Pose { Wrap, Cup, Round, Relaxed, Flat, Knife };
    glm::vec3 center, axis, back;
    glm::vec2 radii{}; // Cross section across the palm and towards the wrist.
    Pose pose = Pose::Wrap;
    std::optional<glm::vec3> trigger{};
};
struct ViewHands {
    std::optional<ViewHand> left, right;
};

ViewHands weaponHands(std::size_t slot, const glm::mat4& modelToEye, float pumpTravel,
                      const Item* crafted = nullptr, const ChopGeometry* chop = nullptr);
ViewHands handlingHands(const HandContacts& contacts, const glm::mat4& view);

// Convert the firearm grip axes into world-space palms for the skinned rig.
HandContacts firearmContacts(std::size_t slot, const glm::mat4& modelToWorld, float pumpTravel);

struct HandVertex { glm::vec3 position, normal, color; };
// Produce a single stream of eye-local triangles. Does not move the item,
// change the camera or create physical contacts.
void buildHandMesh(std::vector<HandVertex>& vertices, const ViewHands& hands, glm::vec3 tint,
                   const PlayerOutfit& outfit = playerOutfit());
} // namespace viewer
