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
    glDeleteProgram(solidRows.id);
    glDeleteProgram(roofs.id);
    glDeleteVertexArrays(cropCount,vao.data());
    glDeleteBuffers(cropCount,instances.data());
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
    const auto make = [&](CropRenderer::RowProgram& program,const std::string& flags) {
        program.id = createShaderProgram(vertex,fragment,flags);
        program.uniforms = BasicShaderUniforms(program.id);
        program.wind = glGetUniformLocation(program.id,"uCropWind");
    };
    const auto day = defs+"\n#define TOWN_DAYLIGHT 1";
    make(data.rows,defs);
    make(data.daylightRows,day);
    make(data.solidRows,day+"\n#define CROP_OPAQUE 1");
    make(data.roofs,day+"\n#define CROP_COLUMN 1\n#define CROP_OPAQUE 1");

    glGenVertexArrays(cropCount,data.vao.data());
    glGenBuffers(cropCount,data.instances.data());
    for (std::size_t kind=0;kind<cropCount;++kind) {
        glBindVertexArray(data.vao[kind]);
        glBindBuffer(GL_ARRAY_BUFFER,data.instances[kind]);
        const std::size_t offsets[]{offsetof(CropStrip,from),offsetof(CropStrip,to),offsetof(CropStrip,shape)};
        for (GLuint i=0;i<3;++i) {
            glVertexAttribPointer(i,4,GL_FLOAT,GL_FALSE,sizeof(CropStrip),reinterpret_cast<const void*>(offsets[i]));
            glEnableVertexAttribArray(i);
            glVertexAttribDivisor(i,1);
        }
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
    invalidateVegetationCache();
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
    const glm::vec3 extent(queryRadius,50,queryRadius);
    layer.index.query({snap-extent,snap+extent},visible);
    const auto height = visible.empty() ? std::nullopt : layer.ground(en);
    if (!height || std::abs(snap.y-*height)>=7) {
        plantings.clear();
        return;
    }
    // Keep only the handful of cells under the opening. The layer never
    // moves after load, so clipped fragments can use the cell as their key.
    for (auto it=plantings.begin(); it!=plantings.end();) {
        if (cropDetail(it->first->grid,en)) ++it;
        else it=plantings.erase(it);
    }
    // Roads and unplanted cells can expose a whole row from the side.
    // Only thin aggressively if the entire opening is filled with crops.
    int missing = 0;
    const glm::ivec2 lo(glm::floor((en-cropRowRadius)/float(cropCellMeters)));
    const glm::ivec2 hi(glm::floor((en+cropRowRadius)/float(cropCellMeters)));
    for (int y=lo.y; y<=hi.y; ++y)
        for (int x=lo.x; x<=hi.x; ++x) missing += cropDetail({x,y},en);
    for (auto id : visible)
        for (const auto& cell : layer.blocks[id].cells)
            if (cell.full && cropDetail(cell.grid,en)) --missing;
    for (const auto id : visible) {
        const auto& block = layer.blocks[id];
        if (!overlapsRows(block,en)) continue;
        const bool interior = missing==0 && snap.y-*height < cropHeight(block.crop)+.5f;
        auto& items = strips[static_cast<std::size_t>(block.crop)];
        for (const auto& cell : block.cells) {
            if (!cropDetail(cell.grid,en)) continue;
            auto [it, fresh] = plantings.try_emplace(&cell);
            if (fresh) it->second = plantCropCell(cell,block,layer.ground);
            appendCropRows(it->second,block,en,interior,items);
        }
    }
    for (std::size_t i=0;i<cropCount;++i) {
        auto& items = strips[i];
        if (items.empty()) continue;
        const auto distance = [&](const CropStrip& s) {
            const auto v = glm::vec3(s.from+s.to)-2.f*snap;
            return glm::dot(v,v);
        };
        std::sort(items.begin(),items.end(),[&](const auto& a, const auto& b){return distance(a)<distance(b);});
        glBindBuffer(GL_ARRAY_BUFFER,instances[i]);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(items.size()*sizeof(CropStrip)),items.data(),GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER,0);
}

void Renderer::drawCropRows() {
    auto& data = *crops_;
    if (data.plantings.empty()) return;
    glActiveTexture(GL_TEXTURE0);
    const auto& program = daylightTown_ ? data.daylightRows : data.rows;
    for (std::size_t i=0;i<cropCount;++i) {
        const auto n = static_cast<GLsizei>(data.strips[i].size());
        if (!n) continue;
        const auto bind = [&](const auto& shader) {
            bindBasicProgram(shader.id,shader.uniforms);
            applyMaterial(cropModel_,static_cast<int>(2*i+1),false);
            glBindVertexArray(data.vao[i]);
        };
        if (daylightTown_ && !forestViewRange_) {
            // Six vertices per band, sharing the same instance buffer. Draw
            // the opaque middles first, then the cutout roots and tips.
            bind(data.solidRows);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP,6,6,n);
            bind(program);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP,12,6,n);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP,18,6,n);
            cropStats_.drawCalls+=3;
        } else {
            bind(program);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,6,n);
            ++cropStats_.drawCalls;
        }
        cropStats_.strips += n;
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
        if (!keepVegetationBounds(block.bounds) || (occlusion && occlusion->hides(block.bounds))) continue;
        const bool local = live && !data.plantings.empty() && overlapsRows(block,en);
        auto* batch = &data.batches[2*static_cast<std::size_t>(block.crop)];
        if (local) {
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
    glActiveTexture(GL_TEXTURE0);
    for (std::size_t i=0;i<data.batches.size();++i) {
        auto& batch = data.batches[i];
        if (batch.counts.empty()) continue;
        if (daylightTown_ && !forestViewRange_ && i%2==0)
            bindBasicProgram(data.roofs.id,data.roofs.uniforms);
        else bindBasicProgram(data.columnProgram,data.columns);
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
