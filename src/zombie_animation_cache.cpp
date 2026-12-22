#include "zombie_animation_cache.hpp"

#include "file_fingerprint.hpp"
#include "zombie_animation_buffer.hpp"
#include "zombie_wounds.hpp"

#include <zstd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace viewer {
namespace fs = std::filesystem;

// Keep only ranges and layout information while other assets are loading.
// The renderer inflates and uploads one range at a time.
struct PreparedZombieAnimation {
    struct Block {
        std::size_t offset, compressed, decoded, positions;
        bool fullPrecision;
        std::string digest;
    };
    fs::path file;
    std::vector<Block> blocks;
    std::shared_ptr<const PreparedZombieAnimation> closure;
};

namespace {
constexpr std::size_t maxBytes = 512 * 1024 * 1024;

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

std::string_view take(std::string_view& bytes, std::size_t n) {
    require(n <= bytes.size(), "Truncated zombie animation");
    const auto result = bytes.substr(0, n);
    bytes.remove_prefix(n);
    return result;
}

template<class T>
T read(std::string_view& bytes) {
    T value;
    std::memcpy(&value, take(bytes, sizeof(T)).data(), sizeof(T));
    return value;
}

VisibilityBounds readBounds(std::string_view& bytes) {
    VisibilityBounds bounds;
    for (auto* point : {&bounds.minimum, &bounds.maximum})
        for (int c = 0; c < 3; ++c) {
            (*point)[c] = read<float>(bytes);
            require(std::isfinite((*point)[c]), "Nonfinite zombie extent");
        }
    require(glm::all(glm::lessThanEqual(bounds.minimum, bounds.maximum)), "Inverted zombie extent");
    return bounds;
}

PreparedZombieAnimation::Block readBlock(std::string_view& bytes, std::size_t fileSize, std::size_t count,
                                         std::size_t frames, bool allowIndexed) {
    const auto vertices = read<std::uint32_t>(bytes);
    const auto positions = read<std::uint32_t>(bytes);
    const auto component = read<std::uint32_t>(bytes);
    const auto compressed = read<std::uint32_t>(bytes);
    require(count && vertices == count && frames && count <= maxBytes / sizeof(AnimationVertex) / frames,
            "Invalid zombie buffer dimensions");
    require(component == 2 || component == 4, "Unknown zombie texel format");
    require(!positions || (allowIndexed && component == 2 && count <= 65536 && positions < count),
            "Invalid shared zombie position layout");
    const auto texels = positions ? frames * (positions + (count + 1) / 2) : 3 * ((count * frames + 1) / 2);
    const auto decoded = texels * 4 * component + (positions ? count * sizeof(std::uint16_t) : 0);
    const auto offset = fileSize - bytes.size();
    const auto block = take(bytes, compressed);
    require(ZSTD_getFrameContentSize(block.data(), block.size()) == decoded, "Wrong zombie buffer size");
    return {offset, compressed, decoded, positions, component == 4, dataSha256(block)};
}

ZombieAnimationUpload inflate(const PreparedZombieAnimation& source, std::size_t primitive, std::size_t count) {
    const auto& block = source.blocks.at(primitive);
    std::ifstream in(source.file, std::ios::binary);
    std::string input(block.compressed, '\0');
    in.seekg(static_cast<std::streamoff>(block.offset));
    require(in.read(input.data(), static_cast<std::streamsize>(input.size())) && dataSha256(input) == block.digest,
            "Prepared zombie animation changed during loading");
    ZombieAnimationUpload result;
    result.positionsPerFrame = block.positions;
    result.fullPrecision = block.fullPrecision;
    result.texels.resize(block.decoded);
    require(ZSTD_decompress(result.texels.data(), block.decoded, input.data(), input.size()) == block.decoded,
            "Cannot decode zombie animation");
    // Indexed blocks end with the 16-bit vertex remap. Keep the texture data
    // at offset zero so it can go straight to glBufferData without a copy.
    if (block.positions) {
        const auto size = count * sizeof(std::uint16_t);
        require(size <= block.decoded, "Invalid zombie vertex remap size");
        result.positionIndices.resize(count);
        std::memcpy(result.positionIndices.data(), result.texels.data() + block.decoded - size, size);
        result.texels.resize(block.decoded - size);
        for (const auto i : result.positionIndices) require(i < block.positions, "Invalid zombie position index");
    }
    return result;
}

template<class T>
std::string asBytes(const std::vector<T>& data) {
    return {reinterpret_cast<const char*>(data.data()), data.size() * sizeof(T)};
}
} // namespace

std::string zombieAnimationMagic(ZombieMeshKind kind) {
    const std::uint16_t endian = 1;
    require(*reinterpret_cast<const unsigned char*>(&endian) == 1, "Prepared animations require little endian");
    return kind == ZombieMeshKind::base ? "GDZA001B" : kind == ZombieMeshKind::lod ? "GDZA001L" : "GDZA001S";
}

