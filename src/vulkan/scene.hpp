#pragma once

#include "viewer.hpp"
#include "camera.hpp"
#include "forest_tree_visibility.hpp"
#include "forest_visibility.hpp"
#include "model_visibility.hpp"
#include "tree_canopy.hpp"

namespace viewer::vulkan {

// Mesh data is uploaded once. Draws select ranges of the common index buffer
// and consecutive records of a per-frame instance buffer.
struct Instance {
    glm::mat4 transform{1};
    glm::vec4 color{1};
    glm::vec4 material{0}; // alpha cutoff, surface class, unlit, wall finish
    TreeCanopyShade shade;
};

enum class Pass { Opaque, Terrain, Blend };
struct Draw {
    Pass pass;
    std::uint32_t image, firstIndex, indexCount, firstInstance, instanceCount;
    float distanceSquared;
};
struct View {
    std::vector<Instance> instances;
    std::vector<Draw> draws;
    std::size_t visibleTrees = 0;
};

struct Geometry {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    // The white fallback occupies slot zero. Pixels are owned by the source models.
    struct Image { const ImageData* data; bool tree; };
    std::vector<Image> images{{nullptr, false}};
    bool terrain = false;
};

class Scene {
public:
    Scene(Geometry& geometry, const Model& model, const TreeLayer* trees,
          const ForestLayer* forests, const Options& options);
    void prepare(const Camera& camera, float aspect, const glm::mat4& light,
                 View& cameraView, View& shadowView);

private:
    struct Mesh {
        Instance instance;
        TreeCardRanges ranges;
        std::uint32_t image;
        Pass pass;
    };
    struct Asset {
        std::vector<Mesh> meshes;
        std::optional<TreeBillboardLayout> billboard;
        TreeCardShape shape = TreeCardShape::Original;
        std::array<std::vector<std::size_t>, 3> visible;
    };
    std::vector<Mesh> append(Geometry& geometry, const Model& model, const TreeAsset* asset = nullptr);
    void collect(View& output, const glm::mat4& clip, const Camera& camera,
                 const glm::mat4& projection, bool shadow);

    const Options& options_;
    const TreeLayer* trees_;
    const ForestLayer* forests_;
    ModelVisibility townVisibility_;
    VisibilityIndex volumeVisibility_;
    ForestTreeVisibility treeVisibility_;
    OldForestVisibility oldForests_;
    std::optional<HorizontalVisibilityRange> range_;
    std::vector<Mesh> town_, volumes_;
    std::vector<Asset> assets_;
    std::vector<TreeCanopyShade> shade_;
    std::vector<bool> detailed_;
    std::vector<std::size_t> visible_;
};
} // namespace viewer::vulkan
