#pragma once

#include "file_fingerprint.hpp"
#include "renderer.hpp"
#include "scenery_occlusion.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace viewer {

// Replay input through the ordinary walking controller. The first two seconds
// settle the world. Each subsequent two-second block has its own GPU boundaries.
class GameplayWalk {
public:
    static constexpr int settle = 120, period = 120, warmup = 24;
    // Both orders visit the same frames. Each timed block has eight groups.
    static constexpr int terrainGroup = 12;
    enum class Trial { Control, ClipOverlay, AdaptiveScenery, EarlyCrowd, CachedTerrain, CacheHud };
    static constexpr std::array<const char*, 6> trials{
        "control", "clip-overlay", "adaptive-scenery", "early-crowd", "cached-terrain", "cache-hud"};
    // Each launch sees all treatments. Across six launches each treatment
    // visits every simulation block once, with balanced preceding treatments.
    static constexpr std::array<const char*, 6> sceneryNames{"off","walls","merged","surfaces","bvh","adaptive"};
    static SceneryStage sceneryAt(int block, int order) {
        return SceneryStage(trialAt(block,order));
    }
    static Trial trialAt(int block, int order) {
        constexpr int sequence[] = {0, 1, 5, 2, 4, 3};
        return Trial((sequence[block % trials.size()] + order) % trials.size());
    }
    explicit GameplayWalk(float yaw) : yaw_(yaw) {}

    void begin(int frame) {
        if (frame < settle || (frame-settle)%period != warmup) return;
        town_ = hidden_ = sun_ = zombies_ = deferred_ = gpuTreeFrames_ = 0;
        cached_ = refreshes_ = captureDraws_ = 0;
        coverage_ = nodes_ = ranges_ = bypasses_ = 0;
        distance_ = 0;
        glFinish();
        start_ = glfwGetTime();
    }

    void input(int frame, Camera& camera, bool& forward, bool& backward) {
        const int elapsed = std::max(0,frame-settle);
        const float phase = elapsed * (6.2831853f / (2*period));
        camera.setOrientation(yaw_ + 24.f*std::sin(phase), -4.f + 3.f*std::sin(2*phase));
        forward = frame >= settle && elapsed/(2*period)%2 == 0;
        backward = frame >= settle && !forward;
    }

    void sample(int frame, int width, int height, bool cacheActive) {
        // The fixed 15 Hz control refreshes at phase 0 and reuses at phase 3.
        // All readbacks precede the timed interval and the HUD.
        const int phase = (frame-settle)%period;
        if (frame < settle || (phase != 0 && !(cacheActive && phase == 3))) return;
        std::string pixels(std::size_t(width)*height*4, '\0');
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        const auto color = dataSha256(pixels);
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,pixels.data());
        std::cout << "WALK_SAMPLE " << frame << ' ' << color << ' ' << dataSha256(pixels) << '\n';
    }

    void finish(int frame, const Renderer& renderer, glm::vec3 eye, bool gpuTrees) {
        const auto position = glm::vec2(eye.x,eye.z);
        const auto traveled = glm::distance(last_,position);
        last_ = position;
        if (frame < settle || (frame-settle)%period < warmup) return;
        distance_ += traveled;
        town_ += renderer.sceneStats().drawCalls;
        deferred_ += renderer.sceneStats().deferredTerrain;
        hidden_ += renderer.sceneStats().horizonBatches;
        sun_ += renderer.sceneStats().sunTrees;
        gpuTreeFrames_ += gpuTrees;
        zombies_ += renderer.zombieVisibleCount();
        const auto& cache = renderer.distantCacheStats();
        cached_ += cache.active;
        refreshes_ += cache.refreshed;
        captureDraws_ += cache.drawCalls;
        coverage_ += cache.covered;
        nodes_ += cache.hiddenNodes;
        ranges_ += cache.hiddenRanges;
        bypasses_ += cache.bypass;
        if ((frame-settle)%period != period-1) return;
        glFinish();
        constexpr double count = period-warmup;
        const double ms = (glfwGetTime()-start_)*1000/count;
        std::ostringstream line;
        line << std::setprecision(9) << "WALK_BLOCK " << (frame-settle)/period << ' ' << ms
             << ' ' << eye.x << ' ' << eye.y << ' ' << eye.z << ' ' << distance_
             << ' ' << town_/count << ' ' << hidden_/count << ' ' << (gpuTreeFrames_ ? -1 : sun_/count) << ' ' << zombies_/count;
        std::cout << line.str() << '\n';
        // Leave the shadow counts on the GPU during timed frames.
        if (gpuTreeFrames_)
            std::cout << "WALK_GPU_TREES " << (frame-settle)/period << ' ' << gpuTreeFrames_ << '\n';
        std::cout << "WALK_TERRAIN " << (frame-settle)/period << ' ' << deferred_ << ' ' << period-warmup << '\n';
        if (coverage_ || bypasses_)
            std::cout << "WALK_OCCLUSION " << (frame-settle)/period << ' ' << coverage_ << ' ' << nodes_
                 << ' ' << ranges_ << ' ' << bypasses_ << '\n';
        if (cached_)
            std::cout << "WALK_CACHE " << (frame-settle)/period << ' ' << renderer.distantSceneDistance()
                      << ' ' << cached_ << ' ' << refreshes_ << ' ' << captureDraws_ << '\n';
    }

private:
    float yaw_;
    glm::vec2 last_{};
    double start_ = 0, distance_ = 0;
    std::size_t town_ = 0, hidden_ = 0, sun_ = 0, zombies_ = 0, deferred_ = 0;
    std::size_t gpuTreeFrames_ = 0;
    std::size_t coverage_ = 0, nodes_ = 0, ranges_ = 0, bypasses_ = 0;
    std::size_t cached_ = 0, refreshes_ = 0, captureDraws_ = 0;
};

} // namespace viewer