std::string zombieClosureSignature(const ZombieWoundGeometry& geometry) {
    // Cap triangulation depends on the reference pose. A different triangle
    // order must never bind a cached frame to a different wound vertex.
    std::vector<std::uint32_t> indices;
    for (const auto& triangle : geometry.closures)
        for (const auto& v : triangle) {
            indices.push_back(static_cast<std::uint32_t>(v.primitive));
            indices.push_back(static_cast<std::uint32_t>(v.vertex));
        }
    return indices.empty() ? dataSha256("") : dataSha256(asBytes(indices));
}

AnimatedModel readPreparedZombieModel(const fs::path& path, ZombieMeshKind kind, const fs::path& file) {
    const auto size = fs::file_size(file);
    require(size <= maxBytes, "Oversized zombie animation cache");
    std::ifstream in(file, std::ios::binary);
    std::string storage(static_cast<std::size_t>(size), '\0');
    require(bool(in.read(storage.data(), static_cast<std::streamsize>(size))), "Cannot read zombie animation");
    std::string_view bytes = storage;
    require(take(bytes, 8) == zombieAnimationMagic(kind), "Wrong zombie animation version or mesh kind");
    require(take(bytes, 64) == fileSha256(path), "Stale zombie animation");
    const auto digest = take(bytes, 64);
    require(digest == dataSha256(bytes), "Corrupt zombie animation");
    const auto idle = readBounds(bytes);
    const auto bounds = readBounds(bytes);
    require(idle.maximum.y > idle.minimum.y && glm::all(glm::lessThanEqual(bounds.minimum, idle.minimum)) &&
            glm::all(glm::greaterThanEqual(bounds.maximum, idle.maximum)), "Invalid zombie idle bounds");
    const auto frames = read<std::uint32_t>(bytes);
    const auto closureDigest = take(bytes, 64);
    auto asset = loadZombieRig(path, kind == ZombieMeshKind::severed, idle);
    require(frames == asset.totalFrameCount(), "Zombie animation clip lengths changed");
    const auto surface = kind == ZombieMeshKind::lod ? ZombieWoundGeometry{} : prepareZombieWoundSurface(asset);
    require(closureDigest == zombieClosureSignature(surface), "Zombie closure topology changed");
    auto prepared = std::make_shared<PreparedZombieAnimation>();
    prepared->file = file;
    const bool smallRig = asset.skeleton.size() <= 65536;
    for (const auto& primitive : asset.model.primitives)
        prepared->blocks.push_back(readBlock(bytes, storage.size(), primitive.vertices.size(), frames,
                                             smallRig && kind != ZombieMeshKind::severed));
    if (!surface.closures.empty()) {
        auto closure = std::make_shared<PreparedZombieAnimation>();
        closure->file = file;
        closure->blocks.push_back(readBlock(bytes, storage.size(), surface.closures.size() * 3, frames, smallRig));
        prepared->closure = std::move(closure);
    }
    require(bytes.empty(), "Extra data in zombie animation");
    asset.bakedBounds = bounds;
    asset.preparedAnimation = std::move(prepared);
    return asset;
}

AnimatedModel loadRuntimeZombieModel(const fs::path& path, ZombieMeshKind kind) {
    auto file = path;
    file += ".zanim";
    try {
        if (path.extension() == ".glb" && fs::exists(file)) return readPreparedZombieModel(path, kind, file);
    } catch (const std::exception& e) {
        std::cerr << "Ignoring prepared zombie animation " << file << ": " << e.what() << '\n';
    }
    return kind == ZombieMeshKind::severed ? loadIdleModel(path, "Severed") : loadZombieModel(path);
}

std::shared_ptr<const PreparedZombieAnimation> preparedWoundClosure(const AnimatedModel& asset) {
    require(asset.preparedAnimation && asset.preparedAnimation->closure, "Missing prepared zombie closure");
    return asset.preparedAnimation->closure;
}

ZombieAnimationUpload zombieAnimationUpload(const AnimatedModel& asset, std::size_t primitive, bool severed) {
    const auto count = asset.model.primitives.at(primitive).vertices.size();
    const auto frameCount = asset.totalFrameCount();
    require(count && count <= std::numeric_limits<int>::max() && frameCount, "Invalid zombie animation dimensions");
    if (asset.preparedAnimation) return inflate(*asset.preparedAnimation, primitive, count);
    const auto& frames = asset.animation.at(primitive).frames;
    require(frames.size() / frameCount == count && frames.size() % frameCount == 0, "Invalid baked animation size");
    // The second joint attribute can carry a position index in its upper
    // half on small rigs. Leave the entire joint intact for larger rigs.
    if (!severed && asset.skeleton.size() <= 65536)
        if (auto indexed = indexZombieAnimation(frames, count))
            return {indexed->positionsPerFrame, false, std::move(indexed->positionIndices), asBytes(indexed->texels)};
    if (const auto packed = packZombieAnimation(frames)) return {0, false, {}, asBytes(*packed)};
    return {0, true, {}, asBytes(floatZombieAnimation(frames))};
}
} // namespace viewer
