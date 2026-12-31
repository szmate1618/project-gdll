#pragma once
#include "character_appearance_data.hpp"
#include "character_outfit.hpp"
#include <optional>
#include <filesystem>
#include <string>

namespace multiplayer {
CharacterAppearance defaultCharacterAppearance();
// Same CPU compositor and face assets as the editor; no display/GL required.
CharacterAppearance loadSavedCharacterAppearance(const std::filesystem::path& root, const std::optional<std::filesystem::path>& active,
    std::string* name = nullptr, std::optional<viewer::CharacterOutfit>* outfit = nullptr);
} // namespace multiplayer
