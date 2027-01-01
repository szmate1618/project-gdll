#include "capture.hpp"
#include "gui/hud.hpp"
#include "gui/ui_gl_state.hpp"
#include "reticle_overlay.hpp"
#include "shader_program.hpp"
#include <cstring>

namespace viewer::replay {
namespace {
struct PackState {
    GLint buffer, rowLength, pixels, rows, alignment, swap;
    PackState() {
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &buffer);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_PACK_SKIP_PIXELS, &pixels);
        glGetIntegerv(GL_PACK_SKIP_ROWS, &rows);
        glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_PACK_SWAP_BYTES, &swap);
        glPixelStorei(GL_PACK_SWAP_BYTES, GL_FALSE);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
    }
    ~PackState() {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
        glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_PACK_SKIP_PIXELS, pixels);
        glPixelStorei(GL_PACK_SKIP_ROWS, rows);
        glPixelStorei(GL_PACK_ALIGNMENT, alignment);
        glPixelStorei(GL_PACK_SWAP_BYTES, swap);
    }
};
glm::vec4 fit(const PresentationViewport& viewport, Format output) {
    const auto fit = presentationViewport(viewport.targetWidth, viewport.targetHeight, output.width, output.height);
    return {fit.x, fit.y, fit.width, fit.height};
}
} // namespace

void Capture::Target::bind(int w, int h) {
    if (!framebuffer) glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0,0,w,h);
    if (w == width && h == height) return;
    if (!texture) glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Replay framebuffer unavailable");
    width=w; height=h;
}

Capture::Target::~Target() {
    glDeleteFramebuffers(1,&framebuffer);
    glDeleteTextures(1,&texture);
}
Capture::Slot::~Slot() {
    if (fence) glDeleteSync(fence);
    glDeleteBuffers(1,&buffer);
}

Capture::Capture(const std::filesystem::path& shaders, Format format, bool hud)
    : format_(format), width_(hud ? format.width : format.width/4),
      height_(hud ? format.height : format.height*3/2) {
    UiGlState restore;
    PackState pack;
    packed_.bind(width_,height_);
    for (auto& slot : slots_) {
        glGenBuffers(1, &slot.buffer);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,slot.buffer);
        glBufferData(GL_PIXEL_PACK_BUFFER, width_*height_*4 + sizeof(Overlay::opacity), nullptr, GL_STREAM_READ);
    }
    program_ = createShaderProgram(shaders/"reticle.vert", shaders/(hud ? "replay_hud.frag" : "replay_nv12.frag"));
    glGenVertexArrays(1,&vao_);
    glUseProgram(program_);
    rect_ = glGetUniformLocation(program_, "uRect");
    glUniform1i(glGetUniformLocation(program_, "uScene"),0);
    if (!hud) glUniform1i(glGetUniformLocation(program_, "uHeight"),format.height);
}
Capture::~Capture() {
    glDeleteProgram(program_);
    glDeleteVertexArrays(1,&vao_);
}

void Capture::enqueue(GLuint texture, glm::vec4 rectangle, Sample sample) {
    auto& slot = slots_[(first_+pending_)%slots_.size()];
    packed_.bind(width_,height_);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glUseProgram(program_);
    glUniform4fv(rect_,1,&rectangle.x);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0,0);
    glBindTexture(GL_TEXTURE_2D,texture);
    glDrawArrays(GL_TRIANGLES,0,3);
    PackState pack;
    glBindBuffer(GL_PIXEL_PACK_BUFFER,slot.buffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(0,0,width_,height_,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    slot.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    if (!slot.fence) throw std::runtime_error("Replay GPU fence unavailable");
    slot.sample = std::move(sample);
    ++pending_;
}

HudRecording* Capture::scene(GLuint texture, const PresentationViewport& viewport,
                             std::optional<Reticle> reticle, std::int64_t tick) {
    if (full()) return nullptr;
    UiGlState restore;
    auto state = std::make_shared<Overlay>();
    state->viewport = viewport;
    state->reticle = reticle;
    const auto frame = fit(viewport,format_);
    const float sx = frame.z/viewport.targetWidth, sy = frame.w/viewport.targetHeight;
    enqueue(texture, {frame.x + viewport.x*sx, frame.y + viewport.y*sy, viewport.width*sx, viewport.height*sy},
            {tick,state,{}});
    return &state->hud;
}

void Capture::appendBackdrop() {
    // Keep the 25 smoothed values with the scene, using the same delayed
    // mapping. No texture access or GL context is needed on the writer.
    auto& slot = slots_[(first_+pending_-1)%slots_.size()];
    PackState pack;
    GLint previous;
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
    glBindTexture(GL_TEXTURE_2D,slot.sample.overlay->hud.backdrop.opacity);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,slot.buffer);
    const auto offset = std::size_t(width_)*height_*4;
    glGetTexImage(GL_TEXTURE_2D,0,GL_RED,GL_HALF_FLOAT,reinterpret_cast<void*>(offset));
    glBindTexture(GL_TEXTURE_2D,previous);
    glDeleteSync(slot.fence);
    slot.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    if (!slot.fence) throw std::runtime_error("Replay HUD fence unavailable");
}

void Capture::overlay(const Overlay& frame, Hud& hud, ReticleOverlay& reticle) {
    if (full()) throw std::logic_error("Full replay export queue");
    UiGlState restore;
    const auto& v = frame.viewport;
    native_.bind(v.targetWidth,v.targetHeight);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    constexpr GLfloat blank[4]{};
    glClearBufferfv(GL_COLOR,0,blank);
    if (frame.reticle) {
        glViewport(v.x,v.targetHeight-v.y-v.height,v.width,v.height);
        reticle.draw(frame.reticle->mode,v.width,v.height,frame.reticle->spread,frame.reticle->center);
    }
    hud.replay(frame.hud);
    enqueue(native_.texture, fit(v,format_), {});
}

std::optional<Sample> Capture::poll() {
    if (!pending_) return {};
    auto& slot = slots_[first_];
    const auto result = glClientWaitSync(slot.fence,0,0);
    if (result == GL_TIMEOUT_EXPIRED) return {};
    if (result == GL_WAIT_FAILED) throw std::runtime_error("Replay GPU readback failed");
    auto& pixels = slot.sample.pixels;
    pixels.resize(width_*height_*4);
    GLint previous;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&previous);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,slot.buffer);
    auto* overlay = slot.sample.overlay.get();
    const bool backdrop = overlay && overlay->hud.backdrop.opacity;
    const auto bytes = pixels.size() + (backdrop ? sizeof(overlay->opacity) : 0);
    const auto* src = static_cast<const unsigned char*>(
        glMapBufferRange(GL_PIXEL_PACK_BUFFER,0,GLsizeiptr(bytes),GL_MAP_READ_BIT));
    if (src) {
        std::memcpy(pixels.data(),src,pixels.size());
        if (backdrop) std::memcpy(overlay->opacity.data(),src+pixels.size(),sizeof(overlay->opacity));
    }
    const bool success = src && glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,previous);
    if (!success) throw std::runtime_error("Replay GPU mapping failed");
    glDeleteSync(slot.fence);
    slot.fence = nullptr;
    first_ = (first_+1)%slots_.size();
    --pending_;
    return std::move(slot.sample);
}
} // namespace viewer::replay
