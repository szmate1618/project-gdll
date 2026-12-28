#pragma once

#include "basic_shader_uniforms.hpp"
#include "crop_layer.hpp"
#include <string>
#include <unordered_map>

namespace viewer {
struct GrenadeExplosion;
struct CropRenderer {
    CropLayer layer;
    std::array<GLuint,cropCount> vao{}, instances{};
    std::array<GLuint,2> scrubAnchors{};
    std::vector<glm::vec4> blasts;
    void updateBlasts(const std::vector<GrenadeExplosion>& explosions);
    struct Program {
        GLuint id = 0;
        BasicShaderUniforms uniforms;
        GLint wind = -1;
        GLint blastCount = -1, blasts = -1, heights = -1, wheatRows = -1;
        void load(const std::filesystem::path& directory, const std::string& flags,
                  const char* fragment = "basic.frag");
    };
    Program columns, rows, daylightRows, solidRows, roofs, daylightScrub, scrubDepth;
    std::vector<std::size_t> visible;
    struct Batch {
        std::vector<GLsizei> counts;
        std::vector<const void*> offsets;
        void clear() { counts.clear(); offsets.clear(); }
        void append(CropRange range);
    };
    std::array<Batch, cropCount * 2> batches;
    Batch overheadWheat;
    CropRows strips;
    std::unordered_map<const CropCell*,CropPlanting> plantings;
    std::optional<glm::vec3> center;
    bool aboveReeds = false;
    bool useScrubClumps = false;
    bool fastScrub = false;
    void updateRows(glm::vec3 eye);
    ~CropRenderer();
};
} // namespace viewer
