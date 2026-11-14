#pragma once

#include "opengl.hpp"
#include <filesystem>

namespace viewer {

// One shared, mipmapped luminance detail texture. The town shader supplies the
// coverage from the original terrain color; this owns no geometry or collision.
class TerrainGrass {
public:
    TerrainGrass(GLuint townProgram, const std::filesystem::path& image);
    ~TerrainGrass();
    TerrainGrass(const TerrainGrass&) = delete;
    TerrainGrass& operator=(const TerrainGrass&) = delete;
    // Call with the town program bound. Leaves texture unit zero active.
    void bind() const;
    void setTerrain(bool terrain);
private:
    GLuint texture_ = 0;
    GLint enabledLocation_ = -1, samplerLocation_ = -1;
    bool active_ = false;
};

} // namespace viewer
