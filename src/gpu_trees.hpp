#pragma once

#include "visibility.hpp"
#include "opengl.hpp"
#include <vector>

namespace viewer {
class Renderer;

// Benchmark only. The renderer and its indexed tree records outlive the trial.
class GpuTrees {
public:
    explicit GpuTrees(Renderer& renderer);
    ~GpuTrees();
    GpuTrees(const GpuTrees&) = delete;
    GpuTrees& operator=(const GpuTrees&) = delete;
    void enable(bool enabled);
    // Inspect the commands only after the benchmark's completion fence.
    void readStats();

private:
    friend class Renderer;
    void prepare(const glm::mat4& projectionView, bool shadow);
    void uploadCommands();
    void release() noexcept;
    struct Block {
        VisibilityBounds bounds;
        GLuint first, count, asset;
        std::size_t patch;
    };
    struct List {
        GLuint firstBlock, blocks, firstCommand, commandCount;
    };
    struct Command {
        GLuint indices, instances, firstIndex;
        GLint baseVertex;
        GLuint firstInstance;
    };
    enum Buffer { Records, Blocks, Lists, Counts, Selections, Ids, Commands, Totals, BufferCount };

    Renderer& r_;
    GLuint program_ = 0, buffers_[BufferCount]{};
    std::vector<Block> blocks_;
    std::vector<glm::uvec4> active_;
    std::vector<List> lists_;
    std::vector<Command> commands_;
    GLuint cameraOffset_ = 0;
    bool depthEligible_ = false;
};
} // namespace viewer
