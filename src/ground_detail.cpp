#include "ground_detail.hpp"
#include "crop_renderer.hpp"
#include "particle_draw_state.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace viewer {

void GroundDetail::uploadTexture(GroundSurface surface, const std::filesystem::path& directory) {
    const auto [size, pixels] = makeGroundTexture(surface, directory);
    auto& texture = textures[static_cast<int>(surface)];
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
}

void GroundDetail::initTufts(const std::filesystem::path& directory) {
    constexpr int radius = 18; // Metres, also the outer edge of the shader fade.
    constexpr int texelsPerMetre = int(resolution / side);
    static_assert(texelsPerMetre * side == resolution && resolution % 2 == 0,
                  "Whole-metre cells must align with the ground field texels");
    static_assert(radius <= std::numeric_limits<GLbyte>::max());
    tufts = createShaderProgram(directory/"grass_tuft.vert", directory/"basic.frag",
        "#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n#define GRASS_TUFTS 1"
        "\n#define TUFT_RADIUS " + std::to_string(radius) +
        "\n#define FIELD_RESOLUTION " + std::to_string(resolution) +
        "\n#define TEXELS_PER_METRE " + std::to_string(texelsPerMetre));
    tuftUniforms = BasicShaderUniforms(tufts);

    // Both the eye and the jittered root can be anywhere in their metre
    // cells. Only omit cells whose closest points are already out of range.
    std::vector<std::array<GLbyte, 2>> offsets;
    for (int z = -radius; z <= radius; ++z) {
        for (int x = -radius; x <= radius; ++x) {
            const int dx = std::max(std::abs(x) - 1, 0);
            const int dz = std::max(std::abs(z) - 1, 0);
            if (dx*dx + dz*dz < radius*radius)
                offsets.push_back({GLbyte(x), GLbyte(z)});
        }
    }
    tuftCount = GLsizei(offsets.size());
    glGenVertexArrays(1, &tuftVao);
    glBindVertexArray(tuftVao);
    glGenBuffers(1, &tuftBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, tuftBuffer);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(offsets.size() * sizeof(offsets[0])), offsets.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribIPointer(0, 2, GL_BYTE, sizeof(offsets[0]), nullptr);
    glVertexAttribDivisor(0, 1);
}

void GroundDetail::init(const std::filesystem::path& directory) {
    capture = createShaderProgram(directory/"ground_field.vert", directory/"ground_field.frag");
    captureCenter = glGetUniformLocation(capture, "uGroundCenter");
    captureModel = glGetUniformLocation(capture, "uModel");
    captureKind = glGetUniformLocation(capture, "uKind");
    captureTint = glGetUniformLocation(capture, "uBaseColor");
    captureTextured = glGetUniformLocation(capture, "uHasTexture");
    if (textures[static_cast<int>(GroundSurface::Grass)]) initTufts(directory);
    glGenVertexArrays(1, &rootsVao);
    glGenBuffers(1, &rootsBuffer);
    glBindVertexArray(rootsVao);
    glBindBuffer(GL_ARRAY_BUFFER, rootsBuffer);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glVertexAttribDivisor(0, 1);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glGenTextures(1, &field);
    glBindTexture(GL_TEXTURE_2D, field);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16, resolution, resolution, 0, GL_RGBA, GL_UNSIGNED_SHORT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 2);
    GLint previous;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, field, 0);
    const auto status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previous);
    if (status != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("Cannot create ground detail framebuffer");
}

GroundDetail::~GroundDetail() {
    glDeleteTextures(GLsizei(textures.size()), textures.data());
    glDeleteTextures(1, &field);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteVertexArrays(1, &rootsVao);
    glDeleteVertexArrays(1, &tuftVao);
    glDeleteBuffers(1, &tuftBuffer);
    glDeleteBuffers(1, &rootsBuffer);
    if (capture) glDeleteProgram(capture);
    if (tufts) glDeleteProgram(tufts);
}

void GroundDetail::bindField(const BasicShaderUniforms& uniforms) const {
    glUniform4f(uniforms.groundCenterLocation_, center->x, center->y, center->z, 1.f/side);
    glUniform1i(uniforms.groundFieldLocation_, fieldUnit);
    glUniform1i(uniforms.groundTextureLocation_, 6);
    glActiveTexture(GL_TEXTURE0 + fieldUnit);
    glBindTexture(GL_TEXTURE_2D, field);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::setTerrainGrass(bool enabled) {
    if (groundDetailEnabled_ == enabled) return;
    groundDetailEnabled_ = enabled;
    if (distantCache_) distantCache_->invalidate();
}

void Renderer::setGroundSurface(GroundSurface surface) {
    if (groundSurfaceLocation_ < 0) return;
    const bool water = surface == GroundSurface::Water;
    const auto value = (groundDetailEnabled_ || water) ? static_cast<GLint>(surface) : 0;
    if (value == activeGroundSurface_) return;
    glUniform1i(groundSurfaceLocation_, value);
    if (value && !water) {
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, groundDetail_->textures[value]);
        glActiveTexture(GL_TEXTURE0);
    }
    activeGroundSurface_ = value;
}

