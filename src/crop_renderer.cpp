#include "crop_renderer.hpp"
#include "ground_detail.hpp"
#include "prepared_vegetation.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"
#include "world_shading.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace viewer {
namespace {
// Vertical component of the view ray where the last wheat detail fades out.
constexpr float wheatOverhead = .76f;
const std::string cropFlags = "#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n#define TREE_CARDS 1\n#define CROP_SURFACE 1";
const std::string dayFlags = cropFlags+"\n#define TOWN_DAYLIGHT 1";
}

void CropRenderer::Program::load(const std::filesystem::path& directory, const std::string& flags,
                                 const char* fragment) {
    if (id) return;
    const auto definitions = flags +
        "\n#define WHEAT_OVERHEAD " + std::to_string(wheatOverhead) +
        "\n#define CROP_MAX_BLASTS " + std::to_string(Grenades::maxEvents) +
        "\n#define CROP_BLAST_RADIUS " + std::to_string(VegetationBlastMotion::radius) +
        "\n#define CROP_MAX_SLOPE " + std::to_string(VegetationBlastMotion::maxSlope);
    id = createShaderProgram(directory/"crop.vert",directory/fragment,definitions);
    uniforms = BasicShaderUniforms(id);
    wind = glGetUniformLocation(id,"uCropWind");
    blastCount = glGetUniformLocation(id,"uCropBlastCount");
    blasts = glGetUniformLocation(id,"uCropBlasts[0]");
    heights = glGetUniformLocation(id,"uCropHeights");
    wheatRows = glGetUniformLocation(id,"uWheatRows");
}

void CropRenderer::updateBlasts(const std::vector<GrenadeExplosion>& explosions) {
    blasts.clear();
    const glm::vec3 extent(VegetationBlastMotion::radius);
    for (const auto& event : explosions) {
        const float pulse = vegetationBlastPulse(event);
        if (!pulse) continue;
        layer.index.query({event.position-extent,event.position+extent},visible);
        if (visible.empty()) continue;
        blasts.emplace_back(event.position,pulse);
        if (blasts.size()==Grenades::maxEvents) break;
    }
}

CropRenderer::~CropRenderer() {
    for (auto program : {columns.id,rows.id,daylightRows.id,solidRows.id,roofs.id,daylightScrub.id,scrubDepth.id})
        glDeleteProgram(program);
    glDeleteVertexArrays(cropCount,vao.data());
    glDeleteBuffers(cropCount,instances.data());
    glDeleteBuffers(GLsizei(scrubAnchors.size()),scrubAnchors.data());
}

void Renderer::loadCrops(const std::filesystem::path& map, const std::filesystem::path& textures,
                         const Model& scene, CropRenderOptions options) {
    loadCrops(loadCropLayout(map,textures,scene),options);
}

