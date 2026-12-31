#include "character_profile.hpp"
#include "application_paths.hpp"
#include "json.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace multiplayer {
namespace {
using Json = nlohmann::json;
constexpr int pixelsPerSide = CharacterCanvas::resolution * CharacterCanvas::resolution;
int integer(const Json& value, int maximum) {
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        if (number <= std::uint64_t(maximum)) return int(number);
    } else if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (number >= 0 && number <= maximum) return int(number);
    }
    throw std::runtime_error("Invalid character profile number");
}
CharacterCanvas::Color color(const Json& value) {
    if (!value.is_array() || value.size() != 3) throw std::runtime_error("Invalid character profile color");
    return {std::uint8_t(integer(value[0], 255)), std::uint8_t(integer(value[1], 255)),
            std::uint8_t(integer(value[2], 255)), 255};
}
Json rgb(CharacterCanvas::Color color) { return {color[0], color[1], color[2]}; }

viewer::CharacterOutfit readOutfit(const Json& slots) {
    if (!slots.is_object()) throw std::runtime_error("Invalid character outfit");
    viewer::CharacterOutfit result;
    for (const auto& entry : slots.items()) {
        const auto& item = entry.value();
        const auto* style = viewer::clothingStyle(item.at("id").get<std::string>());
        if (!style || entry.key() != viewer::clothingKeys[std::size_t(style->slot)])
            throw std::runtime_error("Unknown clothing item or wrong slot");
        const auto& colors = item.at("colors");
        if (!colors.is_array() || colors.size() != std::size_t(style->channels()))
            throw std::runtime_error("Invalid clothing colors");
        auto& equipped = result[style->slot];
        equipped = viewer::ClothingItem(*style);
        for (int i = 0; i < style->channels(); ++i) equipped.colors[i] = color(colors[i]);
    }
    return result;
}
Json writeOutfit(const viewer::CharacterOutfit& outfit) {
    Json slots = Json::object();
    for (std::size_t i = 0; i < outfit.slots.size(); ++i) {
        const auto& item = outfit.slots[i];
        if (!item.style) continue;
        auto colors = Json::array();
        for (int j = 0; j < item.style->channels(); ++j) colors.push_back(rgb(item.colors[j]));
        slots[viewer::clothingKeys[i]] = {{"id", std::string(item.style->id)}, {"colors", std::move(colors)}};
    }
    return slots;
}
} // namespace

std::filesystem::path characterProfilePath() {
    if (const char* path = std::getenv("GD_CHARACTER_PROFILE"); path && *path) return std::filesystem::u8path(path);
    return viewer::userDataDirectory() / "character.json";
}
namespace {
CharacterProfileInfo readProfile(const std::filesystem::path& path, CharacterCanvas* canvas) {
    if (std::filesystem::file_size(path) > 32 * 1024 * 1024) throw std::runtime_error("Character profile is too large");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read character profile");
    const auto document = Json::parse(input);
    if (document.at("schema") != "godollo.character" || integer(document.at("version"), 2) != 2 ||
        integer(document.at("resolution"), CharacterCanvas::resolution) != CharacterCanvas::resolution)
        throw std::runtime_error("Unsupported character profile format");
    const auto id = document.at("face").get<std::string>();
    if (id.empty() || id.size() > 64 || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos)
        throw std::runtime_error("Invalid character face identifier");
    CharacterProfileInfo info{document.at("name").get<std::string>(), id, color(document.at("base")),
                              color(document.at("ink")), readOutfit(document.at("outfit"))};
    if (info.name.empty() || info.name.size() > 128) throw std::runtime_error("Invalid character name");
    const auto brush = color(document.at("brush"));
    std::array<viewer::ImageData, CharacterCanvas::faceCount> layers;
    if (canvas) layers = canvas->painting();
    const auto& faces = document.at("paint");
    if (!faces.is_array() || faces.size() != CharacterCanvas::faceCount) throw std::runtime_error("Invalid character paint sides");
    for (int face = 0; face < CharacterCanvas::faceCount; ++face) {
        if (!faces[face].is_array() || faces[face].size() > pixelsPerSide) throw std::runtime_error("Invalid character paint runs");
        int end = 0;
        for (const auto& run : faces[face]) {
            if (!run.is_array() || run.size() != 5) throw std::runtime_error("Invalid character paint run");
            const int start = integer(run[0], pixelsPerSide - 1), length = integer(run[1], pixelsPerSide);
            if (start < end || length == 0 || length > pixelsPerSide - start) throw std::runtime_error("Overlapping or out-of-bounds character paint");
            const auto ink = color(Json::array({run[2], run[3], run[4]}));
            end = start + length;
            if (canvas) for (int pixel = start; pixel < end; ++pixel)
                std::copy(ink.begin(), ink.end(), layers[face].rgba.begin() + pixel * 4);
        }
    }
    if (canvas) {
        canvas->setBaseColor(info.base);
        canvas->setBrushColor(brush);
        canvas->setFaceColor(info.ink);
        canvas->restorePainting(layers);
    }
    return info;
}
} // namespace
CharacterProfileInfo readCharacterProfileInfo(const std::filesystem::path& path) {
    return readProfile(path, nullptr);
}
bool loadCharacterProfile(const std::filesystem::path& path, CharacterCanvas& canvas, std::string& faceId,
                          std::string* name, viewer::CharacterOutfit* outfit) {
    if (!std::filesystem::exists(path)) return false;
    CharacterCanvas loaded;
    auto info = readProfile(path, &loaded);
    canvas = std::move(loaded);
    faceId = std::move(info.face);
    if (outfit) *outfit = info.outfit;
    if (name) *name = std::move(info.name);
    return true;
}
void saveCharacterProfile(const std::filesystem::path& path, const CharacterCanvas& canvas, const std::string& faceId,
                          const std::string& name, const viewer::CharacterOutfit& outfit) {
    Json faces = Json::array();
    for (const auto& layer : canvas.painting()) {
        auto runs = Json::array();
        const auto& pixels = layer.rgba;
        for (int pixel = 0; pixel < pixelsPerSide;) {
            if (!pixels[pixel * 4 + 3]) { ++pixel; continue; }
            const int start = pixel++;
            while (pixel < pixelsPerSide && std::equal(pixels.begin() + start * 4, pixels.begin() + start * 4 + 4,
                                                       pixels.begin() + pixel * 4)) ++pixel;
            runs.push_back({start, pixel - start, pixels[start * 4], pixels[start * 4 + 1], pixels[start * 4 + 2]});
        }
        faces.push_back(std::move(runs));
    }
    Json document{{"schema", "godollo.character"}, {"version", 2}, {"outfit", writeOutfit(outfit)}, {"resolution", CharacterCanvas::resolution},
                        {"name", name}, {"face", faceId}, {"base", rgb(canvas.base())}, {"brush", rgb(canvas.brush())},
                        {"ink", rgb(canvas.ink())}, {"paint", std::move(faces)}};
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    const auto temporary = std::filesystem::u8path(path.u8string() + ".tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output || !(output << document.dump() << '\n') || !output.flush())
            throw std::runtime_error("Cannot write character profile");
    }
    readCharacterProfileInfo(temporary);
    replaceCharacterFile(temporary, path);
}
void replaceCharacterFile(const std::filesystem::path& temporary, const std::filesystem::path& path) {
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot replace character profile");
#else
    std::filesystem::rename(temporary, path);
#endif
}
} // namespace multiplayer
