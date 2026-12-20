#include "zombie_instance_stream.hpp"
#include <GLFW/glfw3.h>
#include <limits>
#include <stdexcept>

namespace viewer {

ZombieInstanceStream::~ZombieInstanceStream() {
    for (auto fence : fences_)
        if (fence) glDeleteSync(fence);
    if (buffer_) glDeleteBuffers(1, &buffer_); // Deleting the store also unmaps it.
}

std::unique_ptr<ZombieInstanceStream> ZombieInstanceStream::create(std::size_t frameBytes) {
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if ((major < 4 || (major == 4 && minor < 4)) && !glfwExtensionSupported("GL_ARB_buffer_storage"))
        return {};
    auto storage = reinterpret_cast<PFNGLBUFFERSTORAGEPROC>(glfwGetProcAddress("glBufferStorage"));
    if (!storage || !frameBytes) return {};
    auto stream = std::unique_ptr<ZombieInstanceStream>(new ZombieInstanceStream);
    if (frameBytes > std::numeric_limits<GLsizeiptr>::max() / stream->fences_.size()) return {};
    stream->frameBytes_ = frameBytes;
    const auto bytes = static_cast<GLsizeiptr>(frameBytes * stream->fences_.size());
    // Selection reads resident pose fields and updates only the changed ones.
    // Coherent writes are visible to subsequent draws without explicit flushes.
    constexpr GLbitfield flags = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    GLint previous = 0;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous);
    glGenBuffers(1, &stream->buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, stream->buffer_);
    storage(GL_ARRAY_BUFFER, bytes, nullptr, flags | GL_CLIENT_STORAGE_BIT);
    auto error = glGetError();
    if (error == GL_NO_ERROR) {
        stream->mapped_ = static_cast<std::byte*>(glMapBufferRange(GL_ARRAY_BUFFER, 0, bytes, flags));
        error = glGetError();
    }
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previous));
    if (error == GL_OUT_OF_MEMORY) return {};
    if (error != GL_NO_ERROR || !stream->mapped_) throw std::runtime_error("Cannot map zombie instance buffer");
    return stream;
}

std::byte* ZombieInstanceStream::beginFrame() {
    if (used_) endFrame(); // A previous render may have thrown during the draw loop.
    auto& fence = fences_[frame_];
    if (fence) {
        const auto result = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, GL_TIMEOUT_IGNORED);
        if (result != GL_CONDITION_SATISFIED && result != GL_ALREADY_SIGNALED)
            throw std::runtime_error("Cannot reuse zombie instance buffer");
        glDeleteSync(fence);
        fence = nullptr;
    }
    return mapped_ + frame_ * frameBytes_;
}

void ZombieInstanceStream::endFrame() {
    if (!used_) return;
    fences_[frame_] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (!fences_[frame_]) throw std::runtime_error("Cannot fence zombie instance buffer");
    frame_ = (frame_ + 1) % fences_.size();
    used_ = false;
}

}
