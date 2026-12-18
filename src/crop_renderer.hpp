#pragma once

#include "basic_shader_uniforms.hpp"
#include "crop_layer.hpp"

namespace viewer {
struct CropRenderer {
    CropLayer layer;
    GLuint columnProgram = 0, vao = 0, instances = 0;
    BasicShaderUniforms columns;
    struct RowProgram {
        GLuint id = 0;
        BasicShaderUniforms uniforms;
        GLint wind = -1;
    };
    RowProgram rows, daylightRows;
    std::vector<std::size_t> visible;
    struct Batch {
        std::vector<GLsizei> counts;
        std::vector<const void*> offsets;
        void append(CropRange range);
    };
    std::array<Batch, cropCount * 2> batches;
    CropRows strips;
    std::optional<glm::vec3> center;
    bool nearGround = false;
    void updateRows(glm::vec3 eye);
    ~CropRenderer();
};
} // namespace viewer
