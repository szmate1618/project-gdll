#pragma once
#include "character_outfit.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace multiplayer {
constexpr int characterTextureResolution = 256, characterTextureFaces = 6;
constexpr std::size_t characterTextureBytes = characterTextureFaces * characterTextureResolution * characterTextureResolution * 3;
constexpr std::size_t maxCharacterTextureBytes = characterTextureBytes + 1;
constexpr std::size_t maxClothingIdBytes = 64;
constexpr std::size_t maxCharacterAppearanceBytes = maxCharacterTextureBytes + 7 +
    viewer::clothingSlots * (1 + maxClothingIdBytes + 9);
constexpr std::size_t characterAppearanceChunkBytes = 8192;
// Body identities outlive players and occupy a disjoint range on the bulk lane.
constexpr std::uint32_t firstBodyAppearance = 0x80000000u;
constexpr std::size_t maxNearbyBodies = 16;
using AppearanceBytes = std::shared_ptr<const std::vector<std::uint8_t>>;
// Opaque RGB, row-major, top-left image origin. Sides match CharacterCanvas:
// front +Z, back -Z, right +X, left -X, top +Y, bottom -Y.
struct CharacterAppearance {
    std::vector<std::uint8_t> rgb;
    std::optional<viewer::CharacterOutfit> outfit{};
    viewer::Dye base{70,178,190,255}, ink{18,28,36,255};
};
struct CharacterAppearanceChunk {
    std::uint32_t player = 0; // Uploads use zero; only the server assigns an ID.
    std::uint32_t totalBytes = 0, offset = 0;
    std::vector<std::uint8_t> bytes;
    // A previous bulk upload can arrive after selection on the control lane.
    std::uint32_t operatorRevision = 0;
    // Server-only removal: nonzero player, zero total/offset, empty bytes.
};
void validateCharacterAppearanceChunk(const CharacterAppearanceChunk& chunk);
void validateCharacterAppearance(const std::vector<std::uint8_t>& bytes);
std::vector<std::uint8_t> encodeCharacterAppearance(const CharacterAppearance& appearance);
CharacterAppearance decodeCharacterAppearance(const std::vector<std::uint8_t>& encoded);
} // namespace multiplayer
