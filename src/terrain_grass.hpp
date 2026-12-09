#pragma once

#include "opengl.hpp"
#include <filesystem>

namespace viewer {

// One shared, mipmapped luminance detail texture. The town shader supplies the
// coverage from the original terrain color; this owns no geometry or collision.
class TerrainGrass {
public:
    explicit TerrainGrass(const std::filesystem::path& image);
    ~TerrainGrass();
    TerrainGrass(const TerrainGrass&) = delete;
    TerrainGrass& operator=(const TerrainGrass&) = delete;
    // Both town programs sample the same texture. Leaves unit zero active.
    void bind(GLint samplerLocation) const;
private:
    GLuint texture_ = 0;
};

} // namespace viewer
