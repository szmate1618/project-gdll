#include "renderer.hpp"
#include "floorplan_layer.hpp"
#include "door_layer.hpp"
#include "house_polygon.hpp"
#include "interior_sun_mask.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace viewer {
Renderer::InteriorSunTexture::InteriorSunTexture(const HouseFloorplan& plan) {
    const auto mask = buildInteriorSunMask(plan);
    if (mask.texels.empty()) return;
    grid = mask.grid;
    GLint previousTexture, previousUnpack;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previousUnpack);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // A client-memory upload can wait for earlier frames during streaming.
    // GL retains the staged bytes until the transfer has completed.
    GLuint staging;
    glGenBuffers(1, &staging);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, staging);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, mask.texels.size(), mask.texels.data(), GL_STREAM_DRAW);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, mask.side, mask.side, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, previousUnpack);
    glDeleteBuffers(1, &staging);
    glBindTexture(GL_TEXTURE_2D, previousTexture);
}

Renderer::InteriorSunTexture::~InteriorSunTexture() {
    if (texture) glDeleteTextures(1, &texture);
}

void Renderer::updateInteriorSunMasks(const FloorplanLayer& layer) {
    // The building ID identifies an immutable footprint within one map.
    // Streaming a neighbour or moving a door need not rebuild its texture.
    if (floorplanSource_ != &layer) interiorSunMasks_.clear();
    for (auto it = interiorSunMasks_.begin(); it != interiorSunMasks_.end();) {
        if (!layer.isRendered(it->first)) it = interiorSunMasks_.erase(it);
        else ++it;
    }
    for (const auto& [name, plan] : layer.resident()) {
        // Rectangles have a cheaper analytic path. Buildings with different
        // roof heights use the exact boundary of the currently occupied wing.
        if ((plan.footprint.size() <= 4 && plan.courtyards.empty()) || !plan.volumes.empty() ||
            plan.osmBuildingType == "roof" || plan.osmBuildingType == "carport" || !layer.isRendered(name)) continue;
        interiorSunMasks_.try_emplace(name, plan);
    }
}

