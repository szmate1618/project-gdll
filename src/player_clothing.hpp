#pragma once

#include "character_outfit.hpp"
#include <glm/glm.hpp>
#include <array>
#include <string_view>
#include <vector>

namespace viewer {
namespace gloves { struct Style; }
namespace wardrobe { struct Hat; }
struct PlayerSkinVertex;

struct Garment {
    // First match wins where layers overlap.
    enum Slot { elbows, knees, head, shirt, bottoms, feet, count };
    std::string_view name;
    Slot slot;
    unsigned bit;
    float clearance; // Metres from the original surface.
    glm::vec3 color;
};

// Immutable patterns are embedded in the binary. An outfit only references them.
struct PlayerOutfit {
    const gloves::Style* glove = nullptr;
    const wardrobe::Hat* hat = nullptr; // May be worn over a balaclava.
    std::array<const Garment*, Garment::count> layers{};
    CharacterOutfit dyes;
    glm::vec3 gloveColor(unsigned material) const;
    glm::vec3 sleeveColor() const;
    glm::vec3 padColor(const Garment& pad) const;
    const Garment* longSleeve() const {
        const auto* shirt = layers[Garment::shirt];
        return shirt && shirt->name == "longsleeve" ? shirt : nullptr;
    }
};
PlayerOutfit fitOutfit(const CharacterOutfit& items);
PlayerOutfit parsePlayerOutfit(std::string_view items);
const PlayerOutfit& playerOutfit();

// Displace shared points and cut panels before separating the arms and hands.
// Preserve the original triangle positions in the stream for the cuff anchors.
bool fitPlayerClothing(std::vector<PlayerSkinVertex>& skin, const PlayerOutfit& outfit);
} // namespace viewer
