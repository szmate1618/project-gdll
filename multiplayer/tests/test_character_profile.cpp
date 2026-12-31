#include "client/character_profile.hpp"
#include "client/character_library.hpp"
#include "client/character_skin.hpp"
#include "json.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void profileOverride(const char* value) {
#ifdef _WIN32
    if (_putenv_s("GD_CHARACTER_PROFILE", value ? value : "")) throw std::runtime_error("Cannot set test profile override");
#else
    if (value ? setenv("GD_CHARACTER_PROFILE", value, 1) : unsetenv("GD_CHARACTER_PROFILE"))
        throw std::runtime_error("Cannot set test profile override");
#endif
}
void checkPaths(const std::filesystem::path& scratch, const std::filesystem::path& executable) {
    struct RestoreEnvironment {
        std::filesystem::path workingDirectory = std::filesystem::current_path();
        std::optional<std::string> profile;
        RestoreEnvironment() { if (const char* value = std::getenv("GD_CHARACTER_PROFILE")) profile = value; }
        ~RestoreEnvironment() {
            std::error_code ignored;
            std::filesystem::current_path(workingDirectory, ignored);
            profileOverride(profile ? profile->c_str() : nullptr);
        }
    } restore;
    const auto expected = executable.parent_path() / "userdata/character.json";
    profileOverride(nullptr);
    require(multiplayer::characterProfilePath() == expected, "Default saves must live beside the executable");
    std::filesystem::current_path(scratch);
    require(multiplayer::characterProfilePath() == expected, "Save location must be independent of the working directory");
    profileOverride("");
    require(multiplayer::characterProfilePath() == expected, "An empty override must use the install-local default");
    const auto custom = scratch / std::filesystem::u8path(u8"custom saves/Áron/character.json");
    profileOverride(custom.u8string().c_str());
    require(multiplayer::characterProfilePath() == custom, "The profile override must preserve spaces and Unicode");
    multiplayer::CharacterLibrary library(multiplayer::characterProfilePath());
    const auto record = library.save("", "Portable", multiplayer::CharacterCanvas{}, "clown");
    library.use(record.id);
    require(record.path.parent_path() == custom.parent_path() / "characters/current", "The override must relocate the entire roster");
    library.retire(record.id);
    require(std::filesystem::exists(custom.parent_path() / "characters/retired" / record.path.filename()),
            "Retired characters must stay under the overridden base");
}
void check(const std::filesystem::path& path) {
    using Canvas = multiplayer::CharacterCanvas;
    Canvas original;
    std::string id = "unchanged";
    require(!multiplayer::loadCharacterProfile(path, original, id) && id == "unchanged", "A missing save must preserve the destination");
    original.setBaseColor({10, 20, 30, 255}); original.setBrushColor({210, 220, 230, 255}); original.setFaceColor({140, 150, 160, 255});
    for (auto point : {glm::vec3{0,.9f,.2f}, {0,.9f,-.2f}, {.3f,.9f,0}, {-.3f,.9f,0}, {0,1.8f,0}, {0,0,0}}) original.paint(point);
    multiplayer::saveCharacterProfile(path, original, "clown", "First");
    require(std::filesystem::file_size(path) < 30000, "Sparse painted profiles must remain compact");
    Canvas restored;
    require(multiplayer::loadCharacterProfile(path, restored, id) && id == "clown", "Saved icon must round-trip");
    require(restored.base() == original.base() && restored.brush() == original.brush() && restored.ink() == original.ink(), "All three colors must round-trip");
    for (int face = 0; face < 6; ++face)
        require(restored.images()[face].rgba == original.images()[face].rgba && restored.painting()[face].rgba == original.painting()[face].rgba,
                "All six painting layers must round-trip exactly");
    restored.setBaseColor({80, 70, 60, 255});
    require(restored.painting()[0].rgba == original.painting()[0].rgba, "Loaded strokes must remain independent of the base");
    multiplayer::saveCharacterProfile(path, restored, "smitten", "First");
    Canvas replaced; multiplayer::loadCharacterProfile(path, replaced, id);
    require(id == "smitten" && replaced.base() == restored.base(), "Saving again must replace the previous profile");
    bool rejectedSave = false;
    try { multiplayer::saveCharacterProfile(path, original, "../invalid", "First"); }
    catch (const std::exception&) { rejectedSave = true; }
    multiplayer::loadCharacterProfile(path, replaced, id);
    require(rejectedSave && id == "smitten" && replaced.base() == restored.base(),
            "Failed validation must preserve the last good save");
    // The session must compose the saved colors, icon alpha and painting using
    // the same pixel rules as the editor, without relying on downloaded assets.
    const auto root = path.parent_path();
    std::filesystem::create_directories(root / "gui");
    std::filesystem::create_directories(root / "data/assets/game-icons/character-faces");
    auto catalog = nlohmann::json{{"icons", {{"smitten", {{"name", "Saved face"}}}}}};
    for (int i = 0; i < 19; ++i) catalog["icons"]["other-" + std::to_string(i)] = {{"name", "Unused face"}};
    std::ofstream(root / "gui/character-faces.json") << catalog.dump();
    constexpr unsigned char png[]{137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,1,
        8,6,0,0,0,244,34,127,138,0,0,0,17,73,68,65,84,120,156,99,248,255,255,127,195,255,255,255,25,
        0,32,107,6,123,190,157,75,192,0,0,0,0,73,69,78,68,174,66,96,130};
    {
        std::ofstream image(root / "data/assets/game-icons/character-faces/smitten.png", std::ios::binary);
        image.write(reinterpret_cast<const char*>(png), sizeof(png));
    }
    viewer::ImageData icon; icon.width = 2; icon.height = 1;
    icon.rgba = {255,255,255,128,255,255,255,0}; replaced.applyFace(icon);
    multiplayer::CharacterLibrary collection(path);
    collection.use(collection.save("", "First", replaced, "smitten").id);
    const auto active = [&] { return multiplayer::characterSelection(path).profile; };
    const auto appearance = multiplayer::loadSavedCharacterAppearance(root, active());
    require(appearance.rgb.size() == multiplayer::characterTextureBytes, "Session appearance must contain all six RGB sides");
    std::size_t offset = 0;
    for (const auto& side : replaced.images()) for (std::size_t pixel = 0; pixel < side.rgba.size(); pixel += 4)
        for (int channel = 0; channel < 3; ++channel)
            require(appearance.rgb[offset++] == side.rgba[pixel + channel], "Session upload differs from the saved editor appearance");
    auto other = replaced; other.setBaseColor({9,8,7,255});
    viewer::CharacterOutfit outfit;
    for (const auto* key : {"baseballcap", "balaclava", "summit", "fingerless", "jeans", "socks"}) {
        const auto& style = *viewer::clothingStyle(key);
        auto& item = outfit[style.slot];
        item = viewer::ClothingItem(style);
        for (int i = 0; i < style.channels(); ++i)
            item.colors[i] = viewer::dye(0x0010ff + 0x010000 * i + unsigned(style.slot) * 0x100);
    }
    const auto selected = collection.save("", "Another survivor", other, "smitten", outfit);
    require(multiplayer::loadSavedCharacterAppearance(root, active()).rgb == appearance.rgb,
            "Saving a different character must not change the appearance uploaded for a session");
    collection.use(selected.id);
    std::string sessionName;
    std::optional<viewer::CharacterOutfit> sessionOutfit;
    const auto nextSession = multiplayer::loadSavedCharacterAppearance(root, active(), &sessionName, &sessionOutfit);
    require(sessionOutfit && *sessionOutfit == outfit, "The active session must load all six equipped items and dyes");
    require(nextSession.outfit==sessionOutfit && nextSession.base==other.base() && nextSession.ink==other.ink(),
            "Appearance upload lost the original clothes or face colors");
    auto fallen=nextSession.rgb;
    viewer::ImageData mask;
    mask.width=2; mask.height=1; mask.rgba={255,255,255,0,255,255,255,255};
    multiplayer::CharacterCanvas::replaceFace(fallen,mask,nextSession.base,nextSession.ink);
    for (int c=0;c<3;++c) {
        require(fallen[3*(46*256+100)+c]==other.base()[c] && fallen[3*(46*256+156)+c]==other.ink()[c],
                "Death stamp did not replace the old face with the original colors");
    }
    require(std::equal(fallen.begin()+256*256*3,fallen.end(),nextSession.rgb.begin()+256*256*3),
            "Replacing the face changed other painted surfaces");
    require(sessionName == "Another survivor", "Guard alerts must use the selected roster character's name");
    const auto backCorner = std::size_t(256 * 256 * 3);
    require(nextSession.rgb[backCorner] == 9 && nextSession.rgb[backCorner + 1] == 8 && nextSession.rgb[backCorner + 2] == 7,
            "Sessions must upload the explicitly chosen roster character");
    std::ifstream input(path);
    auto document = nlohmann::json::parse(input);
    const auto valid = document;
    const auto reject = [&] {
        std::ofstream(path) << document.dump();
        id = "preserved";
        bool failed = false;
        try { multiplayer::loadCharacterProfile(path, replaced, id); } catch (const std::exception&) { failed = true; }
        bool metadataFailed = false;
        try { multiplayer::readCharacterProfileInfo(path); } catch (const std::exception&) { metadataFailed = true; }
        require(metadataFailed, "Roster accepted an invalid profile");
        require(failed && id == "preserved" && replaced.base() == restored.base(), "Invalid profiles must not partially mutate the destination");
    };
    document["version"] = 1; reject();
    document = valid; document.erase("name"); reject();
    viewer::CharacterOutfit old;
    id = "smitten";
    multiplayer::saveCharacterProfile(path, replaced, id, "Empty", {});
    require(multiplayer::loadCharacterProfile(path, replaced, id, nullptr, &old) && old == viewer::CharacterOutfit{},
            "Removing the last garment must not re-equip the default on reload");
    document = valid; document["version"] = 3; reject();
    document = valid; document.erase("outfit"); reject();
    document = valid; document["outfit"]["hands"]["id"] = "jeans"; reject();
    document = valid; document["outfit"]["hands"]["colors"][0][1] = 256; reject();
    document = valid; document["outfit"]["hands"]["colors"].erase(1); reject();
    document = valid; document["base"][0] = -1; reject();
    document = valid; document["paint"][0] = nlohmann::json::array({{65535, 2, 1, 2, 3}}); reject();
    document = valid; document["paint"][0] = {{0, 4, 1, 2, 3}, {2, 4, 1, 2, 3}}; reject();
    document = valid; document["face"] = "../outside"; reject();
}
} // namespace
int main(int argc, char** argv) {
    const auto directory = std::filesystem::absolute(std::filesystem::path(argc > 1 ? argv[1] : "build") /
        ("character-profile-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())));
    int result = 0;
    try {
        std::filesystem::create_directories(directory);
        checkPaths(directory, std::filesystem::canonical(argv[0]));
        check(directory / "character.json");
        std::cout << "Character colors, six paint layers, atomic replacement and malformed saves passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    std::filesystem::remove_all(directory);
    return result;
}
