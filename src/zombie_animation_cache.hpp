#pragma once

#include "animated_model.hpp"

namespace viewer {

enum class ZombieMeshKind { base, lod, severed };

// One primitive's exact texture-buffer bytes and optional vertex remap.
// A zero stride selects the paired layout. No graphics context is required.
struct ZombieAnimationUpload {
    std::size_t positionsPerFrame = 0;
    bool fullPrecision = false;
    std::vector<std::uint16_t> positionIndices;
    std::string texels;
};

// All runtime roles prefer a validated .glb.zanim file. Missing or stale
// data falls back per mesh. The offline baker always reads the source.
AnimatedModel loadRuntimeZombieModel(const std::filesystem::path& path, ZombieMeshKind kind);
std::shared_ptr<const PreparedZombieAnimation> preparedWoundClosure(const AnimatedModel& asset);
ZombieAnimationUpload zombieAnimationUpload(const AnimatedModel& asset, std::size_t primitive, bool severed);

// Shared by the offline writer and the strict round-trip check before publication.
struct ZombieWoundGeometry;
std::string zombieAnimationMagic(ZombieMeshKind kind);
std::string zombieClosureSignature(const ZombieWoundGeometry& geometry);
AnimatedModel readPreparedZombieModel(const std::filesystem::path& path, ZombieMeshKind kind,
                                      const std::filesystem::path& file);

} // namespace viewer
