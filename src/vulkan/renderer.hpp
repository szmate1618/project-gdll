#pragma once

#include "viewer.hpp"
#include <memory>

namespace viewer {
class Camera;

namespace vulkan {
class Renderer {
public:
    Renderer(GLFWwindow* window, const Model& model, const TreeLayer* trees,
             const ForestLayer* forests, const Options& options);
    ~Renderer();
    // A resize can invalidate an acquired image. Only count presented frames.
    bool draw(const Camera& camera, bool capture);
    void finish();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace vulkan
} // namespace viewer
