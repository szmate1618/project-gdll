#pragma once

#include "visibility.hpp"
#include "opengl.hpp"
#include <vector>

namespace viewer {
class Renderer;
enum class TreePass;

// The renderer and its indexed tree records must outlive the selector.
class GpuTrees {
public:
    // Always is the unrestricted comparison used by the GPU benchmarks.
    enum class Mode { Off, DenseForests, Always };
    explicit GpuTrees(Renderer& renderer);
    ~GpuTrees();
    GpuTrees(const GpuTrees&) = delete;
    GpuTrees& operator=(const GpuTrees&) = delete;
    // Restart density hysteresis on a fresh trial, even in the same mode.
    void setMode(Mode mode) {
        mode_ = mode;
        activate(mode == Mode::Always);
    }
    bool active() const;
    // Synchronous. Only inspect the commands outside timed frames.
    void readStats();

private:
    friend class Renderer;
    void beginFrame(bool occluded);
    bool denseForest();
    void activate(bool enabled);
    GLuint commandOffset(TreePass pass) const;
    void prepare(const glm::mat4& projectionView, TreePass pass);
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
    Mode mode_ = Mode::Off;
    std::vector<std::size_t> patches_, nearby_;
    GLuint program_ = 0, buffers_[BufferCount]{};
    std::vector<Block> blocks_;
    std::vector<glm::uvec4> active_;
    std::vector<List> lists_;
    std::vector<Command> commands_;
    GLuint cameraOffset_ = 0;
    bool depthEligible_ = false, sunDrawn_ = false;
};
} // namespace viewer
