#include "renderer.hpp"
#include "affine_transform.hpp"
#include "item_model_geometry.hpp"
#include <glm/gtc/color_space.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
namespace {
void prepareFirearmColors(std::size_t slot, std::vector<Material>& materials) {
    // The four firearm palettes feed display RGB directly to weapon.vert.
    // World lights multiply linear reflectance, then basic.frag encodes sRGB.
    // Decode the palette once, on the ground renderer's private copy.
    if (slot >= 4) return;
    for (auto& material : materials) {
        auto& color = material.baseColor;
        color = glm::vec4(glm::convertSRGBToLinear(glm::vec3(color)), color.a);
    }
}
}
void Renderer::setDroppedWeapons(const DroppedWeapons& weapons, const std::array<Model,weaponIds.size()>& models) {
    for (std::size_t i=0; i<models.size(); ++i) {
        auto& gpu = droppedModels_[i];
        if (!gpu.model.meshes.empty()) continue;
        uploadModel(models[i],gpu.model);
        prepareFirearmColors(i,gpu.model.materials);
        gpu.draws = models[i].draws;
        setupInstanceMatrices(gpu.model,gpu.instances);
    }
    droppedSource_ = &weapons;
}
void Renderer::setGroundItems(const GroundItems& items, const std::array<Model,weaponIds.size()>& models) {
    for (std::size_t i = 0; i < droppedModels_.size(); ++i) {
        auto& gpu = droppedModels_[i];
        if (!gpu.model.meshes.empty()) continue;
        auto model = i < models.size() ? models[i] : BoxLayer::unitCube();
        if (i >= models.size()) {
            model.materials[0].baseColor = i==models.size() ? glm::vec4(.28f,.36f,.19f,1) : glm::vec4(.47f,.43f,.26f,1);
            model.draws.push_back(DrawInstance{});
        }
        uploadModel(model, gpu.model);
        prepareFirearmColors(i,gpu.model.materials);
        gpu.draws = model.draws;
        setupInstanceMatrices(gpu.model, gpu.instances);
    }
    groundSource_ = &items;
}
Renderer::ItemBatches Renderer::prepareDroppedWeapons(const glm::mat4& projectionView, bool estimateArea) {
    ItemBatches batches;
    if ((!droppedSource_ || !droppedSource_->count()) && (!groundSource_ || !groundSource_->count())) return batches;
    const Frustum frustum(projectionView);
    std::array<std::vector<glm::mat4>,weaponIds.size()+2> visible;
    std::map<std::string,std::vector<glm::mat4>> primitiveItems;
    if (droppedSource_) for (const auto& pose : droppedSource_->poses())
        if (frustum.intersects(pose.minimum,pose.maximum)) visible[pose.slot].push_back(pose.transform);
    if (groundSource_) for (const auto& pose : groundSource_->poses()) {
        if (pose.entry.item.inventory().liquidContainer) continue;
        if (!pose.panels.empty()) {
            for (const auto& panel : pose.panels) {
                const auto half=glm::vec3(glm::length(panel.halfExtents));
                if (!frustum.intersects(panel.center-half,panel.center+half)) continue;
                // Thin visible fabric, with thicker continuous physics plates.
                visible[weaponIds.size()+1].push_back(glm::scale(poseTransform(panel.center, panel.rotation),
                                                            glm::vec3(.5f, .004f, .5f)));
            }
            continue;
        }
        const auto half = glm::vec3(glm::length(pose.body.halfExtents));
        if (!frustum.intersects(pose.body.center - half, pose.body.center + half)) continue;
        if (pose.entry.item.hasTag("crate") || pose.entry.item.hasTag("crate_lid")) {
            const auto h=pose.body.halfExtents;
            const auto base=pose.body.center-pose.body.rotation*glm::vec3(0,h.y,0);
            batches.crateBases.emplace_back(base,glm::length(glm::vec2(h.x,h.z)));
        }
        const auto& definition = pose.entry.item.inventory().model;
        if (!definition.parts.empty()) {
            if (estimateArea) {
                // Sum projected box face areas, counting overlaps. This is a
                // workload estimate only. Visibility uses the current frustum.
                const auto h = pose.body.halfExtents;
                const auto delta = pose.body.center - treeViewEye_;
                batches.projectedArea += (h.x*h.y + h.y*h.z + h.z*h.x) / std::max(.25f, glm::dot(delta, delta));
            }
            const auto key = itemModelGeometryKey(definition);
            auto found = groundItemModels_.find(key);
            if (found == groundItemModels_.end()) {
                const auto model = buildItemModel(definition);
                DroppedModelGPU gpu;
                uploadModel(model, gpu.model);
                gpu.draws = model.draws;
                gpu.center = (model.boundsMin + model.boundsMax) * .5f;
                setupInstanceMatrices(gpu.model, gpu.instances);
                found = groundItemModels_.emplace(key, std::move(gpu)).first;
            }
            primitiveItems[key].push_back(glm::translate(poseTransform(pose.body.center, pose.body.rotation),
                                                        -found->second.center));
            continue;
        }
        const auto slot = pose.entry.item.hasTag("stake") ? stakeSlot : pose.entry.weapon ? pose.entry.weapon->slot : weaponIds.size();
        const auto transform = slot<weaponIds.size() ?
            glm::translate(poseTransform(pose.body.center, pose.body.rotation), -groundSource_->centers()[slot]) : pose.body.transform();
        visible[slot].push_back(transform);
    }
    const auto upload = [&](const DroppedModelGPU& gpu, const std::vector<glm::mat4>& transforms) {
        if (transforms.empty()) return;
        glBindBuffer(GL_ARRAY_BUFFER,gpu.instances);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(transforms.size()*sizeof(glm::mat4)),transforms.data(),GL_STREAM_DRAW);
        batches.draws.push_back({&gpu, GLsizei(transforms.size())});
    };
    for (std::size_t i=0; i<visible.size(); ++i) upload(droppedModels_[i], visible[i]);
    // Only the generated solid item parts are eligible for early depth.
    batches.firstOpaqueItem = batches.draws.size();
    for (const auto& [key, transforms] : primitiveItems) upload(groundItemModels_.at(key), transforms);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    return batches;
}

