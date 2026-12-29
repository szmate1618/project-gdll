#pragma once
#include "model.hpp"
#include <array>
#include <optional>
#include <vector>

namespace multiplayer {
// CPU painting surface. Six independent images avoid shared UVs and filtering
// across unrelated faces. Geometry and brush distances use runtime metres.
class CharacterCanvas {
public:
    using Color = std::array<std::uint8_t, 4>;
    static constexpr int resolution = 256;
    static constexpr int faceCount = 6;
    static constexpr float brushRadius = .045f;
    static constexpr float faceSize = .42f, faceCenter = 1.45f;
    inline static constexpr std::array<std::uint8_t, 4> baseColor{70, 178, 190, 255};
    inline static constexpr std::array<std::uint8_t, 4> paintColor{235, 67, 112, 255};
    inline static constexpr Color faceColor{18, 28, 36, 255};
    struct Surface { glm::vec3 origin, across, down, normal; };
    struct Hit { glm::vec3 position; int face; };
    CharacterCanvas();
    static const std::array<Surface, faceCount>& surfaces();
    static glm::vec3 surfacePoint(int face, glm::vec2 uv);
    static std::optional<Hit> intersect(glm::vec3 origin, glm::vec3 direction);
    // Tint the icon's alpha mask onto the fixed, square front-face location.
    void applyFace(const viewer::ImageData& icon);
    // Replace the face on a flattened RGB upload without changing the saved canvas.
    static void replaceFace(std::vector<std::uint8_t>& rgb, const viewer::ImageData& icon, Color base, Color ink);
    void setBaseColor(Color color);
    void setBrushColor(Color color) { color[3] = 255; brush_ = color; }
    void setFaceColor(Color color);
    Color base() const { return base_; }
    Color brush() const { return brush_; }
    Color ink() const { return ink_; }
    float radius = brushRadius;
    bool eraser = false;
    void clearPaint();
    void reset(); // Clear painting and restore default colors; retain the icon.
    bool paint(glm::vec3 center);
    // Both the box brush and the projected player brush write this same layer.
    bool paintTexel(int face, int x, int y);
    const std::array<viewer::ImageData, faceCount>& images() const { return images_; }
    const std::array<viewer::ImageData, faceCount>& painting() const { return painting_; }
    void restorePainting(const std::array<viewer::ImageData, faceCount>& painting);
private:
    void rebuild(); // Base, icon, then the independent paint layer.
    void stampFace();
    std::array<viewer::ImageData, faceCount> images_;
    std::array<viewer::ImageData, faceCount> painting_;
    std::optional<viewer::ImageData> icon_;
    std::vector<std::uint8_t> unpaintedFront_;
    Color base_ = baseColor, brush_ = paintColor, ink_ = faceColor;
};
}
