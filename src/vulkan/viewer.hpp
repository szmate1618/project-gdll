#pragma once

#include "tree_card_split.hpp"
#include "sun_lighting.hpp"

struct GLFWwindow;
namespace viewer {
class CameraRig;
struct ForestLayer;

namespace vulkan {
struct Options {
    bool sceneCulling = true, treeCulling = true, treeCanopyShading = true;
    bool shrubOutlines = false, nearestTrees = true;
    TreeCardShape treeShape = defaultTreeCardShape;
    float billboardDistance = 100, oldForestDistance = 100;
    bool sky = true, haze = true, treeShadows = true, sunReceiverCulling = true;
    unsigned shadowSize = SunLighting::shadowResolution;
    bool coarseTerrain = true, allowSoftware = false;
    bool hidden = false, fixedStep = false, profile = false;
    int frames = 0;
    std::filesystem::path screenshot;
};

int run(GLFWwindow* window, CameraRig& rig, const Model& model, const TreeLayer* trees,
        const ForestLayer* forests, const Options& options);
} // namespace vulkan
} // namespace viewer
