#pragma once
#include <array>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>

namespace multiplayer::diagnostics {
namespace fs = std::filesystem;
constexpr std::size_t maxLog = 5 * 1024 * 1024, maxDump = 16 * 1024 * 1024;
constexpr std::size_t maxReport = maxLog + maxDump + 64 * 1024;
constexpr std::size_t chunkSize = 8192, idLength = 32, maxPacket = idLength + 8 + chunkSize;
constexpr int localDays = 14;
enum Attachment { Log, Settings, System, Hardware, Dump, Count };
inline constexpr std::array<const char*, Count> names{
    "diagnostics.log", "game-settings.json", "system.json", "hardware.json", "crash.dmp"
};
// Immutable once previewed. No paths, transport details or machine identifiers.
struct Report {
    std::string id, build, comment;
    std::uint32_t protocol = 0, created = 0;
    bool automatic = false;
    std::array<std::string, Count> files;
    std::string manifest() const;
    std::string encode() const;
    static Report decode(std::string_view bytes);
};

std::string utc(std::time_t time);
std::string newId();
bool validId(std::string_view id);
void privateDirectory(const fs::path& path);
void writeFile(const fs::path& path, std::string_view bytes);
std::string readFile(const fs::path& path, std::size_t limit);
std::string chunk(const std::string& id, std::string_view bytes, std::size_t offset);

// GNS orders this stream. A reconnect always starts again at offset zero.
struct Assembly {
    std::string id, bytes;
    std::size_t total = 0;
    bool append(std::string_view packet);
};
} // namespace multiplayer::diagnostics
