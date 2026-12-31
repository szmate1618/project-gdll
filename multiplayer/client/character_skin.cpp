#include "character_skin.hpp"
#include "character_profile.hpp"
#include "character_faces.hpp"
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
namespace {
CharacterAppearance flatten(const CharacterCanvas& canvas) {
    static_assert(CharacterCanvas::resolution == characterTextureResolution && CharacterCanvas::faceCount == characterTextureFaces);
    CharacterAppearance appearance; appearance.rgb.reserve(characterTextureBytes);
    appearance.base=canvas.base();
    appearance.ink=canvas.ink();
    for (const auto& side : canvas.images())
        for (std::size_t i = 0; i < side.rgba.size(); i += 4)
            appearance.rgb.insert(appearance.rgb.end(), side.rgba.begin() + i, side.rgba.begin() + i + 3);
    return appearance;
}
}
CharacterAppearance defaultCharacterAppearance() { return flatten(CharacterCanvas{}); }
CharacterAppearance loadSavedCharacterAppearance(const std::filesystem::path& root, const std::optional<std::filesystem::path>& active,
    std::string* name, std::optional<viewer::CharacterOutfit>* outfit) {
    CharacterCanvas canvas; std::string face;
    const auto faces = loadCharacterFaces(root);
    auto icon = faces.begin();
    viewer::CharacterOutfit saved;
    std::optional<viewer::CharacterOutfit> clothes;
    if (active) {
        if (!loadCharacterProfile(*active, canvas, face, name, &saved))
            throw std::runtime_error("Active character save is missing. Choose another in Characters.");
        clothes = saved;
        icon = std::find_if(faces.begin(), faces.end(), [&](const auto& candidate) { return candidate.id == face; });
        if (icon == faces.end()) throw std::runtime_error("Saved character face is unavailable");
    }
    canvas.applyFace(loadCharacterFaceImage(icon->image));
    if (outfit) *outfit = clothes;
    auto appearance=flatten(canvas);
    appearance.outfit=clothes.value_or(viewer::defaultCharacterOutfit());
    return appearance;
}
} // namespace multiplayer
