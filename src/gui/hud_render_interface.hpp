#pragma once

#include <functional>
#include <array>
#include <unordered_map>

#include "opengl.hpp"
#include "minimap.hpp"
#include <filesystem>
#include <memory>
#include <RmlUi/Core/RenderInterface.h>

namespace Rml { class Context; }

namespace viewer {
class MinimapRoadRenderer;
struct ImageData;
struct HudRecording;
struct HudMapData;
struct HudTexture;
class HudBackdrop;

// RmlUi backend for flat geometry, text and PNG icons, with rectangular clipping.
// File textures are owned; the minimap borrows the scene's terrain texture.
class HudRenderInterface final : public Rml::RenderInterface {
public:
    explicit HudRenderInterface(const std::filesystem::path& shaderDirectory);
    ~HudRenderInterface() override;
    // underlay runs after final layout, before document geometry is drawn.
    void render(Rml::Context& context, int width, int height, const std::function<void()>& afterLayout = {},
                const std::function<void()>& underlay = {});
    void record(HudRecording* target) { recording_ = target; }
    void replay(const HudRecording& state, HudBackdrop* backdrop);
    // Native RmlUi elements may draw 3D content in document order. Restore the
    // complete backend state so later UI, including modal dialogs, stays on top.
    void renderExternal(const std::function<void()>& draw);
    void setItemPreviewLoader(std::function<const ImageData*(const std::string&)> loader) { previewImage_ = std::move(loader); }
    void setMinimap(const MinimapSource& source, GLuint texture);
    void setMinimapRoads(const Model& model);
    void clearMinimap(); // Release scene data before the borrowed terrain texture is destroyed.
    void setMinimapPosition(glm::vec2 position) { minimapPosition_ = position; }
    void drawMinimap(Rml::Vector2f offset, Rml::Vector2f size, bool cacheRoads = false);
    void drawSatelliteMap(Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 uvOrigin, glm::vec2 uvExtent);
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                               Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> pixels, Rml::Vector2i dimensions) override;
    // Replace a same-size RGBA8 frame during render(), under the UI's GL state guard.
    void updateTexture(Rml::TextureHandle texture, Rml::Span<const Rml::byte> pixels, Rml::Vector2i dimensions);
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void SetTransform(const Rml::Matrix4f* transform) override;
private:
    void setup(int width, int height);
    void recordMap(bool minimap, Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 origin, glm::vec2 extent,
                   bool cachedRoads = false);
    void drawMinimapAt(Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 position,
                       bool cacheRoads, const glm::vec2* recordedCenter);
    void drawSatelliteImage(Rml::Vector2f offset, Rml::Vector2f size, glm::vec2 origin,
                            glm::vec2 uvX, glm::vec2 uvY, float contrast);
    HudRecording* recording_ = nullptr;
    std::array<int, 4> clip_{};
    bool clipping_ = false;
    std::unordered_map<GLuint, std::shared_ptr<HudTexture>> textures_;
    GLuint program_ = 0;
    std::function<const ImageData*(const std::string&)> previewImage_;
    GLint viewportLocation_ = -1, translationLocation_ = -1, texturedLocation_ = -1, transformLocation_ = -1;
    int width_ = 0, height_ = 0;
    MinimapSource minimap_;
    glm::vec2 minimapPosition_{0};
    GLuint minimapTexture_ = 0, minimapSampler_ = 0; // Texture is borrowed; sampler is owned.
    Rml::CompiledGeometryHandle minimapQuad_ = 0;
    GLint minimapLocation_ = -1, minimapSizeLocation_ = -1;
    GLint minimapOriginLocation_ = -1, minimapXLocation_ = -1, minimapYLocation_ = -1;
    GLint roadsLocation_ = -1, centerLocation_ = -1, spanLocation_ = -1;
    GLint roadOverlayLocation_ = -1;
    GLint mapContrastLocation_ = -1;
    std::unique_ptr<MinimapRoadRenderer> roads_;
    std::shared_ptr<const HudMapData> mapData_;
    glm::ivec2 roadSize_{0};
    glm::vec2 roadCenter_{0};
    GLuint roadOverlay_ = 0;
};

} // namespace viewer
