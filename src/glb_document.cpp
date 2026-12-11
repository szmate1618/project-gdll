#include "glb_document.hpp"
#include <array>
#include <cstdint>
#include <fstream>
#include <stdexcept>

namespace viewer {
nlohmann::json readGlbDocument(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    std::array<unsigned char, 20> header{};
    if (!stream.read(reinterpret_cast<char*>(header.data()), header.size()))
        throw std::runtime_error("Truncated GLB header");
    const auto word = [&](int offset) {
        return std::uint32_t(header[offset]) | (std::uint32_t(header[offset + 1]) << 8) |
               (std::uint32_t(header[offset + 2]) << 16) | (std::uint32_t(header[offset + 3]) << 24);
    };
    const auto length = word(12);
    if (word(0) != 0x46546c67 || word(4) != 2 || word(16) != 0x4e4f534a ||
        word(8) != std::filesystem::file_size(path) || length % 4 ||
        length > 16 * 1024 * 1024 || std::uint64_t(length) + 20 > word(8))
        throw std::runtime_error("Invalid GLB JSON chunk");
    std::string json(length, '\0');
    if (!stream.read(json.data(), length)) throw std::runtime_error("Truncated GLB JSON");
    return nlohmann::json::parse(json);
}

} // namespace viewer
