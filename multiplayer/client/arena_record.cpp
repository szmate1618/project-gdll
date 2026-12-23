#include "arena_record.hpp"
#include "character_profile.hpp"
#include "json.hpp"
#include <fstream>
#include <stdexcept>

namespace multiplayer {
namespace {
std::uint32_t readBest(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return 0;
    if (std::filesystem::file_size(path)>4096) throw std::runtime_error("Arena record is too large");
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot read arena record");
    const auto document=nlohmann::json::parse(input);
    if (document.at("schema")!="godollo.arena-record" || document.at("version")!=1 ||
        !document.at("highest_wave").is_number_unsigned() || document.at("highest_wave").get<std::uint64_t>()>100000)
        throw std::runtime_error("Invalid arena record");
    return document.at("highest_wave").get<std::uint32_t>();
}
}
ArenaRecord::ArenaRecord(std::filesystem::path character) :
    path_(character.parent_path() / "arena-records" / character.filename()) {
    best_=readBest(path_);
}
void ArenaRecord::reached(std::uint32_t wave) {
    if (wave<=best_) return;
    if (wave>100000) throw std::invalid_argument("Invalid arena wave");
    // A different session may have improved this character's record since load.
    const auto saved = readBest(path_);
    if (saved >= wave) {
        best_ = saved;
        return;
    }
    if (!path_.parent_path().empty()) std::filesystem::create_directories(path_.parent_path());
    auto temporary=path_; temporary+=".tmp";
    {
        std::ofstream output(temporary,std::ios::trunc);
        output << nlohmann::json{{"schema","godollo.arena-record"},{"version",1},{"highest_wave",wave}}.dump(2) << '\n';
        output.close();
        if (!output) throw std::runtime_error("Cannot save arena record");
    }
    if (readBest(temporary)!=wave) throw std::runtime_error("Cannot validate arena record");
    replaceCharacterFile(temporary,path_);
    best_=wave;
}
} // namespace multiplayer
