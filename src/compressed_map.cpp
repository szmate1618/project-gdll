#include "compressed_map.hpp"
#include "file_fingerprint.hpp"
#include "map_source.hpp"
#include <zstd.h>
#include <array>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace viewer {
namespace fs = std::filesystem;
bool isCompressedMap(const fs::path& path) {
    return path.extension() == ".zst" && path.stem().extension() == ".glb";
}
bool isPreparedMap(const fs::path& path) {
    return path.extension() == ".gdmap" && path.stem().extension() == ".glb";
}
fs::path logicalMapPath(fs::path path) {
    if (isCompressedMap(path) || isPreparedMap(path)) path.replace_extension();
    return path;
}
fs::path storedMapPath(const fs::path& path) {
    if (path.extension() == ".glb" && !fs::exists(path)) {
        auto packed = path;
        packed += ".zst";
        if (fs::is_regular_file(packed)) return packed;
        auto binary = path;
        binary += ".gdmap";
        if (fs::is_regular_file(binary)) return binary;
    }
    return path;
}

namespace {
// Layers repeatedly check the same map. Cache only the two actual byte
// digests, never a path/mtime match or a second copy of the scene.
struct Digests { std::string stored, decoded; };
thread_local Digests lastMap;

std::string inflate(const fs::path& path) {
    const std::runtime_error invalid("Invalid compressed GLB: " + path.u8string());
    std::ifstream input(path, std::ios::binary);
    if (!input) throw invalid;
    std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> context(ZSTD_createDCtx(), ZSTD_freeDCtx);
    if (!context || ZSTD_isError(ZSTD_DCtx_setParameter(context.get(), ZSTD_d_windowLogMax, 27))) throw invalid;
    std::array<char, 65536> chunk;
    std::string bytes;
    unsigned long long length = 0;
    while (input) {
        input.read(chunk.data(), chunk.size());
        ZSTD_inBuffer source{chunk.data(), static_cast<std::size_t>(input.gcount()), 0};
        if (!length) {
            length = ZSTD_getFrameContentSize(source.src, source.size);
            // TinyGLTF uses a 32-bit byte count. Only accept one sized frame.
            if (length < 20 || length > 0xffffffffu) throw invalid;
            bytes.reserve(static_cast<std::size_t>(length));
        }
        while (source.pos < source.size) {
            std::array<char, 65536> block;
            ZSTD_outBuffer out{block.data(), block.size(), 0};
            const auto remaining = ZSTD_decompressStream(context.get(), &out, &source);
            if (ZSTD_isError(remaining) || bytes.size() + out.pos > length) throw invalid;
            bytes.append(block.data(), out.pos);
            if (!remaining) {
                if (bytes.size() != length || source.pos != source.size ||
                    input.peek() != std::char_traits<char>::eof() || input.bad() ||
                    bytes.compare(0, 4, "glTF") != 0) throw invalid;
                return bytes;
            }
        }
    }
    throw invalid;
}
std::string readAndFingerprint(const fs::path& stored, const std::string& digest) {
    auto bytes = inflate(stored);
    if (storedFileSha256(stored) != digest) throw std::runtime_error("Map changed while reading");
    lastMap = {digest, dataSha256(bytes)};
    return bytes;
}
} // namespace

std::string readCompressedMap(const fs::path& stored) {
    return readAndFingerprint(stored, storedFileSha256(stored));
}

std::string compressedMapFingerprint(const fs::path& stored) {
    const auto digest = storedFileSha256(stored);
    if (lastMap.stored != digest) readAndFingerprint(stored,digest);
    return lastMap.decoded;
}

MapSource::Contents MapSource::read() {
    const auto stored = storedMapPath(path_);
    if (isPreparedMap(stored)) {
        auto scene = readPreparedScene(stored);
        digest_ = std::move(scene.sourceHash);
        return {std::move(scene.bytes), true};
    }
    if (isCompressedMap(stored)) {
        auto bytes = readCompressedMap(stored);
        digest_ = lastMap.decoded;
        return {std::move(bytes)};
    }
    const auto size = fs::file_size(stored);
    if (size < 20 || size > 0xffffffffu) throw std::runtime_error("Invalid GLB size: " + stored.u8string());
    std::ifstream input(stored, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(size)) ||
        input.peek() != std::char_traits<char>::eof() || input.bad())
        throw std::runtime_error("Cannot read GLB: " + stored.u8string());
    digest_ = dataSha256(bytes);
    return {std::move(bytes)};
}

std::string MapSource::sha256() const {
    return digest_.empty() ? fileSha256(path_) : digest_;
}
} // namespace viewer
