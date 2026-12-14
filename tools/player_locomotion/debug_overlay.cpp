#include "debug_overlay.hpp"

#include "fps_controller.hpp"
#include "player_locomotion.hpp"
#include "shader_program.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

namespace locomotion {
namespace {
using glm::vec2;
using glm::vec3;
using glm::vec4;
constexpr vec2 atlasSize{1024, 384};
constexpr vec4 ink{.04f,.09f,.14f,1}, white{.96f,.99f,1,1}, muted{.68f,.78f,.85f,1};
constexpr vec4 teal{.25f,.94f,.79f,1}, orange{1,.66f,.32f,1};
constexpr vec4 feet[] = {{.47f,.78f,1,1}, {1,.59f,.76f,1}};

std::string value(float v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f", v);
    return text;
}

std::string cycles(const viewer::PlayerCycleMix& mix) {
    const auto clips = [](viewer::PlayerCycleMix::Pair pair) {
        const auto& names = viewer::PlayerCycleMix::names;
        if (pair.weight < .005f) return std::string(names[pair.slow]);
        if (pair.weight > .995f) return std::string(names[pair.fast]);
        return std::string(names[pair.slow]) + "/" + names[pair.fast];
    };
    if (mix.drive < .01f) return "idle";
    if (mix.side < .005f) return clips(mix.longitudinal);
    auto side = clips(mix.lateral) + (mix.mirror ? " R" : " L");
    return mix.side > .995f ? side : clips(mix.longitudinal) + " + " + side;
}

std::string selection(const viewer::PlayerLocomotion& motion, const viewer::FPSState& state) {
    const auto& pose = motion.pose();
    const auto& search = motion.diagnostics();
    if (state.vault) {
        if (state.vault->hanging()) return "Ledge hang";
        return state.vault->climb ? "Climb" : "Vault";
    }
    if (pose.airborne) return "Airborne";
    if (pose.posture > 1) return pose.speed > .05f ? "crawl" : "proneIdle";
    if (pose.posture > 0) {
        const auto mix = motion.cycles();
        if (mix.drive < .05f) return "crouchIdle";
        if (mix.side > .5f) return "crouchSide";
        return mix.longitudinal.slow == viewer::PlayerCycleMix::backStep ? "crouchBack" : "crouchWalk";
    }
    const int turn = motion.turn().degrees;
    if (turn && !motion.playsTurnClip()) return "Turn in place";
    if (turn) return "turn" + std::to_string(std::abs(turn)) + (turn > 0 ? " R" : " L");
    if (search.frame < 0) return cycles(motion.cycles());
    const auto v = search.selected.velocity;
    return cycles(viewer::PlayerCycleMix(glm::length(v), glm::normalize(v)));
}
} // namespace

DebugOverlay::DebugOverlay() {
    // All labels are ASCII. Pack each font in three rows of 32 cells.
    std::vector<unsigned char> pixels(int(atlasSize.x * atlasSize.y));
    pixels[0] = 255; // Solid geometry samples the clamped corner.
    FT_Library library{};
    if (FT_Init_FreeType(&library)) throw std::runtime_error("Cannot initialize FreeType");
    std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> release(library, FT_Done_FreeType);
    const char* names[] = {"IBMPlexSans-Regular.ttf", "IBMPlexMono-Regular.ttf", "IBMPlexSansCondensed-Medium.ttf"};
    const unsigned heights[] = {16, 14, 23};
    for (int i = 0; i < 3; ++i) {
        const auto path = std::filesystem::path(VIEWER_PLAYER_FONT_DIR) / names[i];
        FT_Face face{};
        if (FT_New_Face(library, path.string().c_str(), 0, &face))
            throw std::runtime_error("Cannot load debug font " + path.string());
        std::unique_ptr<FT_FaceRec_, decltype(&FT_Done_Face)> close(face, FT_Done_Face);
        if (FT_Set_Pixel_Sizes(face, 0, heights[i])) throw std::runtime_error("Invalid debug font size");
        for (int ch = 32; ch <= 126; ++ch) {
            if (FT_Load_Char(face, ch, FT_LOAD_RENDER)) throw std::runtime_error("Missing debug glyph");
            const auto& slot = *face->glyph;
            const auto& bitmap = slot.bitmap;
            if (bitmap.width > 30 || bitmap.rows > 38) throw std::runtime_error("Oversize debug glyph");
            const int x = (ch % 32) * 32 + 1, y = (3 * i + (ch - 32) / 32) * 40 + 2;
            for (int row = 0; row < int(bitmap.rows); ++row)
                std::copy_n(bitmap.buffer + row * bitmap.pitch, bitmap.width,
                            pixels.data() + (y + row) * int(atlasSize.x) + x);
            glyphs_[i][ch] = {{x,y}, {bitmap.width,bitmap.rows}, {slot.bitmap_left,-slot.bitmap_top},
                              float(slot.advance.x) / 64};
        }
    }
    const std::filesystem::path shaders(VIEWER_SHADER_DIR);
    program_ = viewer::createShaderProgram(shaders / "player_debug.vert", shaders / "player_debug.frag");
    glGenTextures(1, &atlas_);
    glBindTexture(GL_TEXTURE_2D, atlas_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, int(atlasSize.x), int(atlasSize.y), 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &buffer_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    GLuint index = 0;
    for (auto offset : {offsetof(Vertex, position), offsetof(Vertex, uv), offsetof(Vertex, color)}) {
        glEnableVertexAttribArray(index);
        glVertexAttribPointer(index, index == 2 ? 4 : 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void*>(offset));
        ++index;
    }
}

DebugOverlay::~DebugOverlay() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteTextures(1, &atlas_);
    glDeleteProgram(program_);
}

void DebugOverlay::quad(Point a, Point b, Point c, Point d, Color tint, Point uv, Point extent) {
    const Vertex p{a,uv,tint}, r{c,uv + extent,tint};
    batch_.insert(batch_.end(), {p, {b,uv + Point(extent.x,0),tint}, r, p, r, {d,uv + Point(0,extent.y),tint}});
}

void DebugOverlay::rect(float x, float y, float width, float height, Color tint) {
    quad({x,y}, {x + width,y}, {x + width,y + height}, {x,y + height}, tint);
}

void DebugOverlay::line(Point a, Point b, float width, Color tint) {
    if (glm::distance(a,b) < .01f) return;
    const auto n = (.5f * width) * glm::normalize(Point(a.y - b.y, b.x - a.x));
    quad(a - n, b - n, b + n, a + n, tint);
}

void DebugOverlay::ring(Point center, float radius, Color tint) {
    Point last{1,0};
    for (int i = 1; i <= 24; ++i) {
        const float angle = i * glm::two_pi<float>() / 24;
        const Point next{std::cos(angle), std::sin(angle)};
        quad(center + radius * last, center + radius * next, center + (radius - 2) * next,
             center + (radius - 2) * last, tint);
        last = next;
    }
}

void DebugOverlay::label(float x, float y, std::string_view text, Color tint, Font font) {
    for (unsigned char ch : text) {
        const auto& glyph = glyphs_[font][ch < 128 ? ch : '?'];
        const auto a = Point(x,y) + glyph.offset;
        const auto c = a + glyph.size;
        quad(a, {c.x,a.y}, c, {a.x,c.y}, tint, glyph.origin / atlasSize, glyph.size / atlasSize);
        x += glyph.advance;
    }
}

void DebugOverlay::panel(const viewer::PlayerLocomotion& motion, const viewer::FPSState& state, bool paused) {
    const auto& pose = motion.pose();
    const auto& search = motion.diagnostics();
    const auto& transition = motion.transition();
    const bool active = search.frame >= 0;
    const vec4 divider{.19f,.27f,.34f,1};
    rect(24,24,314,418,{.038f,.082f,.135f,.95f});
    rect(24,24,314,3,paused ? orange : teal);
    label(43,54,"MOTION MATCHING",white,mono);
    label(paused ? 270 : 286,54,paused ? "PAUSED" : "LIVE",paused ? orange : teal,mono);
    rect(43,68,276,1,divider);
    label(43,95,active ? "Selected cycles" : "Current motion",muted);
    label(244,95,active ? "Frame " + std::to_string(search.frame) : "",muted,mono);
    const auto clip = selection(motion, state);
    label(43,123,clip,white,clip.size() > 25 ? regular : heading);
    if (transition.kind != viewer::PlayerTransition::Kind::none) {
        const auto name = std::string(viewer::PlayerTransition::clipName(transition.kind));
        label(43,147,name + (transition.mirrored ? "  (mirror)" : ""),orange,mono);
    } else {
        label(43,147,value(pose.speed) + " m/s    Phase " + value(pose.stridePhase),muted,mono);
    }
    rect(43,165,276,1,divider);
    label(43,192,"Match cost",white);
    label(279,192,active ? value(search.total()) : " --",white,mono);
    const auto row = [&](int y, const char* name, float cost, Color color) {
        label(43,y,name,muted);
        if (active) {
            rect(142,y - 8,113,5,divider);
            rect(142,y - 8,113 * cost / std::max(search.total(), .00001f),5,color);
        }
        label(279,y,active ? value(cost) : " --",white,mono);
    };
    row(220,"Trajectory",search.pathCost,teal);
    row(244,"Pose",search.poseCost,feet[0]);
    row(268,"Phase",search.phaseCost,feet[1]);
    row(292,"Switch",search.switchCost,orange);
    rect(43,310,276,1,divider);
    label(43,337,"Path at 160 and 360 ms",muted);
    rect(43,354,19,3,teal);
    label(71,361,"Predicted",white);
    rect(192,354,19,3,orange);
    label(220,361,"Selected",white);
    const auto status = [&](int i) {
        if (pose.airborne) return "In air";
        return pose.legs[i].planted ? "Planted" : "Swing";
    };
    for (int i = 0; i < 2; ++i) {
        const float x = 43 + 149 * i;
        ring({x + 9,387},7,feet[i]);
        label(x + 28,393,std::string(i ? "R  " : "L  ") + status(i),feet[i]);
    }
    label(43,424,paused ? "F3 Hide   F4 Resume   F5 Step" : "F3 Hide   F4 Pause   F5 Step",muted,mono);
}

void DebugOverlay::markers(const viewer::PlayerLocomotion& motion, const viewer::FPSState& state,
                           const glm::mat4& vp, Point viewport) {
    const auto& pose = motion.pose();
    const auto project = [&](vec3 world, Point& p) {
        const auto v = vp * vec4(world,1);
        if (v.w < .035f) return false;
        p = .5f * viewport * (Point{1,1} + Point(v.x,-v.y) / v.w);
        return true;
    };
    const auto& search = motion.diagnostics();
    if (search.frame >= 0) {
        const float yaw = glm::radians(pose.torsoYaw);
        const vec3 front{std::cos(yaw),0,std::sin(yaw)}, right{-front.z,0,front.x};
        const auto root = state.feet + vec3(0,.035f,0);
        // Draw the same local paths as the cost function, attached to
        // the live root between queries. A wider outline reveals overlaps.
        const auto path = [&](const auto& points, float width, Color tint) {
            Point last;
            if (!project(root, last)) return;
            for (const auto& point : points) {
                Point p;
                if (!project(root + point.x * front + point.y * right, p)) break;
                line(last,p,width + 2,ink);
                line(last,p,width,tint);
                last = p;
            }
            for (const auto& point : points) {
                Point p;
                if (project(root + point.x * front + point.y * right, p))
                    ring(p,width + 3,tint);
            }
        };
        path(search.reference,7,orange);
        path(search.predicted,3,teal);
    }
    for (int i = 0; i < 2; ++i) {
        const auto& leg = pose.legs[i];
        Point from, target;
        if (!project(leg.foot.sole,from) || !project(leg.landing.sole,target)) continue;
        if (!leg.planted) {
            line(from,target,4,ink);
            line(from,target,2,feet[i]);
            ring(from,5,ink);
        }
        ring(target,12,ink);
        ring(target,10,feet[i]);
        ring(target,8,ink);
        if (leg.planted) rect(target.x - 3,target.y - 3,6,6,feet[i]);
    }
}

void DebugOverlay::draw(const viewer::PlayerLocomotion& motion, const viewer::FPSState& state,
                        const glm::mat4& vp, glm::ivec2 size, bool paused) {
    const auto viewport = vec2(size) / std::min({1.f, size.x / 960.f, size.y / 540.f});
    markers(motion, state, vp, viewport);
    panel(motion, state, paused);
    flush(viewport);
}

void DebugOverlay::flush(Point viewport) {
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(program_);
    glUniform2f(glGetUniformLocation(program_, "viewport"), viewport.x, viewport.y);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, batch_.size() * sizeof(Vertex), batch_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch_.size()));
    batch_.clear();
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}
} // namespace locomotion