void Renderer::loadCrops(CropLayout layout, CropRenderOptions options) {
    if (crops_) throw std::logic_error("Crop layer already loaded");
    crops_ = std::make_unique<CropRenderer>();
    auto& data = *crops_;
    PreparedVegetation prepared;
    data.layer = prepareCropLayer(std::move(layout),options.scrubClumps,&prepared);
    data.useScrubClumps = options.scrubClumps;
    if (!data.layer.columns.primitives[2*std::size_t(Crop::Scrub)+1].indices.empty())
        setFastScrub(options.fastScrub);
    uploadModel(data.layer.columns,cropModel_,nullptr,nullptr,&prepared);
    data.layer.columns = {};
    for (std::size_t i=0; i<data.scrubAnchors.size(); ++i) {
        const auto& anchors = data.layer.scrubAnchors[i];
        if (anchors.empty()) continue;
        glBindVertexArray(cropModel_.meshes[2*std::size_t(Crop::Scrub)+i].vao);
        glGenBuffers(1,&data.scrubAnchors[i]);
        glBindBuffer(GL_ARRAY_BUFFER,data.scrubAnchors[i]);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(anchors.size()*sizeof(glm::vec4)),anchors.data(),GL_STATIC_DRAW);
        glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,sizeof(glm::vec4),nullptr);
        glEnableVertexAttribArray(4);
    }
    data.layer.scrubAnchors = {};
    data.columns.load(shaderDirectory_,cropFlags+"\n#define CROP_COLUMN 1");
    data.rows.load(shaderDirectory_,cropFlags);
    data.daylightRows.load(shaderDirectory_,dayFlags);
    data.solidRows.load(shaderDirectory_,dayFlags+"\n#define CROP_OPAQUE 1");
    data.roofs.load(shaderDirectory_,dayFlags+"\n#define CROP_COLUMN 1\n#define CROP_OPAQUE 1");

    glGenVertexArrays(cropCount,data.vao.data());
    glGenBuffers(cropCount,data.instances.data());
    for (std::size_t kind=0;kind<cropCount;++kind) {
        glBindVertexArray(data.vao[kind]);
        glBindBuffer(GL_ARRAY_BUFFER,data.instances[kind]);
        const std::size_t offsets[]{offsetof(CropStrip,from),offsetof(CropStrip,to),offsetof(CropStrip,shape),
                                    offsetof(CropStrip,fadeEnd)};
        for (GLuint i=0;i<4;++i) {
            glVertexAttribPointer(i,i==3 ? 1 : 4,GL_FLOAT,GL_FALSE,sizeof(CropStrip),reinterpret_cast<const void*>(offsets[i]));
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

void Renderer::setScrubClumps(bool enabled) {
    if (!crops_) throw std::logic_error("No crop layer loaded");
    if (enabled == crops_->useScrubClumps) return;
    crops_->useScrubClumps = enabled;
    if (distantCache_) distantCache_->invalidate();
    invalidateVegetationCache();
}

void Renderer::setFastScrub(bool enabled) {
    if (!crops_) throw std::logic_error("No crop layer loaded");
    if (enabled == crops_->fastScrub) return;
    if (enabled) {
        crops_->daylightScrub.load(shaderDirectory_,dayFlags+"\n#define CROP_COLUMN 1");
        crops_->scrubDepth.load(shaderDirectory_,"#define CROP_COLUMN 1","scrub_depth.frag");
    }
    crops_->fastScrub = enabled;
    if (distantCache_) distantCache_->invalidate();
    invalidateVegetationCache();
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
constexpr float openingRadius = cropRowRadius + .71f*cropCellMeters;
constexpr float queryRadius = std::max(openingRadius,wheatRowRadius+wheatRowPadding);
bool overlapsRows(const CropBlock& block, glm::vec2 eye) {
    const float radius = block.crop==Crop::Wheat ? queryRadius : openingRadius;
    return hasCropRows(block.crop) && HorizontalVisibilityRange{{eye.x,-eye.y},radius}.intersects(block.bounds);
}

void appendWheatCanopy(const CropBlock& block, glm::vec3 eye, CropRenderer::Batch& detailed,
                       CropRenderer::Batch& overhead) {
    // At height h above the highest vertex, the whole disc of radius r
    // satisfies h / sqrt(h*h + r*r) >= wheatOverhead. Keep a margin at the rim.
    const float height = eye.y - block.bounds.maximum.y;
    const float radius = height * std::sqrt(1.f/(wheatOverhead*wheatOverhead)-1.f) - .1f;
    const HorizontalVisibilityRange disc{{eye.x,eye.z},radius};
    constexpr float size = float(cropCellMeters);
    if (radius < .5f*size || !disc.intersects(block.bounds)) {
        detailed.append(block.volume[0]);
    } else if (disc.contains(block.bounds)) {
        overhead.append(block.volume[0]);
    } else {
        // Test the farthest corner, including on clipped field edges. Crop
        // grid coordinates are east/north, whereas world Z points south.
        const glm::vec2 en(eye.x,-eye.z);
        for (const auto& cell : block.cells) {
            const auto center = (glm::vec2(cell.grid)+.5f)*size;
            const auto farthest = glm::abs(center-en)+.5f*size;
            auto& batch = glm::dot(farthest,farthest)<=radius*radius ? overhead : detailed;
            batch.append(cell.volume[0]);
        }
    }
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
    // At elevated viewpoints the gaps between cutouts expose a square
    // opening. Keep the reed canopy beneath the plumes when looking down.
    aboveReeds = snap.y-*height > cropHeight(Crop::Reedbed)+.25f;
    // Keep only the handful of cells under the opening. The layer never
    // moves after load, so clipped fragments can use the cell as their key.
    for (auto it=plantings.begin(); it!=plantings.end();) {
        if (cropRowsInRange(it->second.crop,it->first->grid,en)) ++it;
        else it=plantings.erase(it);
    }
    // Roads and unplanted cells can expose a whole row from the side.
    // Only thin aggressively if the entire opening is filled with crops.
    int missing = 0;
    const glm::ivec2 lo(glm::floor((en-cropRowRadius)/float(cropCellMeters)));
    const glm::ivec2 hi(glm::floor((en+cropRowRadius)/float(cropCellMeters)));
    for (int y=lo.y; y<=hi.y; ++y)
        for (int x=lo.x; x<=hi.x; ++x) missing += cropDetail({x,y},en);
    for (auto id : visible) {
        const auto& block = layer.blocks[id];
        if (!hasCropRows(block.crop)) continue;
        for (const auto& cell : block.cells)
            if (cell.full && cropDetail(cell.grid,en)) --missing;
    }
    for (const auto id : visible) {
        const auto& block = layer.blocks[id];
        if (!overlapsRows(block,en)) continue;
        const bool interior = missing==0 && snap.y-*height < cropHeight(block.crop)+.5f;
        auto& items = strips[static_cast<std::size_t>(block.crop)];
        for (const auto& cell : block.cells) {
            if (!cropRowsInRange(block.crop,cell.grid,en)) continue;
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
    selectBasicShader();
}

void Renderer::drawCropColumns(const glm::mat4& projectionView, const OcclusionView* occlusion) {
    auto& data = *crops_;
    const bool live = staticPass_!=StaticPass::Far;
    bool nearScrub = false;
    const glm::vec2 en = live ? glm::vec2(data.center->x,-data.center->z) : glm::vec2(0);
    data.layer.index.query(projectionView,data.visible,forestVisibilityRange(),treeCulling_);
    for (auto& batch : data.batches) batch.clear();
    data.overheadWheat.clear();
    for (const auto id : data.visible) {
        const auto& block = data.layer.blocks[id];
        if (!keepVegetationBounds(block.bounds) || (occlusion && occlusion->hides(block.bounds))) continue;
        const bool local = live && block.crop!=Crop::Wheat && !data.plantings.empty() && overlapsRows(block,en) &&
                           !(block.crop==Crop::Reedbed && data.aboveReeds);
        auto* batch = &data.batches[2*static_cast<std::size_t>(block.crop)];
        if (block.crop==Crop::Scrub) {
            const bool merge = data.useScrubClumps && daylightTown_ && !forestViewRange_;
            const auto draw = selectScrub(block,treeViewEye_,merge);
            batch[0].append(draw.clumps);
            batch[1].append(draw.cards);
            const auto total = block.volume[1].count/18;
            if (draw.cards.count == block.volume[1].count) {
                nearScrub = true;
                cropStats_.scrubNear += total;
            } else {
                cropStats_.scrubFar += draw.cards.count/6;
                cropStats_.scrubMerged += total-draw.cards.count/6;
                if (draw.clumps.count) cropStats_.scrubClumps += block.clumps;
            }
            cropStats_.scrubTriangles += (draw.cards.count+draw.clumps.count)/3;
        } else if (block.crop==Crop::Wheat && live && data.blasts.empty()) {
            // A blast can bend a vertex outside its cell. Keep those draws
            // and the independent distant capture on the full shader path.
            appendWheatCanopy(block,treeViewEye_,batch[0],data.overheadWheat);
            batch[1].append(block.volume[1]);
            cropStats_.columns += block.cells.size();
        } else if (local) {
            for (const auto& cell : block.cells) {
                if (cropDetail(cell.grid,en)) continue;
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
        const bool wheat = i==2*std::size_t(Crop::Wheat);
        if (batch.counts.empty() && !(wheat && !data.overheadWheat.counts.empty())) continue;
        const auto& mesh = cropModel_.meshes[i];
        glBindVertexArray(mesh.vao);
        const auto draw = [&](const CropRenderer::Program& program) {
            bindBasicProgram(program.id,program.uniforms);
            if (!data.blasts.empty()) {
                // Never bake a transient pose into the distant scene.
                glUniform1i(program.blastCount,live ? GLint(data.blasts.size()) : 0);
                const auto crop = Crop(i/2);
                if (crop==Crop::Scrub) glUniform2f(program.heights,0,0);
                else glUniform2f(program.heights,cropHeight(crop),i%2 ? 0 : cropCanopy(crop));
            }
            applyMaterial(cropModel_,mesh.material,false);
            const auto submit = [&](const CropRenderer::Batch& part, float rows) {
                if (part.counts.empty()) return;
                glUniform1f(program.wheatRows,rows);
                glMultiDrawElements(GL_TRIANGLES,part.counts.data(),GL_UNSIGNED_INT,part.offsets.data(),
                                    static_cast<GLsizei>(part.counts.size()));
                ++cropStats_.drawCalls;
            };
            if (wheat) submit(data.overheadWheat,0.f);
            submit(batch,wheat ? float(cropTileMeters/wheatRowSpacing) : 0.f);
        };
        const bool day = daylightTown_ && !forestViewRange_;
        const bool scrub = day && data.fastScrub && i==2*std::size_t(Crop::Scrub)+1;
        if (scrub && nearScrub && live) {
            // Bias only the mask away from the camera, as for tree cards. The
            // strict colour pass owns exact depth and resolves ties in draw order.
            glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(0, sceneReversedDepth ? -8.f : 8.f);
            draw(data.scrubDepth);
            glDisable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(0,0);
            glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
            for (const auto count : batch.counts) cropStats_.scrubTriangles += count/3;
            draw(data.daylightScrub);
        } else if (scrub) draw(data.daylightScrub);
        else if (day && i%2==0) draw(data.roofs);
        else draw(data.columns);
    }
    selectBasicShader();
}
} // namespace viewer
