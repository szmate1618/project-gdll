#pragma once

#include "opengl.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace viewer {

// The fixed population gives each model the same slice of every frame.
// Only the ordinary camera list at the lowest mesh detail uses this buffer.
class ZombieInstanceStream {
public:
    static std::unique_ptr<ZombieInstanceStream> create(std::size_t frameBytes);
    ~ZombieInstanceStream();
    ZombieInstanceStream(const ZombieInstanceStream&) = delete;
    ZombieInstanceStream& operator=(const ZombieInstanceStream&) = delete;

    // Wait only for completion of this segment's previous use.
    std::byte* beginFrame();
    std::uint8_t frameBit() const { return std::uint8_t(1u << frame_); }
    std::size_t offset(const std::byte* address) const { return std::size_t(address - mapped_); }
    GLuint bufferForDraw() { used_ = true; return buffer_; }
    void endFrame();

private:
    ZombieInstanceStream() = default;
    std::array<GLsync, 3> fences_{};
    GLuint buffer_ = 0;
    std::byte* mapped_ = nullptr;
    std::size_t frame_ = 0, frameBytes_ = 0;
    bool used_ = false;
};
}
