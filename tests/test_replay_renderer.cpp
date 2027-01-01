#include "inventory_fixture.hpp"
#include "minimap_fixture.hpp"
#include "gui/hud.hpp"
#include "replay/recorder.hpp"
#include "reticle_overlay.hpp"
#include <GLFW/glfw3.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include <zstd.h>

namespace {
using namespace viewer;
using replay::Mode;
using namespace std::chrono_literals;
constexpr int width = 320, height = 180;
const std::filesystem::path root(VIEWER_ROOT);

void run(Hud& hud, ReticleOverlay& reticle, GLuint texture, const std::filesystem::path& output,
         Mode mode, int mods = 0) {
    replay::Options options;
    options.setRate("30");
    if (mode == Mode::Clean) options.saveOnExit("clean");
    if (mode == Mode::Layers) options.saveOnExit("layers");
    replay::Recorder recorder(hud,reticle,root/"shaders",options,false,output);
    const auto press = [&](int key){ recorder.key(key,GLFW_PRESS,mods); };
    if (!options.onExit) {
        press(GLFW_KEY_F11);
        if (recorder.busy()) throw std::runtime_error("Saved before recording started");
        press(GLFW_KEY_F6);
    }
    auto start = std::chrono::steady_clock::now();
    std::uint64_t number = 0;
    const auto at = [&](int tick) { return start + tick * 33333334ns; };
    const auto frame = [&](int tick) {
        // Red lead-in, green first displayed frame, blue final scene with a scope.
        const bool scope = tick >= 1797;
        glClearColor(float(tick<17),float(tick>=17 && !scope),float(scope),1);
        glClear(GL_COLOR_BUFFER_BIT);
        HudState state;
        state.seconds = double(tick)/30;
        if (mode == Mode::Portable) {
            if (tick >= 1796) state.position.x = 24;
            if (tick == 1798) state.screen = HudScreen::Map;
        }
        std::optional<replay::Reticle> sight;
        if (scope) sight = replay::Reticle{Camera::ViewMode::zoom10,0};
        recorder.begin(texture,presentationViewport(width,height,width,height),sight,at(tick));
        recorder.drawHud(state,width,height);
        glFinish();
        recorder.endFrame({++number,20,2,1,6,0,10});
        if (number>1) recorder.gpuTime(number-1,4.5);
        if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("GL error during replay");
    };
    if (mode == Mode::Layers) {
        frame(0);
        // A minimized interval longer than the whole replay buffer must
        // neither evict the opening frames nor overflow the encoder queue.
        recorder.pause(at(16));
        recorder.pause(start + 70s);
        start += 90s;
        frame(16);
        frame(17);
        // Advance the sample clock faster than real time with intentional
        // gaps, leaving time for the pipe to encode each short burst.
        std::this_thread::sleep_for(200ms);
        for (int i=22; i<=1812; i+=5) {
            frame(i);
            std::this_thread::sleep_for(8ms);
        }
        frame(1816);
    } else if (mode == Mode::Clean) {
        frame(1796);
        start += 1s;
        frame(1796); // Exactly one second still advances 30 ticks.
        // A short, explicit wait preserves 100 ms of play before the pause.
        recorder.pause(at(1796) + 100ms);
        start += 600ms;
        frame(1796);
        // Just short of the next 30 Hz sample. Rounding the duration of a
        // cut up to whole nanoseconds here would insert an extra frame.
        start += 33333333ns;
        frame(1796);
        start += 1s;
        frame(1797); // One second plus a frame cuts directly to the new scene.
        // The first reconnect notification arrives after a long process freeze.
        start += 90s;
        recorder.pause(at(1797));
        start += 250ms;
        frame(1798);
    } else if (mode == Mode::Portable) {
        frame(1793);
        frame(1796);
        frame(1797);
        frame(1798);
    } else {
        frame(1797);
        frame(1800);
    }
    if (options.onExit) {
        recorder.finish();
        return;
    }
    recorder.key(GLFW_KEY_F11,GLFW_REPEAT,mods);
    if (recorder.busy()) throw std::runtime_error("Key repeat started an export");
    press(GLFW_KEY_F11);
    if (!recorder.busy()) throw std::runtime_error("Save hotkey ignored");
    press(GLFW_KEY_F11);
    // Keep playing past the snapshot. The export should exclude these frames
    // and finish on session shutdown even if the encoder hasn't caught up.
    for (int i=0;i<6;++i) frame(1817+i);
    if (mode == Mode::Portable) {
        // Also complete an export during live rendering. Reuse the same
        // sample time to exercise polling at a higher display frame rate.
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (recorder.busy() && std::chrono::steady_clock::now() < deadline) {
            frame(1822);
            std::this_thread::sleep_for(2ms);
        }
        if (recorder.busy()) throw std::runtime_error("Live export did not finish");
        press(GLFW_KEY_F6);
        press(GLFW_KEY_F11);
        if (recorder.busy()) throw std::runtime_error("F6 failed to stop recording");
    }
}

void check(const std::filesystem::path& output) {
    initializeOpenGL();
    auto inventory = inventory_fixture::crowdedBackpack(root);
    Hud hud(root/"ui", inventory, VIEWER_WEAPON_ASSETS);
    ReticleOverlay reticle(root/"shaders");
    GLuint target, texture;
    glGenFramebuffers(1,&target);
    glBindFramebuffer(GL_FRAMEBUFFER,target);
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    glViewport(0,0,width,height);
    run(hud,reticle,texture,output/"clean",Mode::Clean);
    run(hud,reticle,texture,output/"layers",Mode::Layers);
    run(hud,reticle,texture,output/"combined",Mode::Combined,GLFW_MOD_SHIFT);
    run(hud,reticle,texture,output/"combined-ctrl",Mode::Combined,GLFW_MOD_SHIFT | GLFW_MOD_CONTROL);
    GLuint satellite;
    glGenTextures(1,&satellite);
    glBindTexture(GL_TEXTURE_2D,satellite);
    {
        const auto map = minimapRoadFixture();
        glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,4,4,0,GL_RGBA,GL_UNSIGNED_BYTE,map.images[0].rgba.data());
        hud.setMinimap(findMinimapSource(map).value(),satellite);
        hud.setMinimapRoads(map);
        hud.setGameplayCaching(true);
    }
    run(hud,reticle,texture,output/"portable",Mode::Portable);
    run(hud,reticle,texture,output/"portable-ctrl",Mode::Portable,GLFW_MOD_CONTROL);
    glDeleteTextures(1,&satellite);
    glDeleteFramebuffers(1,&target);
    glDeleteTextures(1,&texture);
    if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("GL error during export");
}

// Use the linked decoder so the independent format test needs no external
// zstd installation. The entire synthetic clip fits comfortably in 8 MiB.
void unpack(const std::filesystem::path& output) {
    const auto folder = std::filesystem::directory_iterator(output/"portable")->path();
    const auto path = folder/"hud.zst";
    std::vector<char> compressed(std::filesystem::file_size(path)), raw(8*1024*1024);
    std::ifstream(path,std::ios::binary).read(compressed.data(),std::streamsize(compressed.size()));
    const auto size = ZSTD_decompress(raw.data(),raw.size(),compressed.data(),compressed.size());
    if (ZSTD_isError(size)) throw std::runtime_error(ZSTD_getErrorName(size));
    std::ofstream(output/"portable.raw",std::ios::binary).write(raw.data(),std::streamsize(size));
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(width,height,"Replay test",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int status=0;
    try { check(argv[1]); }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; status=1; }
    glfwDestroyWindow(window);
    glfwTerminate();
    if (!status) {
        try { unpack(argv[1]); }
        catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; status=1; }
    }
    return status;
}
