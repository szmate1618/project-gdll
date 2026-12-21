#include "zombie_animation_cache.hpp"

#include "file_fingerprint.hpp"
#include "zombie_bounds.hpp"
#include "zombie_wound_surface.hpp"

#include <zstd.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace viewer;
namespace fs = std::filesystem;

void appendSize(std::string& data, std::size_t n) {
    if (n > std::numeric_limits<std::uint32_t>::max()) throw std::runtime_error("Oversized animation field");
    const auto value = static_cast<std::uint32_t>(n);
    data.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

void appendBounds(std::string& data, const VisibilityBounds& bounds) {
    static_assert(sizeof(float) == 4);
    for (const auto& point : {bounds.minimum, bounds.maximum})
        for (int c = 0; c < 3; ++c) data.append(reinterpret_cast<const char*>(&point[c]), sizeof(float));
}

void appendBuffers(std::string& body, const AnimatedModel& asset, bool severed) {
    for (std::size_t p = 0; p < asset.animation.size(); ++p) {
        auto upload = zombieAnimationUpload(asset, p, severed);
        auto& raw = upload.texels;
        if (!upload.positionIndices.empty())
            raw.append(reinterpret_cast<const char*>(upload.positionIndices.data()),
                       upload.positionIndices.size() * sizeof(std::uint16_t));
        std::string packed(ZSTD_compressBound(raw.size()), '\0');
        const auto size = ZSTD_compress(packed.data(), packed.size(), raw.data(), raw.size(), 3);
        if (ZSTD_isError(size)) throw std::runtime_error(ZSTD_getErrorName(size));
        appendSize(body, asset.model.primitives[p].vertices.size());
        appendSize(body, upload.positionsPerFrame);
        appendSize(body, upload.fullPrecision ? 4 : 2);
        appendSize(body, size);
        body.append(packed.data(), size);
    }
}

void verifyBuffers(const AnimatedModel& original, const AnimatedModel& cached, bool severed) {
    if (original.animation.size() != cached.animation.size())
        throw std::runtime_error("Zombie mesh count changed during preparation");
    for (std::size_t p = 0; p < original.animation.size(); ++p) {
        const auto a = zombieAnimationUpload(original, p, severed);
        const auto b = zombieAnimationUpload(cached, p, severed);
        if (original.model.primitives[p].indices != cached.model.primitives[p].indices ||
            !cached.animation[p].frames.empty() || a.positionsPerFrame != b.positionsPerFrame ||
            a.fullPrecision != b.fullPrecision || a.positionIndices != b.positionIndices || a.texels != b.texels)
            throw std::runtime_error("Zombie geometry changed during animation round trip");
    }
}

std::size_t prepareZombieAnimation(const fs::path& path, ZombieMeshKind kind, const fs::path& destination) {
    if (path.extension() != ".glb" || fs::exists(destination))
        throw std::runtime_error("Expected a GLB and a new staging file");
    const auto header = zombieAnimationMagic(kind) + fileSha256(path);
    const bool severed = kind == ZombieMeshKind::severed;
    const auto asset = severed ? loadIdleModel(path, "Severed") : loadZombieModel(path);
    const auto surface = kind == ZombieMeshKind::lod ? ZombieWoundGeometry{} : prepareZombieWoundSurface(asset);
    const auto closure = zombieWoundClosureModel(asset, surface);
    auto bounds = emptyZombieBounds(), bind = emptyZombieBounds();
    includeZombieGeometryBounds(asset, bounds, bind);
    // Idle determines spawn normalization. Culling must cover every clip.
    std::string body;
    appendBounds(body, {asset.model.boundsMin, asset.model.boundsMax});
    appendBounds(body, bounds);
    appendSize(body, asset.totalFrameCount());
    body += zombieClosureSignature(surface);
    appendBuffers(body, asset, severed);
    appendBuffers(body, closure, false);
    std::ofstream out(destination, std::ios::binary);
    out << header << dataSha256(body) << body;
    out.close();
    if (!out) throw std::runtime_error("Failed to write prepared zombie animation");

    const auto cached = readPreparedZombieModel(path, kind, destination);
    if (asset.model.boundsMin != cached.model.boundsMin || asset.model.boundsMax != cached.model.boundsMax ||
        bounds.minimum != cached.bakedBounds->minimum || bounds.maximum != cached.bakedBounds->maximum ||
        asset.boneFrames != cached.boneFrames)
        throw std::runtime_error("Zombie bounds or idle pose changed during preparation");
    for (const auto clip : {&AnimatedModel::walkClip, &AnimatedModel::runClip,
                            &AnimatedModel::attackLeftClip, &AnimatedModel::attackRightClip}) {
        const auto& a = asset.*clip;
        const auto& b = cached.*clip;
        if (bool(a) != bool(b) || (a && (a->boneFrames != b->boneFrames || a->firstFrame != b->firstFrame ||
                                         a->duration != b->duration || a->loop != b->loop)))
            throw std::runtime_error("Zombie clip changed during preparation");
    }
    verifyBuffers(asset, cached, severed);
    verifyBuffers(closure, zombieWoundClosureModel(cached, surface), false);
    return asset.animation.size() + closure.animation.size();
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        if (argc != 4) throw std::runtime_error("Usage: prepare_zombie_animations base|lod|severed SOURCE STAGING_FILE");
        const auto name = std::filesystem::path(argv[1]).u8string();
        using viewer::ZombieMeshKind;
        const auto kind = name == "base" ? ZombieMeshKind::base : name == "lod" ? ZombieMeshKind::lod :
            name == "severed" ? ZombieMeshKind::severed : throw std::runtime_error("Unknown zombie mesh kind");
        std::cout << prepareZombieAnimation(argv[2], kind, argv[3]) << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
