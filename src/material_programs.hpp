#pragma once

#include "basic_shader_uniforms.hpp"

#include <filesystem>
#include <string>

namespace viewer {

// Program IDs and uniform locations must switch together, including the
// general program used for masked car parts and building shadow casters.
struct MaterialPrograms {
    struct Program {
        Program() = default;
        ~Program();
        Program(const Program&) = delete;
        Program& operator=(const Program&) = delete;

        GLuint id = 0;
        BasicShaderUniforms uniforms;
    };

    explicit MaterialPrograms(bool plain);
    void loadScene(const std::filesystem::path& directory, bool hasTown, bool hasBuildings, bool hasTerrain);
    void loadVehicles(const std::filesystem::path& directory);
    static std::string terrainDefines();

    Program general, town, daylightTown, buildings, terrain, vehicles;
    GLint propHighlights = -1;

private:
    void load(Program& program, const std::filesystem::path& directory, const std::string& defines);
    const bool plain_;
};

} // namespace viewer
