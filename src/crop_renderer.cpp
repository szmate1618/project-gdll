#include "crop_renderer.hpp"
#include "ground_detail.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"
#include "world_shading.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace viewer {
CropRenderer::~CropRenderer() {
    glDeleteProgram(columnProgram);
    glDeleteProgram(rows.id);
    glDeleteProgram(daylightRows.id);
    glDeleteVertexArrays(1,&vao);
    glDeleteBuffers(1,&instances);
}

void Renderer::loadCrops(const std::filesystem::path& map, const std::filesystem::path& textures,
                         const Model& scene) {
    if (crops_) throw std::logic_error("Crop layer already loaded");
    crops_ = std::make_unique<CropRenderer>();
    auto& data = *crops_;
    data.layer = loadCropLayer(map,textures,scene);
    uploadModel(data.layer.columns,cropModel_);
    data.layer.columns = {};
    const std::string defs = "#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n#define TREE_CARDS 1\n#define CROP_SURFACE 1";
    const auto vertex = shaderDirectory_/"crop.vert", fragment = shaderDirectory_/"basic.frag";
    data.columnProgram = createShaderProgram(vertex,fragment,defs+"\n#define CROP_COLUMN 1");
    data.columns = BasicShaderUniforms(data.columnProgram);
    for (auto* rows : {&data.rows,&data.daylightRows}) {
        const auto flags = rows == &data.daylightRows ? defs+"\n#define TOWN_DAYLIGHT 1" : defs;
        rows->id = createShaderProgram(vertex,fragment,flags);
        rows->uniforms = BasicShaderUniforms(rows->id);
        rows->wind = glGetUniformLocation(rows->id,"uCropWind");
    }

    glGenVertexArrays(1,&data.vao);
    glBindVertexArray(data.vao);
    glGenBuffers(1,&data.instances);
    glBindBuffer(GL_ARRAY_BUFFER,data.instances);
    const std::size_t offsets[]{offsetof(CropStrip,from),offsetof(CropStrip,to),offsetof(CropStrip,shape)};
    for (GLuint i=0;i<3;++i) {
        glVertexAttribPointer(i,4,GL_FLOAT,GL_FALSE,sizeof(CropStrip),reinterpret_cast<const void*>(offsets[i]));
        glEnableVertexAttribArray(i);
        glVertexAttribDivisor(i,1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    setCropsEnabled(true);
    checkErrors("crop upload");
}

void Renderer::setCropsEnabled(bool enabled) {
    if (enabled && !crops_) throw std::logic_error("No crop layer loaded");
    if (enabled == cropsEnabled_) return;
    cropsEnabled_ = enabled;
    if (distantCache_) distantCache_->invalidate();
    if (groundDetail_) groundDetail_->center.reset();
    if (worldShading_) worldShading_->invalidateGround();
}

void CropRenderer::Batch::append(CropRange range) {
    if (!range.count) return;
    const auto bytes = range.first*sizeof(std::uint32_t);
    if (!counts.empty() && reinterpret_cast<std::uintptr_t>(offsets.back()) + counts.back()*sizeof(std::uint32_t)==bytes) {
        counts.back() += static_cast<GLsizei>(range.count);
    } else {
        counts.push_back(static_cast<GLsizei>(range.count));
        offsets.push_back(reinterpret_cast<const void*>(bytes));
    }
}

namespace {
// A boundary fragment can be up to half a diagonal from its cell centre.
constexpr float queryRadius = cropRowRadius + .71f*cropCellMeters;
bool overlapsRows(const CropBlock& block, glm::vec2 eye) {
    return HorizontalVisibilityRange{{eye.x,-eye.y},queryRadius}.intersects(block.bounds);
}
}

void CropRenderer::updateRows(glm::vec3 eye) {
    // Movement changes the opening, turning does not. Build all directions once
    // per snapped metre, including adjacent fields on the other side of a path.
    const auto snap = glm::round(eye);
    if (center && *center==snap) return;
    center = snap;
    for (auto& items : strips) items.clear();
    const glm::vec2 en(snap.x,-snap.z);
    const auto height = layer.ground(en);
    nearGround = height && std::abs(snap.y-*height)<7;
    if (!nearGround) return;
    const glm::vec3 extent(queryRadius,50,queryRadius);
    layer.index.query({snap-extent,snap+extent},visible);
    for (const auto id : visible) {
        const auto& block = layer.blocks[id];
        if (!overlapsRows(block,en)) continue;
        auto& items = strips[static_cast<std::size_t>(block.crop)];
        for (const auto& cell : block.cells)
            if (cropDetail(cell.grid,en)) appendCropRows(cell,block,en,layer.ground,items);
    }
    for (auto& items : strips) {
        const auto distance = [&](const CropStrip& s) {
            const auto v = glm::vec3(s.from+s.to)-2.f*snap;
            return glm::dot(v,v);
        };
        std::sort(items.begin(),items.end(),[&](const auto& a, const auto& b){return distance(a)<distance(b);});
    }
}

void Renderer::drawCropRows(glm::vec3 eye) {
    auto& data = *crops_;
    data.updateRows(eye);
    if (!data.nearGround) return;
    glActiveTexture(GL_TEXTURE0);
    const auto& program = daylightTown_ ? data.daylightRows : data.rows;
    bindBasicProgram(program.id,program.uniforms);
    for (std::size_t i=0;i<cropCount;++i) {
        const auto& rows = data.strips[i];
        if (rows.empty()) continue;
        applyMaterial(cropModel_,static_cast<int>(2*i+1),false);
        glBindVertexArray(data.vao);
        glBindBuffer(GL_ARRAY_BUFFER,data.instances);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(rows.size()*sizeof(CropStrip)),rows.data(),GL_STREAM_DRAW);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,6,static_cast<GLsizei>(rows.size()));
        cropStats_.strips += rows.size();
        ++cropStats_.drawCalls;
    }
    selectBasicShader(true);
}

