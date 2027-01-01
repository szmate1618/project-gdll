#include "recorder.hpp"
#include "export.hpp"
#include "application_paths.hpp"
#include "gpu_timer.hpp"
#include "gui/hud.hpp"
#include "reticle_overlay.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <iostream>

namespace viewer::replay {
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto recordingNotice = "60s replay   F11 Save   Shift+F11 HUD   F6 Stop";

Format videoSize(const PresentationViewport& v, int fps) {
    // A clip has one fixed canvas. Later window sizes fit inside it.
    const double scale = std::min({1.,1920./v.targetWidth,1080./v.targetHeight});
    return {std::max(16,int(v.targetWidth*scale)/4*4),std::max(16,int(v.targetHeight*scale)/2*2),fps};
}

struct Recording {
    Format format;
    Capture capture;
    Encoder encoder;
    History history;
    Timings timings;
    std::optional<Sample> waiting;
    std::deque<std::shared_ptr<const Overlay>> pending;
    std::shared_ptr<const Overlay> previous;
    Clock::time_point lastFrame{};
    Clock::duration elapsed{};
    std::optional<Clock::time_point> pausedAt;
    std::int64_t cuts = 0;
    std::int64_t sampled = -1, submitted = -1;
    std::int64_t tick = -1;
    bool captured = false;
    double captureMs = 0;

    Recording(Format size, const std::filesystem::path& shaders)
        : format(size), capture(shaders,size,false), encoder(size), history(size.fps) {}

    std::int64_t advance(Clock::time_point now) {
        if (sampled >= 0) {
            // A freeze can precede the first reconnect notification. Count
            // each cut as one whole frame to avoid rounding a 30/60 Hz period.
            const auto delta = pausedAt.value_or(now) - lastFrame;
            if (delta > std::chrono::seconds(1)) ++cuts;
            else elapsed += delta;
        }
        pausedAt.reset();
        lastFrame = now;
        return cuts + std::int64_t(std::chrono::duration<double>(elapsed).count() * format.fps);
    }

    HudRecording* sample(unsigned int scene, const PresentationViewport& v, std::optional<Reticle> reticle,
                         Clock::time_point now) {
        // Track every rendered frame, even when readback is full. A backed-up
        // encoder must still be subject to the queue limits in submit().
        tick = advance(now);
        captured = tick > sampled && !capture.full();
        if (!captured) return nullptr;
        sampled = tick;
        return capture.scene(scene,v,reticle,tick);
    }

    void submit(bool finishing = false) {
        // Keep the oldest readback when the encoder queue is full. Once the GPU slots
        // fill too, sampling skips ticks without losing an accepted frame.
        for (;;) {
            if (!waiting) waiting = capture.poll();
            if (!waiting) return;
            const auto gap = waiting->tick - submitted - 1;
            // Do not queue an unbounded catch-up burst on a stalled encoder.
            if (gap > 60*format.fps || (!finishing && pending.size() > std::size_t(2*format.fps)))
                throw std::runtime_error("Replay encoder fell behind. Try --replay-fps 30.");
            if (!encoder.submit(waiting->pixels,int(gap),finishing)) return;
            pending.insert(pending.end(),std::size_t(gap),previous);
            previous = waiting->overlay;
            pending.push_back(previous);
            submitted = waiting->tick;
            waiting.reset();
        }
    }
};
} // namespace

struct Recorder::Impl {
    Hud& hud;
    ReticleOverlay& reticle;
    std::filesystem::path shaders, directory;
    Options options;
    bool enabled;
    bool captureFailed = false, saved = false, finished = false;
    std::unique_ptr<Recording> recording;
    HudRecording* current = nullptr;
    struct Request { Mode mode; std::size_t end; std::uint64_t lastFrame; };
    std::optional<Request> request;
    std::unique_ptr<Export> job;
    std::string notice;
    Clock::time_point until{};

