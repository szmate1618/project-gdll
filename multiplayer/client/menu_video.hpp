#pragma once

#include "menu_movie.hpp"
#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include <memory>

namespace viewer { class HudRenderInterface; }
namespace multiplayer {
class MenuVideo final : public Rml::Element {
public:
    using Rml::Element::Element;
    static void registerElement();
    void configure(const std::filesystem::path& directory, viewer::HudRenderInterface& renderer);
    void stop();
    bool lightning() const { return lightning_; }

private:
    void OnRender() override;
    void resize(Rml::Vector2f size);
    std::filesystem::path path_;
    viewer::HudRenderInterface* renderer_ = nullptr;
    std::unique_ptr<MenuMovie> movie_;
    Rml::Geometry quad_;
    Rml::Vector2f size_;
    Rml::CallbackTexture texture_;
    Rml::TextureHandle handle_ = 0; // Owned by texture_.
    bool lightning_ = false, failed_ = false;
};
} // namespace multiplayer
