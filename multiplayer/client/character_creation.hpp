#pragma once
#include "character_canvas.hpp"
#include "character_faces.hpp"
#include "character_library.hpp"
#include "character_mesh.hpp"
#include <deque>
#include <map>
#include <filesystem>
#include <string>

namespace multiplayer {
enum class CharacterColorTarget { Base, Brush, Face };
// Menu-owned preview; all resources and painting remain local to this client.
class CharacterCreation {
public:
    explicit CharacterCreation(std::filesystem::path profilePath = {});
    ~CharacterCreation();
    CharacterCreation(const CharacterCreation&) = delete;
    CharacterCreation& operator=(const CharacterCreation&) = delete;
    // Bottom-left GL viewport; pointer is in top-left-origin viewport fractions.
    void draw(glm::ivec4 viewport, glm::vec2 pointer, bool paint, bool orbit);
    void releasePointer();
    bool hasModel() const { return !skin_.empty(); }
    void rotate(float angle) { yaw_ += angle; releasePointer(); }
    void drawGarment(glm::ivec4 viewport, const viewer::ClothingStyle& style);
    bool clothesTab() const { return clothesTab_; }
    void setClothesTab(bool clothes);
    bool showClothes() const { return showClothes_; }
    void toggleClothes() { showClothes_ = !showClothes_; releasePointer(); }
    const viewer::CharacterOutfit& outfit() const { return equipped_; }
    const viewer::ClothingItem& item(viewer::ClothingSlot slot) const;
    viewer::ClothingItem choice(const viewer::ClothingStyle& style) const;
    void tryOn(const viewer::ClothingStyle& style);
    bool tryingOn() const { return preview_.style != nullptr; }
    void cancelPreview();
    bool comparing() const { return comparing_; }
    void compare() { comparing_ = !comparing_; }
    void equip();
    void remove(viewer::ClothingSlot slot);
    void recolor(viewer::ClothingSlot slot, int channel, viewer::Dye color);
    void restoreDyes(viewer::ClothingSlot slot);
    bool eraser() const { return canvas_.eraser; }
    void setEraser(bool erase) { canvas_.eraser = erase; releasePointer(); }
    float radius() const { return canvas_.radius; }
    void setRadius(float radius);
    void clearPaint();
    bool canUndo() const { return !history_.empty(); }
    void undo();
    bool showingModel() const { return showingModel_; }
    void toggleView();
    const std::string& faceName() const { return faceName_; }
    const std::vector<CharacterFace>& faces() const { return faces_; }
    std::size_t faceIndex() const { return faceIndex_; }
    void selectFace(std::size_t index);
    CharacterCanvas::Color color(CharacterColorTarget target) const;
    void setColor(CharacterColorTarget target, CharacterCanvas::Color color);
    void reset();
    bool save();
    const CharacterLibrary& library() const { return library_; }
    const std::string& selectedId() const { return selected_; }
    const std::string& name() const { return name_; }
    bool dirty() const { return dirty_; }
    bool hasCharacter() const { return hasCharacter_; }
    void setName(const std::string& name);
    void newCharacter();
    void selectCharacter(const std::string& id);
    void discardChanges();
    void useCharacter();
    void retireCharacter();
    const std::string& status() const { return status_; }
private:
    void changed();
    void checkpoint();
    void startDraft(const viewer::CharacterOutfit& outfit);
    void changeDyes(viewer::ClothingSlot slot, const std::array<viewer::Dye, 3>& colors);
    void updateModel();
    void applyDyes(const viewer::CharacterOutfit& outfit);
    struct Snapshot {
        CharacterCanvas canvas;
        std::size_t face;
        viewer::CharacterOutfit outfit;
        bool dirty;
    };
    std::deque<Snapshot> history_;
    std::string savedName_;
    viewer::CharacterOutfit equipped_, rendered_;
    viewer::ClothingItem preview_;
    // Keep trial colors while browsing this draft. Only equipped_ is serialized.
    std::map<std::string_view, viewer::ClothingItem> trials_;
    bool clothesTab_ = false, comparing_ = false, showClothes_ = true, paintingModel_ = true;
    std::vector<viewer::PlayerSkinVertex> skin_;
    struct Thumbnail {
        GLuint vao = 0, vbo = 0;
        int count = 0;
        glm::vec3 center{};
        float scale = 0;
        viewer::ClothingItem item;
        ~Thumbnail();
    };
    std::map<std::string_view, Thumbnail> thumbnails_;
    GLint print_ = -1, cuff_ = -1, dyes_ = -1;
    void uploadImages();
    CharacterLibrary library_;
    CharacterCanvas canvas_;
    std::string faceName_;
    std::vector<CharacterFace> faces_;
    std::size_t faceIndex_ = 0;
    std::string status_;
    std::string selected_, name_;
    bool dirty_ = false, hasCharacter_ = false;
    std::vector<CharacterVertex> model_;
    float modelHeight_ = 0;
    bool showingModel_ = false;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0, texture_ = 0;
    GLint matrix_ = -1, view_ = -1, brush_ = -1, hover_ = -1;
    static constexpr float initialYaw = .24f, initialPitch = .06f;
    float yaw_ = initialYaw, pitch_ = initialPitch;
    glm::vec2 previousPointer_{0};
    bool orbiting_ = false;
    std::optional<glm::vec2> previousPaint_;
};
}