void Renderer::drawCropColumns(const glm::mat4& projectionView, const OcclusionView* occlusion) {
    auto& data = *crops_;
    const bool live = staticPass_!=StaticPass::Far;
    const glm::vec2 en = live ? glm::vec2(data.center->x,-data.center->z) : glm::vec2(0);
    data.layer.index.query(projectionView,data.visible,forestVisibilityRange(),treeCulling_);
    for (auto& batch : data.batches) {
        batch.counts.clear();
        batch.offsets.clear();
    }
    for (const auto id : data.visible) {
        const auto& block = data.layer.blocks[id];
        if (!keepStaticBounds(block.bounds) || (occlusion && occlusion->hides(block.bounds))) continue;
        auto* batch = &data.batches[2*static_cast<std::size_t>(block.crop)];
        if (live && data.nearGround && overlapsRows(block,en)) {
            for (const auto& cell : block.cells) {
                if (cropDetail(cell.grid,en) && block.crop!=Crop::Wheat) continue;
                for (int i=0;i<2;++i) batch[i].append(cell.volume[i]);
                ++cropStats_.columns;
            }
        } else {
            for (int i=0;i<2;++i) batch[i].append(block.volume[i]);
            cropStats_.columns += block.cells.size();
        }
    }
    bindBasicProgram(data.columnProgram,data.columns);
    glActiveTexture(GL_TEXTURE0);
    for (std::size_t i=0;i<data.batches.size();++i) {
        auto& batch = data.batches[i];
        if (batch.counts.empty()) continue;
        const auto& mesh = cropModel_.meshes[i];
        applyMaterial(cropModel_,mesh.material,false);
        glBindVertexArray(mesh.vao);
        glMultiDrawElements(GL_TRIANGLES,batch.counts.data(),GL_UNSIGNED_INT,batch.offsets.data(),
                            static_cast<GLsizei>(batch.counts.size()));
        ++cropStats_.drawCalls;
    }
    selectBasicShader(true);
}
} // namespace viewer