    Impl(Hud& h, ReticleOverlay& r, const std::filesystem::path& shaderPath,
         Options opts, bool interactive, std::filesystem::path path)
        : hud(h), reticle(r), shaders(shaderPath), directory(std::move(path)), options(opts),
          enabled(opts.enabled.value_or(interactive)) {
        if (enabled && interactive) message(recordingNotice);
    }
    void message(const std::string& text) {
        notice = text;
        until = Clock::now()+std::chrono::seconds(4);
        std::cout << "Replay: " << text << std::endl;
    }
    void stop(const std::string& text, bool failure) {
        enabled = false;
        captureFailed = failure;
        current = nullptr;
        request.reset();
        recording.reset();
        message(text);
    }
    void save(Mode mode) {
        if (!enabled) { message("Replay is off. Press F6 to start."); return; }
        if (job || request) { message("Replay export already in progress"); return; }
        saved = false;
        if (!recording || recording->sampled < 0) { message("No gameplay recorded yet"); return; }
        // Pin the end at the key press even if the encoder is several frames behind.
        request = Request{mode,std::size_t(recording->sampled+1),recording->timings.lastFrame()};
    }
    void startExport() {
        const auto [mode,end,lastFrame] = *request;
        request.reset();
        try {
            auto clip = recording->history.snapshot(mode);
            clip.timings = recording->timings.snapshot(end-clip.frames(),end,lastFrame);
            job = std::make_unique<Export>(std::move(clip),mode,recording->format,shaders,directory);
        } catch (const std::exception& e) { message(e.what()); }
    }
    void collect() {
        auto& stream = *recording;
        if (request && request->end == stream.history.total()) startExport();
        for (auto& packet : stream.encoder.collect()) {
            if (stream.pending.empty()) throw std::runtime_error("Replay frame count mismatch");
            stream.history.push({std::move(packet),std::move(stream.pending.front())});
            stream.pending.pop_front();
            if (request && request->end == stream.history.total()) startExport();
        }
    }
    void updateExport() {
        if (!job) return;
        try {
            const auto result = job->update(hud,reticle);
            if (result.empty()) return;
            saved = true;
            message(result);
        } catch (const std::exception& e) { message(e.what()); }
        job.reset();
    }
    void finish(GpuTimer* timer = nullptr) {
        if (finished) return;
        finished = true;
        if (request && recording) {
            glFinish();
            if (timer) timer->collect();
            recording->submit(true);
            recording->encoder.close();
            collect();
            if (request) throw std::runtime_error("Replay ended before the requested frame");
        }
        recording.reset();
        while (job) {
            updateExport();
            glFlush();
            if (job) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

Recorder::Recorder(Hud& hud, ReticleOverlay& reticle, const std::filesystem::path& shaders,
                   Options options, bool interactive, std::filesystem::path output)
    : impl_(std::make_unique<Impl>(hud,reticle,shaders,options,interactive,
        output.empty() ? userDataDirectory()/"replays" : std::move(output))) {}

Recorder::~Recorder() {
    try { impl_->finish(); }
    catch (const std::exception& e) { std::cerr << "Replay shutdown: " << e.what() << '\n'; }
}

void Recorder::finish(GpuTimer* timer) {
    auto& p = *impl_;
    if (p.finished) return;
    if (p.options.onExit && p.enabled && !busy()) p.save(*p.options.onExit);
    p.finish(timer);
    if (p.options.onExit && (p.captureFailed || (p.enabled && !p.saved)))
        throw std::runtime_error("Could not save replay: " + p.notice);
}

bool Recorder::key(int code, int action, int mods) {
    if (code != GLFW_KEY_F6 && code != GLFW_KEY_F11) return false;
    if (action != GLFW_PRESS) return true;
    auto& p = *impl_;
    if (code == GLFW_KEY_F6) {
        if (p.request) p.message("Finishing replay snapshot");
        else if (p.enabled) p.stop("Replay off. Buffer cleared.",false);
        else {
            p.enabled = true;
            p.captureFailed = false;
            p.message(recordingNotice);
        }
    } else p.save((mods & GLFW_MOD_SHIFT) ? Mode::Combined : Mode::Portable);
    return true;
}

bool Recorder::busy() const { return impl_->request.has_value() || bool(impl_->job); }

void Recorder::pause(Clock::time_point now) {
    auto& recording = impl_->recording;
    if (recording && !recording->pausedAt) recording->pausedAt = now;
}

void Recorder::begin(unsigned int scene, const PresentationViewport& v, std::optional<Reticle> reticle,
                     Clock::time_point now) {
    auto& p = *impl_;
    p.current = nullptr;
    // The sample clock can be supplied by tests. Time the actual foreground
    // replay work separately, including any wait for earlier graphics commands.
    const auto captureStart = Clock::now();
    p.updateExport();
    if (p.enabled && v.width > 0 && v.height > 0) {
        try {
            if (!p.recording) p.recording = std::make_unique<Recording>(videoSize(v,p.options.fps),p.shaders);
            p.collect();
            p.recording->submit();
            p.current = p.recording->sample(scene,v,reticle,now);
            p.recording->captureMs = std::chrono::duration<double,std::milli>(Clock::now()-captureStart).count();
        } catch (const std::exception& e) { p.stop(e.what(),true); }
    }
    if (reticle) p.reticle.draw(reticle->mode,v.width,v.height,reticle->spread,reticle->center);
}

void Recorder::drawHud(HudState& state, int width, int height) {
    auto& p = *impl_;
    if (p.request || p.job) {
        state.replayNotice = "Saving replay";
        if (p.job && p.job->rendersHud())
            state.replayNotice += "   " + std::to_string(p.job->progress()) + "%";
    } else if (Clock::now() < p.until) state.replayNotice = p.notice;
    p.hud.draw(state,width,height,0,0,p.current);
    if (p.current && p.current->backdrop.opacity) {
        try {
            const auto start = Clock::now();
            p.recording->capture.appendBackdrop();
            p.recording->captureMs += std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        } catch (const std::exception& e) { p.stop(e.what(),true); }
    }
    p.current = nullptr;
}

void Recorder::endFrame(FrameTiming timing) {
    if (auto& stream = impl_->recording) {
        // Use the encoded end, not the live clock. An F11 request may still
        // be waiting for readback of its last picture.
        const auto oldest = std::int64_t(stream->history.total()) - 60 * stream->format.fps;
        stream->timings.append(timing,stream->tick,stream->captured,oldest,stream->captureMs);
    }
}

void Recorder::gpuTime(std::uint64_t frame, double milliseconds) {
    if (auto& stream = impl_->recording) stream->timings.gpuTime(frame,milliseconds);
}
} // namespace viewer::replay
