#include "menu_video.hpp"
#include "gui/hud_render_interface.hpp"
#include <RmlUi/Core.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <algorithm>
#include <iostream>

namespace multiplayer {
void MenuVideo::registerElement() {
    static Rml::ElementInstancerGeneric<MenuVideo> instancer;
    Rml::Factory::RegisterElementInstancer("menu-video", &instancer);
}

void MenuVideo::configure(const std::filesystem::path& directory, viewer::HudRenderInterface& renderer) {
    path_ = directory / "above-town.m1v";
    renderer_ = &renderer;
}

void MenuVideo::stop() {
    movie_.reset();
    texture_.Release();
    handle_ = 0;
    lightning_ = false;
}

void MenuVideo::resize(Rml::Vector2f size) {
    // Same centered cover crop as the still behind the video.
    size_ = size;
    const float scale = std::max(size.x / MenuMovie::width, size.y / MenuMovie::height);
    const Rml::Vector2f half{size.x / (2 * scale * MenuMovie::width), size.y / (2 * scale * MenuMovie::height)};
    const Rml::Vector2f center{.5f, .5f};
    Rml::Mesh mesh;
    Rml::MeshUtilities::GenerateQuad(mesh, {}, size, {255,255,255,255}, center - half, center + half);
    quad_ = GetRenderManager()->MakeGeometry(std::move(mesh));
}

void MenuVideo::OnRender() {
    lightning_ = false;
    const auto size = GetBox().GetSize(Rml::BoxArea::Content);
    if (failed_ || !renderer_ || size.x <= 0 || size.y <= 0) return;
    if (!movie_) {
        try { movie_ = std::make_unique<MenuMovie>(path_); }
        catch (const std::system_error& error) {
            std::cerr << "Cannot start menu decoder: " << error.what() << '\n';
            failed_ = true;
            return;
        }
    }
    const auto update = movie_->advance(Rml::GetSystemInterface()->GetElapsedTime());
    if (update == MenuMovie::Update::Failed) {
        failed_ = true;
        stop();
        return;
    }
    if (movie_->pixels().empty()) return;
    lightning_ = update == MenuMovie::Update::Lightning;
    if (size != size_) resize(size);
    if (!texture_) {
        texture_ = GetRenderManager()->MakeCallbackTexture([this](const Rml::CallbackTextureInterface& target) {
            const auto& pixels = movie_->pixels();
            const Rml::Vector2i dimensions{MenuMovie::width, MenuMovie::height};
            handle_ = renderer_->GenerateTexture({pixels.data(), pixels.size()}, dimensions);
            if (!handle_) return false;
            target.SetTextureHandle(handle_, dimensions);
            return true;
        });
    } else if (handle_ && update != MenuMovie::Update::Waiting) {
        const auto& pixels = movie_->pixels();
        renderer_->updateTexture(handle_, {pixels.data(), pixels.size()}, {MenuMovie::width, MenuMovie::height});
    }
    quad_.Render(GetAbsoluteOffset(Rml::BoxArea::Content), texture_);
}
} // namespace multiplayer
