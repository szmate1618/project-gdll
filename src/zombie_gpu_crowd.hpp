#pragma once

#include "opengl.hpp"
#include <glm/glm.hpp>
#include <array>
#include <cstddef>
#include <vector>

namespace viewer {
class Renderer;
class Frustum;

// Scoped benchmark for ordinary baked actors. The renderer must outlive the
// trial. RenderOnly deliberately leaves the gameplay pose snapshot untouched.
class ZombieGpuCrowd {
public:
    // UpdateChanged publishes the same poses as PublishPoses and keeps
    // unchanged input records in the previous frame's storage.
    enum class Mode { PublishPoses, RenderOnly, UpdateChanged };
    ZombieGpuCrowd(Renderer& renderer, Mode mode, std::size_t frameCapacity);
    ~ZombieGpuCrowd();
    ZombieGpuCrowd(const ZombieGpuCrowd&) = delete;
    ZombieGpuCrowd& operator=(const ZombieGpuCrowd&) = delete;

    struct Counts {
        std::array<std::size_t, 4> camera{}, shadow{};
        std::size_t draws = 0, triangles = 0;
    };
    // Read every submitted command after the timing block, including empty
    // levels. A GPU-only trial must never wait for counts to choose its draws.
    std::vector<Counts> readCounts() const;
    std::size_t uploadedActors() const { return uploadedActors_; }

private:
    friend class Renderer;
    void prepare(const Frustum& camera, const Frustum* light, glm::vec3 eye, float projectionScale);
    void draw(bool shadow);
    void changed(bool full, const std::vector<std::size_t>* ids);
    void upload();
    void publish();
    void release() noexcept;

    // std430 layout shared with zombie_crowd.comp.
    struct Actor {
        glm::mat4 transform;
        glm::vec4 clip;
        double seconds;
        GLuint source;
        float stains;
    };
    struct Command {
        GLuint indices, instances, firstIndex;
        GLint baseVertex;
        GLuint firstInstance;
    };
    struct Batch {
        GLuint start, count, block;
        std::array<GLuint, 6> commands; // Four camera levels, sun, end.
    };
    enum Buffer { Actors, Masks, Samples, Poses, Instances, Commands, BufferCount };

    Renderer& renderer_;
    Mode mode_;
    std::size_t capacity_, frame_ = 0;
    std::vector<Batch> batches_;
    std::vector<glm::vec2> poses_;
    std::vector<Command> commands_;
    GLuint buffers_[BufferCount]{}, program_ = 0;
    bool fullUpload_ = true;
    std::vector<std::size_t> pending_;
    std::size_t uploadedActors_ = 0;
};
} // namespace viewer
