#include "character_preview.hpp"
#include "character_creation.hpp"
#include "gui/hud_render_interface.hpp"
#include <RmlUi/Core.h>
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
namespace {
class CharacterPreview final : public Rml::Element {
public:
    explicit CharacterPreview(const Rml::String& tag) : Rml::Element(tag) {}
    CharacterCreation* creation = nullptr;
    viewer::HudRenderInterface* renderer = nullptr;
    glm::vec2 pointer{-1};
    bool left = false, right = false, interactive = false;
protected:
    void OnRender() override {
        if (!creation || !renderer || !creation->hasCharacter()) return;
        const auto offset = GetAbsoluteOffset(Rml::BoxArea::Content), size = GetBox().GetSize(Rml::BoxArea::Content);
        const auto height = GetContext()->GetDimensions().y;
        // Reserve a strip under the feet for comparison controls, even when
        // no item is being tried on, so the model stays still while browsing.
        const int controls = creation->clothesTab() ? int(32 * GetContext()->GetDensityIndependentPixelRatio()) : 0;
        const glm::ivec4 viewport{int(offset.x), height - int(offset.y + size.y) + controls, int(size.x), int(size.y) - controls};
        if (viewport.z <= 0 || viewport.w <= 0) return;
        const glm::vec2 local{(pointer.x - offset.x) / size.x, (pointer.y - offset.y) / size.y};
        renderer->renderExternal([&] {
            glEnable(GL_SCISSOR_TEST); glScissor(viewport.x, viewport.y, viewport.z, viewport.w);
            glDepthMask(GL_TRUE); glClearDepth(1); glClear(GL_DEPTH_BUFFER_BIT);
            creation->draw(viewport, interactive ? local : glm::vec2(-1), interactive && left, interactive && right);
        });
    }
};
CharacterPreview& preview(Rml::ElementDocument& document) {
    auto* element = dynamic_cast<CharacterPreview*>(document.GetElementById("character-preview"));
    if (!element) throw std::runtime_error("Missing character preview element");
    return *element;
}

class ClothingPreview final : public Rml::Element {
public:
    explicit ClothingPreview(const Rml::String& tag) : Rml::Element(tag) {}
protected:
    void OnRender() override {
        auto& stage = preview(*GetOwnerDocument());
        const auto* style = viewer::clothingStyle(GetAttribute<Rml::String>("data-item", ""));
        if (!stage.creation || !stage.renderer || !style) return;
        const auto height = GetContext()->GetDimensions().y;
        const auto bounds = [height](Rml::Element& e) {
            const auto offset = e.GetAbsoluteOffset(Rml::BoxArea::Content);
            const auto size = e.GetBox().GetSize(Rml::BoxArea::Content);
            return glm::ivec4(int(offset.x), height - int(offset.y + size.y), int(size.x), int(size.y));
        };
        // External GL draws must honor the list's clip even on partial rows.
        const auto view = bounds(*this);
        const auto list = bounds(*GetOwnerDocument()->GetElementById("clothes-list"));
        const int bottom = std::max(view.y, list.y), top = std::min(view.y + view.w, list.y + list.w);
        if (top <= bottom || view.z <= 0) return;
        stage.renderer->renderExternal([&] {
            glEnable(GL_SCISSOR_TEST); glScissor(view.x, bottom, view.z, top - bottom);
            glDepthMask(GL_TRUE); glClearDepth(1); glClear(GL_DEPTH_BUFFER_BIT);
            stage.creation->drawGarment(view, *style);
        });
    }
};
}
void registerCharacterPreview() {
    static Rml::ElementInstancerGeneric<CharacterPreview> instancer;
    Rml::Factory::RegisterElementInstancer("character-preview", &instancer);
    static Rml::ElementInstancerGeneric<ClothingPreview> clothing;
    Rml::Factory::RegisterElementInstancer("clothing-preview", &clothing);
}
void bindCharacterPreview(Rml::ElementDocument& document, CharacterCreation& creation, viewer::HudRenderInterface& renderer) {
    auto& element = preview(document); element.creation = &creation; element.renderer = &renderer;
}
void updateCharacterPreview(Rml::ElementDocument& document, glm::vec2 pointer, bool left, bool right, bool interactive) {
    auto& element = preview(document); element.pointer = pointer; element.left = left; element.right = right; element.interactive = interactive;
}
} // namespace multiplayer
