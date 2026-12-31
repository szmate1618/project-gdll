#pragma once
#include "character_profile.hpp"
#include <optional>
#include <vector>

namespace multiplayer {
struct CharacterRecord {
    std::string id, name, face;
    CharacterCanvas::Color base{}, ink{};
    std::filesystem::path path;
};
// Read identity and appearance location together, without scanning other profiles.
struct CharacterSelection {
    std::string libraryId, activeId;
    std::optional<std::filesystem::path> profile;
};
CharacterSelection characterSelection(const std::filesystem::path& baseProfile, bool createIfMissing = false);

// characters/current/*.json, characters/retired/*.json and library.json
// live under the base profile's parent directory.
class CharacterLibrary {
public:
    explicit CharacterLibrary(const std::filesystem::path& baseProfile);
    const std::vector<CharacterRecord>& characters() const { return characters_; }
    const std::string& activeId() const { return active_; }
    const std::string& libraryId() const { return libraryId_; }
    const std::string& warning() const { return warning_; }
    const CharacterRecord& get(const std::string& id) const;
    CharacterRecord save(const std::string& id, const std::string& name, const CharacterCanvas& canvas,
                         const std::string& face, const viewer::CharacterOutfit& outfit = viewer::defaultCharacterOutfit());
    void use(const std::string& id);
    void retire(const std::string& id);
    static std::string checkedName(const std::string& name);
private:
    void scan();
    void selectActive(const std::string& id);
    std::filesystem::path root_;
    std::vector<CharacterRecord> characters_;
    std::string active_, warning_, libraryId_;
};
} // namespace multiplayer
