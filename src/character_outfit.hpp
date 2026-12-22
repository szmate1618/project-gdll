#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace viewer {
enum class ClothingSlot { Head, Face, Upper, Hands, Lower, Feet, Count };
inline constexpr std::size_t clothingSlots = std::size_t(ClothingSlot::Count);
inline constexpr std::array<const char*, clothingSlots> clothingKeys{
    "head", "face", "upper_body", "hands", "lower_body", "feet"};
using Dye = std::array<std::uint8_t, 4>;
constexpr Dye dye(unsigned rgb) {
    return {std::uint8_t(rgb >> 16), std::uint8_t(rgb >> 8), std::uint8_t(rgb), 255};
}

struct ClothingStyle {
    std::string_view id;
    ClothingSlot slot;
    std::string_view pattern;
    int print;
    const char* name;
    const char* type;
    std::array<std::string_view, 3> parts;
    std::array<Dye, 3> defaults;
    int sleeveDye = 0; // Channel for first-person grip geometry.
    std::string_view pads{}; // Optional fitted layer sharing the third dye.
    int channels() const { return parts[1].empty() ? 1 : parts[2].empty() ? 2 : 3; }
};

// Embed the same definitions in development builds and packaged clients.
// Saved characters refer to stable IDs, never the order of the rows.
inline constexpr ClothingStyle clothingStyles[] = {
#include "../assets/player/clothing/styles.inc"
};
inline const ClothingStyle* clothingStyle(std::string_view id) {
    for (const auto& style : clothingStyles) if (style.id == id) return &style;
    return nullptr;
}

struct ClothingItem {
    const ClothingStyle* style = nullptr;
    std::array<Dye, 3> colors{};
    ClothingItem() = default;
    explicit ClothingItem(const ClothingStyle& s) : style(&s), colors(s.defaults) {}
    bool operator==(const ClothingItem& b) const { return style == b.style && colors == b.colors; }
};

struct CharacterOutfit {
    std::array<ClothingItem, clothingSlots> slots{};
    ClothingItem& operator[](ClothingSlot slot) { return slots[std::size_t(slot)]; }
    const ClothingItem& operator[](ClothingSlot slot) const { return slots[std::size_t(slot)]; }
    bool operator==(const CharacterOutfit& b) const { return slots == b.slots; }
};
inline CharacterOutfit defaultCharacterOutfit() {
    CharacterOutfit outfit;
    outfit[ClothingSlot::Hands] = ClothingItem(*clothingStyle("work"));
    return outfit;
}
} // namespace viewer
