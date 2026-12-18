#pragma once

#include "basic_shader_uniforms.hpp"
#include "crop_layer.hpp"
#include <unordered_map>

namespace viewer {
struct CropRenderer {
    CropLayer layer;
    GLuint columnProgram = 0;
    std::array<GLuint,cropCount> vao{}, instances{};
    BasicShaderUniforms columns;
    struct RowProgram {
        GLuint id = 0;
        BasicShaderUniforms uniforms;
        GLint wind = -1;
    };
    RowProgram rows, daylightRows, solidRows, roofs;
    std::vector<std::size_t> visible;
    struct Batch {
        std::vector<GLsizei> counts;
        std::vector<const void*> offsets;
        void append(CropRange range);
    };
    std::array<Batch, cropCount * 2> batches;
    CropRows strips;
    std::unordered_map<const CropCell*,CropPlanting> plantings;
    std::optional<glm::vec3> center;
    void updateRows(glm::vec3 eye);
    ~CropRenderer();
};
} // namespace viewer
