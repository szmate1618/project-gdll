#include "character_creation.hpp"
#include "character_paint.hpp"
#include "character_profile.hpp"
#include "player_dimensions.hpp"
#include "resources.hpp"
#include "shader_program.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <random>
#include <iostream>
#include <stdexcept>

namespace multiplayer {
CharacterCreation::CharacterCreation(std::filesystem::path profilePath)
    : library_(profilePath.empty() ? characterProfilePath() : std::move(profilePath)), faces_(loadCharacterFaces(resourceRoot())) {
    status_ = library_.warning();
    if (!library_.characters().empty()) {
        selectCharacter(library_.activeId().empty() ? library_.characters().front().id : library_.activeId());
        if (!library_.warning().empty()) status_ = library_.warning();
    } else {
        faceName_ = faces_.front().name;
        canvas_.applyFace(loadCharacterFaceImage(faces_.front().image));
        status_ = library_.warning().empty() ? "Create your first character" : library_.warning();
    }
    const auto path = resourceRoot() / "multiplayer/client";
    try {
        skin_ = localPlayerSkin();
        showingModel_ = true;
    } catch (const std::exception& e) {
        // A rig failure must not block editing or entering a session.
        std::cerr << "Using the box character preview. " << e.what() << '\n';
    }
    program_ = viewer::createShaderProgram(path / "character_creation.vert", path / "character_creation.frag");
    fabric_=CharacterFabric(program_);
    view_ = glGetUniformLocation(program_, "uView");
    matrix_ = glGetUniformLocation(program_, "uMatrix");
    brush_ = glGetUniformLocation(program_, "uBrush"); hover_ = glGetUniformLocation(program_, "uHover");
    glGenTextures(1, &texture_); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_ARRAY, texture_);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, CharacterCanvas::resolution, CharacterCanvas::resolution,
        CharacterCanvas::faceCount, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    uploadImages();
}
CharacterCreation::~CharacterCreation() {
    glDeleteTextures(1, &texture_); glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_); glDeleteProgram(program_);
}
void CharacterCreation::uploadImages() {
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture_); glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0); glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0); glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);
    for (int i = 0; i < CharacterCanvas::faceCount; ++i)
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, i, CharacterCanvas::resolution, CharacterCanvas::resolution,
            1, GL_RGBA, GL_UNSIGNED_BYTE, canvas_.images()[i].rgba.data());
}
void CharacterCreation::changed() { dirty_ = true; status_ = "Unsaved changes"; }
void CharacterCreation::setName(const std::string& name) {
    if (name_ != name) { name_ = name; changed(); }
}
void CharacterCreation::newCharacter() {
    canvas_ = CharacterCanvas{}; faceIndex_ = 0; faceName_ = faces_.front().name;
    canvas_.applyFace(loadCharacterFaceImage(faces_.front().image));
    selected_.clear(); name_.clear(); hasCharacter_ = true; dirty_ = false;
    startDraft(viewer::defaultCharacterOutfit());
    status_ = "Name your new character";
    if (texture_) uploadImages();
    releasePointer(); yaw_ = initialYaw; pitch_ = initialPitch;
}
void CharacterCreation::randomCharacter() {
    static thread_local std::mt19937 rng(std::random_device{}());
    const auto pick=[](std::size_t n) { return std::uniform_int_distribution<std::size_t>(0,n-1)(rng); };
    static constexpr const char* first[]={"Anna","Bence","Eva","Felix","Hanna","Imre","Kata","Levi",
        "Mira","Noel","Olga","Peter","Reka","Soma","Vera","Zita"};
    static constexpr const char* last[]={"Balog","Boros","Farkas","Feher","Hegyi","Kiss","Molnar",
        "Nagy","Orban","Papp","Simon","Szabo","Toth","Varga","Veres","Vincze"};
    static constexpr unsigned colors[]={0x70c7be,0xe49d73,0x93afdf,0xe0bb64,0x8db476,0xd18d97,0xc0a1d9,0xc2b395};
    const auto base=std::string(first[pick(std::size(first))])+" "+last[pick(std::size(last))];
    name_=base;
    const auto& roster=library_.characters();
    for (unsigned i=2;std::any_of(roster.begin(),roster.end(),[&](const auto& r){return r.name==name_;});++i)
        name_=base+" "+std::to_string(i);
    faceIndex_=pick(faces_.size());
    faceName_=faces_[faceIndex_].name;
    canvas_=CharacterCanvas{};
    canvas_.setBaseColor(viewer::dye(colors[pick(std::size(colors))]));
    canvas_.applyFace(loadCharacterFaceImage(faces_[faceIndex_].image));
    auto outfit=viewer::defaultCharacterOutfit();
    for (auto slot:{viewer::ClothingSlot::Upper,viewer::ClothingSlot::Lower,viewer::ClothingSlot::Feet,
                   viewer::ClothingSlot::Head}) {
        if (slot==viewer::ClothingSlot::Head && pick(2)) continue;
        std::size_t choices=0;
        for (const auto& style:viewer::clothingStyles)
            if (style.slot==slot && !pick(++choices)) outfit[slot]=viewer::ClothingItem(style);
    }
    selected_.clear(); hasCharacter_=true;
    startDraft(outfit);
    changed(); releasePointer(); yaw_=initialYaw; pitch_=initialPitch;
    if (texture_) uploadImages();
}
void CharacterCreation::selectCharacter(const std::string& id) {
    const auto record = library_.get(id);
    CharacterCanvas loaded; std::string face, name;
    viewer::CharacterOutfit outfit;
    if (!loadCharacterProfile(record.path, loaded, face, &name, &outfit)) throw std::runtime_error("Character save is missing");
    const auto found = std::find_if(faces_.begin(), faces_.end(), [&](const auto& icon) { return icon.id == face; });
    if (found == faces_.end()) throw std::runtime_error("Saved face icon is unavailable");
    loaded.applyFace(loadCharacterFaceImage(found->image));
    canvas_ = std::move(loaded); selected_ = id; name_ = name;
    startDraft(outfit);
    faceIndex_ = std::size_t(found - faces_.begin()); faceName_ = found->name;
    dirty_ = false; hasCharacter_ = true; status_ = library_.activeId() == id ? "In use for your next session" : "Saved character";
    if (texture_) uploadImages();
    releasePointer();
}
void CharacterCreation::discardChanges() {
    if (!selected_.empty()) selectCharacter(selected_);
    else if (!library_.characters().empty()) selectCharacter(library_.activeId().empty() ? library_.characters().front().id : library_.activeId());
    else { startDraft({}); hasCharacter_ = false; dirty_ = false; name_.clear(); status_ = "Create your first character"; releasePointer(); }
}
void CharacterCreation::useCharacter() {
    if (selected_.empty() || dirty_) throw std::runtime_error("Save this character before using it");
    library_.use(selected_); status_ = "In use for your next session";
}
void CharacterCreation::retireCharacter() {
    if (selected_.empty()) throw std::runtime_error("Only saved characters can be retired");
    library_.retire(selected_);
    selected_.clear(); discardChanges();
    status_ = library_.activeId().empty() ? "Choose a character for your next session" : "Character retired";
}
void CharacterCreation::selectFace(std::size_t index) {
    const auto& face = faces_.at(index);
    const auto icon = loadCharacterFaceImage(face.image);
    checkpoint();
    canvas_.applyFace(icon); faceIndex_ = index; faceName_ = face.name;
    uploadImages(); changed(); releasePointer();
}
CharacterCanvas::Color CharacterCreation::color(CharacterColorTarget target) const {
    if (target == CharacterColorTarget::Base) return canvas_.base();
    if (target == CharacterColorTarget::Brush) return canvas_.brush();
    return canvas_.ink();
}
void CharacterCreation::setColor(CharacterColorTarget target, CharacterCanvas::Color color) {
    color[3] = 255;
    if (this->color(target) == color) return;
    checkpoint();
    if (target == CharacterColorTarget::Base) canvas_.setBaseColor(color);
    else if (target == CharacterColorTarget::Brush) canvas_.setBrushColor(color);
    else canvas_.setFaceColor(color);
    if (target != CharacterColorTarget::Brush) uploadImages();
    changed(); releasePointer();
}
void CharacterCreation::reset() {
    selectFace(0); canvas_.reset(); uploadImages();
    yaw_ = initialYaw; pitch_ = initialPitch;
}
bool CharacterCreation::save() {
    try {
        if (!hasCharacter_) throw std::runtime_error("Create a character first");
        const auto record = library_.save(selected_, name_, canvas_, faces_[faceIndex_].id, equipped_);
        selected_ = record.id; name_ = record.name; dirty_ = false;
        savedName_ = name_; history_.clear(); cancelPreview();
        status_ = library_.activeId().empty() ? "Saved. Choose Use character before playing." : "Character saved locally";
        return true;
    } catch (const std::exception& error) { status_ = std::string("Save failed: ") + error.what(); return false; }
}
void CharacterCreation::releasePointer() { orbiting_ = false; previousPaint_.reset(); }
void CharacterCreation::toggleView() {
    if (!hasModel() || clothesTab_) return;
    releasePointer();
    showingModel_ = !showingModel_;
}
void CharacterCreation::draw(glm::ivec4 viewport, glm::vec2 pointer, bool paint, bool orbit) {
    if (viewport.z <= 0 || viewport.w <= 0) { releasePointer(); return; }
    updateModel();
    if (clothesTab_) { orbit = orbit || paint; paint = false; }
    const bool inside = pointer.x >= 0 && pointer.y >= 0 && pointer.x <= 1 && pointer.y <= 1;
    if (orbit && inside) {
        if (orbiting_) {
            const auto delta = pointer - previousPointer_;
            yaw_ -= delta.x * 5; pitch_ = std::clamp(pitch_ + delta.y * 3, -1.2f, 1.2f);
        }
        previousPointer_ = pointer;
    }
    orbiting_ = orbit && inside;
    // Include headwear in the frame and keep the zoom stable while orbiting.
    const float height = showingModel_ ? modelHeight_ : standingPlayerSize.y;
    const glm::vec3 target{0, height * .5f, 0};
    const float distance = showingModel_ ? 2.85f * (height / standingPlayerSize.y) : 3.1f;
    const auto eye = target + distance * glm::vec3(std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_));
    const float aspect = float(viewport.z) / viewport.w;
    const float fov = glm::radians(40.f);
    const auto view = glm::lookAt(eye, target, glm::vec3(0,1,0));
    const auto matrix = glm::perspective(fov, aspect, .1f, 20.f) * view;
    const auto inverse = glm::inverse(matrix);
    const auto pick = [&](glm::vec2 cursor) -> std::optional<glm::vec3> {
        const auto far = inverse * glm::vec4(cursor.x * 2 - 1, 1 - cursor.y * 2, 1, 1);
        const auto direction = glm::vec3(far) / far.w - eye;
        if (showingModel_) return pickCharacter(model_, eye, direction);
        if (const auto hit = CharacterCanvas::intersect(eye, direction)) return hit->position;
        return {};
    };
    const auto hit = !clothesTab_ && inside && !orbit ? pick(pointer) : std::nullopt;
    glActiveTexture(GL_TEXTURE0); glBindSampler(0, 0);
    if (paint && hasCharacter_ && hit) {
        // Resample in screen space so each dab follows the visible surface
        // even when a fast drag crosses limbs or clothing.
        if (!previousPaint_) checkpoint();
        const auto start = previousPaint_.value_or(pointer);
        const float span = glm::length((pointer - start) * glm::vec2(aspect, 1)) * 2 * distance * std::tan(fov * .5f);
        const int steps = std::max(1, int(std::ceil(span / (canvas_.radius * .4f))));
        bool updated = false;
        for (int i = 1; i <= steps; ++i) {
            const auto point = i == steps ? hit : pick(glm::mix(start, pointer, float(i) / steps));
            if (point && (showingModel_ ? paintCharacter(canvas_, model_, *point) : canvas_.paint(*point)))
                updated = true;
        }
        if (updated) { uploadImages(); changed(); }
        previousPaint_ = pointer;
    } else previousPaint_.reset();
    glViewport(viewport.x, viewport.y, viewport.z, viewport.w);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE); glDepthRange(0,1);
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW); glDisable(GL_BLEND);
    glUseProgram(program_); glBindVertexArray(vao_); glBindTexture(GL_TEXTURE_2D_ARRAY, texture_);
    glUniformMatrix4fv(matrix_, 1, GL_FALSE, glm::value_ptr(matrix));
    glUniformMatrix3fv(view_, 1, GL_FALSE, glm::value_ptr(glm::mat3(view)));
    fabric_.apply(rendered_);
    glUniform1i(hover_, hit.has_value());
    if (hit) glUniform4f(brush_, hit->x, hit->y, hit->z, canvas_.radius);
    const auto count = static_cast<GLsizei>(model_.size());
    if (showingModel_) glDrawArrays(GL_TRIANGLES, 0, count);
    else glDrawArrays(GL_TRIANGLES, count, 6 * CharacterCanvas::faceCount);
    glBindVertexArray(0); glUseProgram(0); glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
}
}
