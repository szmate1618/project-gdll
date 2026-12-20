#pragma once

#include "opengl.hpp"
#include <glm/glm.hpp>
#include <vector>

namespace viewer {
class Renderer;
struct BuildingDrawRange;

// Benchmark only. Keep the CPU's material and source order, but allow GPU
// depth tests to omit individual roofs and walls inside each packed cell.
class GpuBuildings {
public:
    explicit GpuBuildings(Renderer& renderer);
    ~GpuBuildings();
    GpuBuildings(const GpuBuildings&) = delete;
    GpuBuildings& operator=(const GpuBuildings&) = delete;
    void enable(bool enabled);
    struct Stats { unsigned tested = 0, outside = 0, hidden = 0, trianglesSkipped = 0; };
    Stats readStats() const;

private:
    friend class Renderer;
    struct Span { GLuint first, count; };
    struct Item { const BuildingDrawRange* range; std::size_t source; };
    void begin(const glm::mat4& projectionView);
    void queue(const BuildingDrawRange& range, Span span);
    std::size_t finish();
    void release() noexcept;

    Renderer& r_;
    GLuint tilesProgram_ = 0, cullProgram_ = 0, depth_ = 0;
    enum Buffer { Members, Cells, Tiles, Commands, Totals, BufferCount };
    GLuint buffers_[BufferCount]{};
    std::vector<Span> fixed_, walls_;
    std::vector<glm::uvec4> cells_;
    std::vector<Item> items_;
    glm::mat4 projectionView_{1};
    GLuint count_ = 0;
    bool collecting_ = false;
};
} // namespace viewer
