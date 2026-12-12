#pragma once

#include "building_draw_buffer.hpp"
#include "day_night.hpp"
#include "opengl.hpp"
#include "visibility.hpp"
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>

namespace viewer {
class Renderer;

// A camera-only alternate representation of complete distant groups. All
// visibility indexes and source geometry remain owned by the renderer.
class SceneryAtlas {
public:
    explicit SceneryAtlas(const Renderer& renderer);
    ~SceneryAtlas();
    SceneryAtlas(const SceneryAtlas&) = delete;
    SceneryAtlas& operator=(const SceneryAtlas&) = delete;
    void invalidate();
    bool render(Renderer& renderer, glm::vec3 eye, const glm::mat4& view,
                const glm::mat4& projection, const glm::mat4& gpuProjection,
                const DayNightLighting& light, const Atmosphere& atmosphere,
                const std::function<void()>& prepareTown);
    const VisibilitySubset& town() const { return *town_; }
    const VisibilitySubset* trees() const { return trees_ ? &*trees_ : nullptr; }
    const VisibilitySubset& forests() const { return *forests_; }
    const VisibilitySubset* chunks(std::size_t source) const;

private:
    static constexpr int side = 2048, pageSide = 256, pagesAcross = side / pageSide;
    static constexpr int columns = 4, updateLimit = 8, pixelBudget = 131072;
    // The .w components carry proxy distance, minimum inverse depth, inverse
    // depth span and scratch slot respectively. Region is normalized xywh.
    struct Quad { glm::vec4 origin, base, dx, dy, region; };
    struct Tile {
        Quad quad{};
        glm::vec3 ray{}, center{};
        float nearZ = 0, farZ = 0, slope = 0, distance = 0;
        int page = -1, slot = 0;
        std::uint64_t lastSeen = 0;
    };
    struct Source { std::size_t draw; int chunk; };
    struct ForestRange { std::size_t mesh, first, count; };
    struct Group {
        VisibilityBounds bounds;
        std::vector<Source> sources;
        std::vector<BuildingDrawRange> buildings;
        std::vector<std::size_t> trees;
        std::vector<ForestRange> forest;
        int patch = -1;
        std::size_t triangles = 0;
        float detailDistance = 0, priority = 0;
        Tile tile;
        bool usable = false, live = false;
    };
    struct Page {
        int width = 0, height = 0;
        std::vector<int> owners;
    };
    struct Capture {
        glm::mat4 view, projection;
        glm::ivec2 size;
    };
    void groupGeometry(const Renderer& renderer);
    void setLive(int id, bool live);
    void plan(int id, glm::vec3 eye, float focal);
    bool reserve(int id, glm::ivec2 size);
    bool prepare(int id, Capture& capture, glm::vec3 eye, float focal, const glm::mat4& view,
                 const glm::mat4& gpuProjection, int& pixels);
    void drawGroup(Renderer& renderer, const Group& group, const Capture& capture);
    void initialize(const std::filesystem::path& shaders);
    struct Program {
        GLuint id = 0;
        GLint projection = -1, reversed = -1;
    };
    void submit(const Program& program, GLuint texture, const glm::mat4& gpuProjection,
                const std::vector<Quad>& instances);
    std::vector<Group> groups_;
    VisibilityIndex index_;
    std::vector<std::size_t> visible_;
    std::vector<int> dirty_;
    std::optional<VisibilitySubset> town_, trees_, forests_;
    std::map<std::size_t, VisibilitySubset> chunks_;
    std::array<Page, pagesAcross * pagesAcross> pages_;
    std::uint64_t frame_ = 0;
    std::optional<DayNightLighting> light_;
    Atmosphere atmosphere_;
    float wetness_ = 0;
    std::vector<Quad> updates_, quads_;
    GLuint atlas_ = 0, atlasFbo_ = 0, scratch_ = 0, depth_ = 0, scratchFbo_ = 0;
    GLuint vao_ = 0, buffer_ = 0;
    Program pack_, composite_;
    GLint viewLocation_ = -1, eyeLocation_ = -1;
};
} // namespace viewer
