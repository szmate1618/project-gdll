#include "compressed_map.hpp"
#include "file_fingerprint.hpp"
#include <zstd.h>
#include <fstream>
#include <stdexcept>

namespace viewer {
namespace {
// A standalone scene has no GLB to compare against at runtime. Cover the
// version and original GLB identity with the same checksum as the frame.
constexpr std::string_view magic = "GDMAP002";
constexpr std::size_t hashBytes = 64;
constexpr std::size_t headerBytes = magic.size() + hashBytes;
constexpr std::size_t maxFrame = 512u << 20;
constexpr std::size_t maxDecoded = 1024u << 20;

std::string checkedFile(const std::filesystem::path& path, std::string_view expected) {
    const auto size = std::filesystem::file_size(path);
    if (size <= headerBytes + hashBytes || size - headerBytes - hashBytes > maxFrame)
        throw std::runtime_error("Invalid prepared map size: " + path.string());
    std::ifstream input(path, std::ios::binary);
    std::string data(static_cast<std::size_t>(size) - hashBytes, '\0');
    std::string checksum(hashBytes, '\0');
    if (!input.read(data.data(), data.size()) || !input.read(checksum.data(), checksum.size()) ||
        input.peek() != std::char_traits<char>::eof() || input.bad() || checksum != dataSha256(data))
        throw std::runtime_error("Corrupt prepared map: " + path.string());
    const auto origin = std::string_view(data).substr(magic.size(), hashBytes);
    if (data.compare(0, magic.size(), magic) ||
        origin.find_first_not_of("0123456789abcdef") != origin.npos || (!expected.empty() && origin != expected))
        throw std::runtime_error("Wrong prepared map version or source: " + path.string());
    const auto frame = std::string_view(data).substr(headerBytes);
    const auto length = ZSTD_getFrameContentSize(frame.data(), frame.size());
    if (!length || length > maxDecoded || ZSTD_findFrameCompressedSize(frame.data(), frame.size()) != frame.size())
        throw std::runtime_error("Invalid prepared map frame: " + path.string());
    return data;
}
} // namespace

std::string preparedMapFingerprint(const std::filesystem::path& path) {
    return checkedFile(path, {}).substr(magic.size(), hashBytes);
}

PreparedScene readPreparedScene(const std::filesystem::path& path, std::string_view expectedSource) {
    const auto data = checkedFile(path, expectedSource);
    const auto frame = std::string_view(data).substr(headerBytes);
    const auto length = ZSTD_getFrameContentSize(frame.data(), frame.size());
    PreparedScene scene{data.substr(magic.size(), hashBytes), std::string(static_cast<std::size_t>(length), '\0')};
    if (ZSTD_decompress(scene.bytes.data(), scene.bytes.size(), frame.data(), frame.size()) != length)
        throw std::runtime_error("Cannot decode prepared map: " + path.string());
    return scene;
}

void writePreparedScene(const std::filesystem::path& path, std::string_view sourceHash, std::string_view bytes) {
    if (sourceHash.size() != hashBytes || bytes.empty() || bytes.size() > maxDecoded)
        throw std::runtime_error("Invalid prepared map dimensions");
    const auto capacity = ZSTD_compressBound(bytes.size());
    std::string data(magic);
    data += sourceHash;
    data.resize(headerBytes + capacity);
    const auto size = ZSTD_compress(data.data() + headerBytes, capacity, bytes.data(), bytes.size(), 3);
    if (ZSTD_isError(size) || size > maxFrame) throw std::runtime_error("Cannot compress prepared map");
    data.resize(headerBytes + size);
    std::ofstream out(path, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out << dataSha256(data);
    out.close();
    if (!out) throw std::runtime_error("Cannot write prepared map: " + path.string());
}
} // namespace viewer
