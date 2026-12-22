#include "character_creation.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>

namespace multiplayer {
using viewer::ClothingItem;
using viewer::ClothingSlot;

void CharacterCreation::startDraft(const viewer::CharacterOutfit& outfit) {
    history_.clear();
    equipped_ = outfit;
    savedName_ = name_;
    cancelPreview();
    trials_.clear();
}

void CharacterCreation::checkpoint() {
    // One snapshot per stroke, not per dab. Bound the six-layer history.
    if (history_.size() == 8) history_.pop_front();
    history_.push_back({canvas_, faceIndex_, equipped_, dirty_});
}

void CharacterCreation::undo() {
    if (history_.empty()) return;
    auto& previous = history_.back();
    canvas_ = std::move(previous.canvas);
    faceIndex_ = previous.face;
    faceName_ = faces_[faceIndex_].name;
    equipped_ = previous.outfit;
    dirty_ = previous.dirty || name_ != savedName_;
    history_.pop_back();
    cancelPreview();
    uploadImages();
    status_ = dirty_ ? "Unsaved changes" : "Changes undone";
}

void CharacterCreation::setRadius(float radius) {
    canvas_.radius = std::clamp(radius, .01f, .12f);
    releasePointer();
}
void CharacterCreation::clearPaint() {
    checkpoint();
    canvas_.clearPaint();
    releasePointer();
    uploadImages();
    changed();
}

void CharacterCreation::setClothesTab(bool clothes) {
    if (clothesTab_ == clothes) return;
    if (clothes) paintingModel_ = showingModel_;
    showingModel_ = hasModel() && (clothes || paintingModel_);
    clothesTab_ = clothes;
    cancelPreview();
}

const ClothingItem& CharacterCreation::item(ClothingSlot slot) const {
    return preview_.style && preview_.style->slot == slot ? preview_ : equipped_[slot];
}

ClothingItem CharacterCreation::choice(const viewer::ClothingStyle& style) const {
    const auto& worn = equipped_[style.slot];
    if (worn.style == &style) return worn;
    if (preview_.style == &style) return preview_;
    const auto it = trials_.find(style.id);
    return it == trials_.end() ? ClothingItem(style) : it->second;
}

void CharacterCreation::tryOn(const viewer::ClothingStyle& style) {
    comparing_ = false;
    if (preview_.style == &style) return;
    cancelPreview();
    if (equipped_[style.slot].style != &style) preview_ = choice(style);
}
void CharacterCreation::cancelPreview() {
    if (preview_.style) trials_[preview_.style->id] = preview_;
    preview_ = {};
    comparing_ = false;
    releasePointer();
}
void CharacterCreation::equip() {
    if (!preview_.style) return;
    checkpoint();
    auto& worn = equipped_[preview_.style->slot];
    if (worn.style) trials_[worn.style->id] = worn;
    worn = preview_;
    cancelPreview();
    changed();
}
void CharacterCreation::remove(ClothingSlot slot) {
    auto& worn = equipped_[slot];
    if (!worn.style) return;
    checkpoint();
    trials_[worn.style->id] = worn;
    worn = {};
    cancelPreview();
    changed();
}
void CharacterCreation::changeDyes(ClothingSlot slot, const std::array<viewer::Dye, 3>& colors) {
    if (item(slot).colors == colors) return;
    comparing_ = false;
    if (preview_.style && preview_.style->slot == slot) preview_.colors = colors;
    else {
        checkpoint();
        equipped_[slot].colors = colors;
        changed();
    }
}
void CharacterCreation::recolor(ClothingSlot slot, int channel, viewer::Dye color) {
    auto current = item(slot);
    if (!current.style || channel < 0 || channel >= current.style->channels()) return;
    current.colors[channel] = color;
    changeDyes(slot, current.colors);
}
void CharacterCreation::restoreDyes(ClothingSlot slot) {
    if (const auto* style = item(slot).style) changeDyes(slot, style->defaults);
}

void CharacterCreation::updateModel() {
    auto outfit = clothesTab_ || showClothes_ ? equipped_ : viewer::CharacterOutfit{};
    if (clothesTab_ && preview_.style && !comparing_) outfit[preview_.style->slot] = preview_;
    if (vao_ && outfit == rendered_) return;
    if (hasModel()) {
        CharacterMesh mesh(skin_, viewer::fitOutfit(outfit));
        mesh.vertices.resize(mesh.openCount());
        model_ = std::move(mesh.vertices);
        modelHeight_ = 0;
        for (const auto& vertex : model_) modelHeight_ = std::max(modelHeight_, vertex.position.y);
    }
    const auto box = characterBox();
    const auto count = model_.size();
    model_.insert(model_.end(), box.begin(), box.end());
    uploadCharacterMesh(vao_, buffer_, model_);
    model_.resize(count);
    rendered_ = outfit;
}

void CharacterCreation::applyDyes(const viewer::CharacterOutfit& outfit) {
    const auto* shirt = outfit[ClothingSlot::Upper].style;
    const auto* legs = outfit[ClothingSlot::Lower].style;
    glUniform1i(print_, shirt ? shirt->print : 0);
    glUniform1f(cuff_, legs && legs->id == "shorts" ? .615f : legs && legs->id == "underwear" ? .79f : .164f);
    std::array<float, 36> palette;
    auto out = palette.begin();
    for (auto slot : {ClothingSlot::Face, ClothingSlot::Upper, ClothingSlot::Lower, ClothingSlot::Feet})
        for (const auto& color : outfit[slot].colors)
            for (int i = 0; i < 3; ++i) *out++ = color[i] / 255.f;
    glUniform3fv(dyes_, 12, palette.data());
}

CharacterCreation::Thumbnail::~Thumbnail() {
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
}

void CharacterCreation::drawGarment(glm::ivec4 viewport, const viewer::ClothingStyle& style) {
    if (!hasModel()) return;
    auto& thumb = thumbnails_[style.id];
    viewer::CharacterOutfit single;
    auto& garment = single[style.slot];
    garment = choice(style);
    if (!(garment == thumb.item)) {
        CharacterMesh mesh(skin_, viewer::fitOutfit(single));
        auto& vertices = mesh.vertices;
        vertices.resize(mesh.openCount());
        vertices.erase(std::remove_if(vertices.begin(), vertices.end(), [](const auto& v) {
            return v.garment.a == 0;
        }), vertices.end());
        glm::vec3 low(10), high(-10);
        for (auto& vertex : vertices) {
            // Frame the pair together, without the space occupied by the body.
            if (style.slot == ClothingSlot::Hands)
                vertex.position.x -= glm::sign(vertex.position.x) * .22f;
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
        thumb.center = (low + high) * .5f;
        const auto size = high - low;
        thumb.scale = 1.12f * std::max({size.x, size.y, size.z});
        thumb.count = int(vertices.size());
        thumb.item = garment;
        uploadCharacterMesh(thumb.vao, thumb.vbo, vertices);
    }
    if (!thumb.count) return;
    const float h = thumb.scale * .5f, w = h * viewport.z / viewport.w;
    const float side = style.slot == ClothingSlot::Head || style.slot == ClothingSlot::Feet ? .8f : .07f;
    // The fitted elbow guards face away from the front of the model.
    const float facing = style.pads == "elbowpads" ? -1.f : 1.f;
    const auto view = glm::lookAt(thumb.center + glm::vec3(side, .13f, facing), thumb.center, glm::vec3(0,1,0));
    const auto matrix = glm::ortho(-w, w, -h, h, .01f, 5.f) * view;
    glViewport(viewport.x, viewport.y, viewport.z, viewport.w);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthRange(0,1);
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW); glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0); glBindSampler(0, 0); glBindTexture(GL_TEXTURE_2D_ARRAY, texture_);
    glUseProgram(program_); glBindVertexArray(thumb.vao);
    glUniformMatrix4fv(matrix_, 1, GL_FALSE, glm::value_ptr(matrix));
    glUniformMatrix3fv(view_, 1, GL_FALSE, glm::value_ptr(glm::mat3(view)));
    glUniform1i(hover_, false);
    applyDyes(single);
    glDrawArrays(GL_TRIANGLES, 0, thumb.count);
}
} // namespace multiplayer