void Renderer::applyInteriorSunOcclusion(const Camera& camera) {
    if (interiorShellULocation_ < 0) return;
    glm::vec4 u(0), v(0);
    glm::vec2 heights(0);
    const InteriorSunTexture* mask = nullptr;
    std::array<glm::vec2, 128> boundary;
    std::array<GLint, 128> next;
    std::size_t vertexCount = 0;
    const auto append = [&](const std::vector<glm::vec2>& ring) {
        const auto start = vertexCount;
        if (start + ring.size() > boundary.size()) throw std::runtime_error("Interior sun boundary exceeds shader capacity");
        for (std::size_t i = 0; i < ring.size(); ++i) {
            boundary[vertexCount] = ring[i];
            next[vertexCount++] = static_cast<GLint>(start + (i + 1) % ring.size());
        }
    };
    if (floorplanSource_) {
        const auto eye = camera.position();
        for (const auto& entry : floorplanSource_->resident()) {
            const auto& plan = entry.second;
            if (plan.osmBuildingType=="roof" || plan.osmBuildingType=="carport") continue;
            if (eye.y < plan.basementFloor.value_or(plan.floor) || eye.y > plan.ceiling) continue;
            if (!plan.volumes.empty()) {
                // Contact shadow containment follows the occupied wing. A
                // lower roof beside a taller wing remains outdoor scenery.
                const auto volume=std::find_if(plan.volumes.begin(),plan.volumes.end(),[&](const auto& part) {
                    return eye.y>=part.floor && eye.y<=part.ceiling && house_polygon::contains(part.footprint,{eye.x,eye.z});
                });
                if (volume==plan.volumes.end()) continue;
                glm::vec2 low(std::numeric_limits<float>::max()),high(-low);
                for (const auto p:volume->footprint) { low=glm::min(low,p); high=glm::max(high,p); }
                u={1,0,low.x,high.x}; v={0,1,low.y,high.y}; heights={volume->floor,volume->ceiling};
                append(volume->footprint); break;
            }
            const auto& p = plan.envelope;
            const auto axisU = glm::normalize(p[3] - p[0]);
            const auto axisV = glm::normalize(p[1] - p[0]);
            const glm::vec2 eyeXZ(eye.x, eye.z);
            const float x = glm::dot(axisU, eyeXZ), z = glm::dot(axisV, eyeXZ);
            const glm::vec4 boundsU(axisU, glm::dot(axisU, p[0]), glm::dot(axisU, p[3]));
            const glm::vec4 boundsV(axisV, glm::dot(axisV, p[0]), glm::dot(axisV, p[1]));
            if (x < boundsU.z || x > boundsU.w || z < boundsV.z || z > boundsV.w) continue;
            if (!plan.contains(eyeXZ)) continue;
            // Sun shadows already use closed, low-detail building shells.
            // Exact interior containment prevents contact leaks on every wall
            // and floor edge, including where rays miss the top ceiling.
            u = boundsU; v = boundsV; heights = {plan.basementFloor.value_or(plan.floor), plan.ceiling};
            if (!plan.courtyards.empty() || plan.footprint.size() != 4 ||
                !std::equal(plan.footprint.begin(), plan.footprint.end(), plan.envelope.begin())) {
                append(plan.footprint);
                for (const auto& court : plan.courtyards) append(court);
                if (interiorSunMaskEnabled_ && interiorSunGridLocation_ >= 0 &&
                    floorplanRevision_ == floorplanSource_->revision()) {
                    const auto found = interiorSunMasks_.find(entry.first);
                    if (found != interiorSunMasks_.end() && found->second.texture) mask = &found->second;
                }
            }
            break;
        }
    }
    // The general camera program is prepared before the town pass. If it
    // found a shell, keep the same contact-shadow test for town surfaces.
    if (activeBasicProgram_ == materials_->general.id) insideSunShell_ = u.w > u.z;
    glUniform4fv(interiorShellULocation_, 1, glm::value_ptr(u));
    glUniform4fv(interiorShellVLocation_, 1, glm::value_ptr(v));
    glUniform2fv(interiorShellHeightsLocation_, 1, glm::value_ptr(heights));
    if (mask) {
        glActiveTexture(GL_TEXTURE0 + interiorSunUnit);
        glBindTexture(GL_TEXTURE_2D, mask->texture);
        glActiveTexture(GL_TEXTURE0);
        glUniform4fv(interiorSunGridLocation_, 1, glm::value_ptr(mask->grid));
        sceneStats_.interiorSunMask = true;
    } else glUniform4f(interiorSunGridLocation_, 0, 0, 0, 0);
    glUniform1i(interiorShellVertexCountLocation_, static_cast<GLint>(vertexCount));
    if (vertexCount) {
        glUniform2fv(interiorShellVerticesLocation_, static_cast<GLsizei>(vertexCount), glm::value_ptr(boundary.front()));
        glUniform1iv(interiorShellNextLocation_, static_cast<GLsizei>(vertexCount), next.data());
    }
}
void Renderer::updateFloorplans(const FloorplanLayer& layer) {
    if (floorplanSource_ != &layer || floorplanRevision_ != layer.revision()) {
        releaseModel(floorplanModel_); floorplanModel_ = {};
        uploadModel(layer.renderModel(), floorplanModel_);
        updateInteriorSunMasks(layer);
        floorplanDraws_ = layer.renderModel().draws;
        // Door panels move independently. Cache only the fixed opaque draws
        // for this revision, even when several buildings are interleaved.
        floorplanDepthDraws_.clear();
        for (std::size_t i = 0; i < floorplanDraws_.size(); ++i) {
            if (layer.doorDraws().count(i)) continue;
            const auto& mesh = floorplanModel_.meshes.at(floorplanDraws_[i].primitive);
            if (mesh.count && material(floorplanModel_, mesh.material).alphaMode == "OPAQUE")
                floorplanDepthDraws_.push_back(i);
        }
        floorplanSource_ = &layer; floorplanRevision_ = layer.revision();
    }
    for (const auto& entry : layer.doorDraws())
        floorplanDraws_.at(entry.first).transform = layer.doors().transform(entry.second);
}
void Renderer::drawFloorplans(bool staticOnly) {
    if (floorplanDraws_.empty()) return;
    glUniform1i(instancedLocation_, GL_FALSE);
    glUniform1i(animatedLocation_, GL_FALSE);
    glUniform1i(treeCanopyLocation_, GL_FALSE);
    const auto submit = [&](const DrawInstance& draw) {
        const auto& mesh = floorplanModel_.meshes.at(draw.primitive);
        applyMaterial(floorplanModel_, mesh.material, false);
        glUniformMatrix4fv(modelLocation_, 1, GL_FALSE, glm::value_ptr(draw.transform));
        const auto normal = glm::inverseTranspose(glm::mat3(draw.transform));
        glUniformMatrix3fv(normalLocation_, 1, GL_FALSE, glm::value_ptr(normal));
        glBindVertexArray(mesh.vao);
        mesh.drawBound();
    };
    if (staticOnly) {
        for (const auto i : floorplanDepthDraws_) submit(floorplanDraws_[i]);
        sceneStats_.floorplanDepthDraws = floorplanDepthDraws_.size();
    } else {
        for (const auto& draw : floorplanDraws_) submit(draw);
    }
    glFrontFace(GL_CCW);
}
} // namespace viewer
