#pragma once

#include "opengl.hpp"

#include <array>
#include <glm/glm.hpp>
#include <string_view>
#include <vector>

namespace viewer {
struct FPSState;
class PlayerLocomotion;
}

namespace locomotion {
// Created lazily within the demo's GL context. One batch for the text,
// cost bars and projected world markers, including in recorded frames.
class DebugOverlay {
public:
    DebugOverlay();
    ~DebugOverlay();
    DebugOverlay(const DebugOverlay&) = delete;
    DebugOverlay& operator=(const DebugOverlay&) = delete;
    void draw(const viewer::PlayerLocomotion& motion, const viewer::FPSState& state,
              const glm::mat4& vp, glm::ivec2 size, bool paused);

    // Both player demos can also queue custom panels in logical pixels.
    using Point = glm::vec2;
    using Color = glm::vec4;
    enum Font { regular, mono, heading };
    void rect(float x, float y, float width, float height, Color tint);
    void line(Point a, Point b, float width, Color tint);
    void ring(Point center, float radius, Color tint);
    void label(float x, float y, std::string_view text, Color tint, Font font = regular);
    void flush(Point viewport);

private:
    struct Vertex { Point position, uv; Color color; };
    struct Glyph { Point origin, size, offset; float advance; };
    std::array<std::array<Glyph, 128>, 3> glyphs_{};
    std::vector<Vertex> batch_;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0, atlas_ = 0;
    void quad(Point a, Point b, Point c, Point d, Color tint, Point uv = {}, Point extent = {});
    void panel(const viewer::PlayerLocomotion& motion, const viewer::FPSState& state, bool paused);
    void markers(const viewer::PlayerLocomotion& motion, const viewer::FPSState& state,
                 const glm::mat4& vp, Point viewport);
};
} // namespace locomotion