void Renderer::updateGroundField(glm::vec3 eye) {
    auto& map = *groundDetail_;
    if (map.center && glm::all(glm::lessThanEqual(glm::abs(eye - *map.center), glm::vec3(7.f)))) return;
    // Snap to whole metres, an exact multiple of every mip's texel spacing.
    const auto center = glm::round(eye);
    VisibilityBounds area{center - map.side*.5f, center + map.side*.5f};
    // Even a roof above the height window must exclude its footprint.
    auto buildings = area;
    buildings.maximum.y = std::numeric_limits<float>::max();
    ParticleDrawState state;
    GLint framebuffer, viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glGetIntegerv(GL_VIEWPORT, viewport);
    const auto scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, map.framebuffer);
    glViewport(0, 0, map.resolution, map.resolution);
    const GLfloat empty[4] = {};
    glClearBufferfv(GL_COLOR, 0, empty);
    glUseProgram(map.capture);
    glUniform4f(map.captureCenter, center.x, center.y, center.z, 1.f/map.side);
    map.nearbyTerrain = false;
    sceneVisibility_.query(buildings, shadowScene_);
    for (const auto index : shadowScene_) {
        const auto& draw = sceneDraws_[index];
        if (draw.terrain || draw.road || draw.railway) {
            if (sceneVisibility_.drawBounds(index).minimum.y > area.maximum.y) continue;
        }
        if (draw.terrain) {
            map.nearbyTerrain = true;
            const auto& mat = material(model_, model_.meshes[draw.primitive].material);
            const auto texture = static_cast<std::size_t>(mat.baseColorTexture);
            const auto image = texture < model_.textures.size() ? model_.textures[texture] : 0;
            glUniform1i(map.captureKind, 0);
            glUniform4fv(map.captureTint, 1, glm::value_ptr(mat.baseColor));
            glUniform1i(map.captureTextured, image != 0);
            glBindTexture(GL_TEXTURE_2D, image);
        } else if (draw.road) glUniform1i(map.captureKind, 1);
        else if (draw.railway || draw.surface == GroundSurface::Water || fixedExteriorBatchForDraw_[index] != noBuildingBatch)
            glUniform1i(map.captureKind, 2);
        else continue;
        drawSurfaceRegion(index, area, map.captureModel);
    }

    if (map.nearbyTerrain && cropsEnabled_) {
        // Project the same clipped canopy into the soil channel, even
        // where the live pass opens a cell for close rows.
        glUniform1i(map.captureKind, 4);
        glUniformMatrix4fv(map.captureModel, 1, GL_FALSE, glm::value_ptr(glm::mat4(1)));
        crops_->layer.index.query(area,crops_->visible);
        for (auto id : crops_->visible) {
            const auto& block = crops_->layer.blocks[id];
            if (!hasCropRows(block.crop) || block.crop==Crop::Reedbed) continue; // Only farmland has tilled soil.
            const auto range = block.volume[0];
            glBindVertexArray(cropModel_.meshes[2*static_cast<std::size_t>(block.crop)].vao);
            glDrawElements(GL_TRIANGLES,GLsizei(range.count),GL_UNSIGNED_INT,
                           reinterpret_cast<const void*>(range.first*sizeof(std::uint32_t)));
        }
    }

    if (map.nearbyTerrain && !treeInstances_.empty()) {
        // Query the full neighbourhood independently of camera yaw. A shrub
        // has no trunk and must not leave a soil mark.
        constexpr float radius = GroundDetail::side*.5f + 2.f;
        const auto bounds = glm::ortho(-radius,radius,-radius,radius,-radius,radius) *
                            glm::translate(glm::mat4(1), -center);
        treeAuthoredVisibility_.query(bounds, forestDetail_, true, shadowTrees_);
        map.roots.clear();
        for (const auto id : shadowTrees_) {
            const auto& tree = treeInstances_[id];
            if (tree.soilRadius > 0) map.roots.emplace_back(tree.root.x, tree.root.z, tree.soilRadius);
        }
        if (!map.roots.empty()) {
            glUniform1i(map.captureKind, 3);
            glBindVertexArray(map.rootsVao);
            glBindBuffer(GL_ARRAY_BUFFER, map.rootsBuffer);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(map.roots.size()*sizeof(glm::vec3)), map.roots.data(), GL_STREAM_DRAW);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(map.roots.size()));
        }
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glBindTexture(GL_TEXTURE_2D, map.field);
    glGenerateMipmap(GL_TEXTURE_2D);
    map.center = center;
}
} // namespace viewer
