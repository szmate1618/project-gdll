#pragma once
#include <cstdint>
#include <filesystem>

namespace multiplayer {
// One local personal best per active character, beside its appearance file.
class ArenaRecord {
public:
    explicit ArenaRecord(std::filesystem::path character);
    std::uint32_t best() const { return best_; }
    void reached(std::uint32_t wave);
private:
    std::filesystem::path path_;
    std::uint32_t best_=0;
};
} // namespace multiplayer