void Renderer::drawDroppedWeapons(const ItemBatches& batches, bool depthOnly) {
    if (batches.draws.empty()) return;
    glUniform1i(instancedLocation_,GL_TRUE);
    glUniform1i(animatedLocation_,GL_FALSE);
    glUniform1i(treeCanopyLocation_,GL_FALSE);
    for (std::size_t i = depthOnly ? batches.firstOpaqueItem : 0; i < batches.draws.size(); ++i) {
        const auto& gpu = *batches.draws[i].model;
        for (const auto& draw : gpu.draws) {
            const auto& mesh = gpu.model.meshes.at(draw.primitive);
            applyMaterial(gpu.model,mesh.material,glm::determinant(glm::mat3(draw.transform))<0);
            glUniformMatrix4fv(modelLocation_,1,GL_FALSE,glm::value_ptr(draw.transform));
            glBindVertexArray(mesh.vao);
            glDrawElementsInstanced(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr,batches.draws[i].count);
        }
    }
    glUniform1i(instancedLocation_,GL_FALSE);
    glFrontFace(GL_CCW);
}
void Renderer::releaseDroppedWeapons() noexcept {
    for (auto& gpu : droppedModels_) {
        releaseModel(gpu.model);
        glDeleteBuffers(1,&gpu.instances);
    }
    for (auto& [key, gpu] : groundItemModels_) {
        (void)key;
        releaseModel(gpu.model);
        glDeleteBuffers(1,&gpu.instances);
    }
    groundItemModels_.clear();
}
} // namespace viewer
