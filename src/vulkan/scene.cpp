#include "scene.hpp"

#include "tree_color.hpp"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace viewer::vulkan {
namespace {
using Index = std::uint32_t;
Index indexOf(std::size_t n) {
    if (n > std::numeric_limits<Index>::max()) throw std::runtime_error("Vulkan scene exceeds 32-bit draw limits");
    return static_cast<Index>(n);
}

// Match the tree card convention. Upright cards turn around the root and
// overhead cards turn around the center of the selected canopy mesh.
glm::mat4 billboard(glm::mat4 world, glm::vec3 root, glm::vec3 pivot, glm::vec3 eye,
                    TreeBillboardMode mode) {
    const bool side = mode == TreeBillboardMode::Side;
    const auto center = side ? root : glm::vec3(world * glm::vec4(pivot, 1));
    auto from = side ? glm::cross(glm::vec3(world[0]), glm::vec3(world[1]))
                     : glm::cross(glm::vec3(world[2]), glm::vec3(world[0]));
    auto to = eye - center;
    if (side) from.y = to.y = 0;
    if (glm::dot(to,to) < 1e-12f || glm::dot(from,from) < 1e-12f) return world;
    const auto rotation = side
        ? glm::angleAxis(std::atan2(glm::cross(from,to).y, glm::dot(from,to)), glm::vec3(0,1,0))
        : glm::quat(glm::normalize(from), glm::normalize(to));
    for (int i = 0; i < 3; ++i) world[i] = glm::vec4(rotation * glm::vec3(world[i]), 0);
    world[3] = glm::vec4(center + rotation * (glm::vec3(world[3]) - center), 1);
    return world;
}
} // namespace

std::vector<Scene::Mesh> Scene::append(Geometry& geometry, const Model& model, const TreeAsset* asset) {
    const Index imageBase = indexOf(geometry.images.size());
    for (const auto& image : model.images) geometry.images.push_back({&image, asset != nullptr});
    const bool fit = asset && asset->matchCanopyColor && treeBillboardLayout(model);
    const bool shrub = asset && model.draws.size() == 1 && model.draws.front().name == "forest_shrub";
    std::vector<TreeCardRanges> ranges;
    for (const auto& mesh : model.primitives) {
        const Index base = indexOf(geometry.vertices.size());
        const Index first = indexOf(geometry.indices.size());
        const TreeCardRange full{0, indexOf(mesh.indices.size())};
        TreeCardRanges cards{full,full,full,full};
        Primitive fitted;
        if (fit || shrub) {
            fitted = mesh;
            cards = fit ? prepareTreeCard(model, fitted, asset->id == "pine") : prepareShrubCards(model, fitted);
        }
        const auto& source = fit || shrub ? fitted : mesh;
        indexOf(geometry.vertices.size() + source.vertices.size());
        indexOf(geometry.indices.size() + source.indices.size());
        geometry.vertices.insert(geometry.vertices.end(), source.vertices.begin(), source.vertices.end());
        for (auto v : source.indices) geometry.indices.push_back(base + v);
        for (auto* range : {&cards.original, &cards.split, &cards.rectangle, &cards.outline})
            range->first += first;
        ranges.push_back(cards);
    }

    auto materials = model.materials;
    if (asset && asset->matchCanopyColor && forests_ &&
        forests_->volumes.materials.size() > ForestLayer::canopyMaterialIndex) {
        const auto& volumes = forests_->volumes;
        if (const auto color = visibleTextureColor(volumes, volumes.materials[ForestLayer::canopyMaterialIndex]))
            materials = matchTreeTextureColors(model, *color);
    }
    std::vector<Mesh> meshes;
    meshes.reserve(model.draws.size());
    const Material fallback;
    for (const auto& draw : model.draws) {
        const auto id = model.primitives.at(draw.primitive).material;
        const auto& material = id < 0 ? fallback : materials.at(id);
        Index image = 0;
        if (material.baseColorTexture >= 0) {
            const int source = model.textures.at(material.baseColorTexture).image;
            if (source >= 0) image = imageBase + indexOf(source);
        }
        const bool terrain = draw.name.rfind("terrain", 0) == 0;
        const bool water = draw.name.rfind("water_surface_", 0) == 0;
        geometry.terrain |= terrain;
        const auto pass = terrain ? Pass::Terrain : material.alphaMode == "BLEND" ? Pass::Blend : Pass::Opaque;
        Instance instance;
        instance.transform = draw.transform;
        instance.color = material.baseColor;
        instance.material = {material.alphaMode == "MASK" ? material.alphaCutoff : 0.f,
                             asset ? 2.f : terrain ? 1.f : water ? 3.f : 0.f,
                             material.unlit ? 1.f : 0.f, float(material.wallFinish)};
        meshes.push_back({instance, ranges.at(draw.primitive), image, pass});
    }
    return meshes;
}

Scene::Scene(Geometry& geometry, const Model& model, const TreeLayer* trees,
             const ForestLayer* forests, const Options& options)
    : options_(options), trees_(trees), forests_(forests), townVisibility_(model) {
    town_ = append(geometry, model);
    if (forests) {
        volumes_ = append(geometry, forests->volumes);
        std::vector<VisibilityBounds> bounds;
        for (const auto& patch : forests->patches) bounds.push_back(patch.bounds);
        volumeVisibility_ = VisibilityIndex(bounds);
        oldForests_ = OldForestVisibility(forests->patches);
        detailed_.resize(forests->patches.size());
    }
    if (!trees) return;
    if (options.treeCanopyShading) shade_ = estimateTreeCanopyShade(trees->instances);
    for (const auto& tree : trees->assets) {
        Asset asset;
        asset.meshes = append(geometry, tree.model, &tree);
        asset.billboard = treeBillboardLayout(tree.model);
        const bool shrub = tree.model.draws.size() == 1 && tree.model.draws.front().name == "forest_shrub";
        asset.shape = shrub && !options.shrubOutlines ? TreeCardShape::Original : options.treeShape;
        assets_.push_back(std::move(asset));
    }
    std::vector<VisibilityBounds> bounds;
    bounds.reserve(trees->instances.size());
    for (const auto& tree : trees->instances) {
        const auto& layout = assets_.at(tree.asset).billboard;
        bounds.push_back(layout ? treeBillboardBounds(tree, trees->assets[tree.asset].model, *layout)
                                : VisibilityBounds{tree.boundsMin, tree.boundsMax});
    }
    const std::vector<ForestPatch> empty;
    treeVisibility_ = ForestTreeVisibility(trees->instances, forests ? forests->patches : empty, bounds);
}

void Scene::prepare(const Camera& camera, float aspect, const glm::mat4& light,
                    View& cameraView, View& shadowView) {
    const bool scoped = camera.viewMode() != Camera::ViewMode::original;
    range_ = !scoped && options_.oldForestDistance > 0 && forests_
        ? oldForests_.rangeAt(camera.position()) : std::nullopt;
    if (range_) range_->radius = options_.oldForestDistance;
    for (std::size_t i = 0; i < detailed_.size(); ++i)
        detailed_[i] = forestUsesTrees(forests_->patches[i], camera.position(), scoped, forests_->detailDistance);
    // The CPU frustum uses [-1,1] clip depth even with reversed camera depth on the GPU.
    const auto projection = camera.projection(aspect);
    collect(cameraView, projection * camera.view(), camera, projection, false);
    if (options_.shadowSize) collect(shadowView, light, camera, projection, true);
}

void Scene::collect(View& output, const glm::mat4& clip, const Camera& camera,
                    const glm::mat4& projection, bool shadow) {
    output.draws.clear();
    output.instances.clear();
    output.visibleTrees = 0;
    const auto* range = range_ ? &*range_ : nullptr;
    auto add = [&](const Mesh& mesh, glm::vec3 center) {
        if (shadow && mesh.pass != Pass::Opaque) return;
        const auto delta = center - camera.position();
        const auto indices = mesh.ranges.original;
        output.draws.push_back({mesh.pass, mesh.image, indices.first, indices.count,
                               indexOf(output.instances.size()), 1, glm::dot(delta,delta)});
        output.instances.push_back(mesh.instance);
    };
    townVisibility_.query(clip, visible_, range, shadow || options_.sceneCulling);
    townVisibility_.filterDetails(camera.position(), projection, visible_);
    for (const auto id : visible_) {
        const auto& box = townVisibility_.drawBounds(id);
        add(town_[id], (box.minimum + box.maximum) * .5f);
    }
    const bool cull = shadow || options_.treeCulling;
    if (forests_ && (!shadow || options_.treeShadows)) {
        volumeVisibility_.query(clip, visible_, range, cull);
        for (const auto id : visible_) {
            if (detailed_[id]) continue;
            const auto& patch = forests_->patches[id];
            for (std::size_t i = 0; i < patch.drawCount; ++i)
                add(volumes_.at(patch.firstDraw+i), (patch.bounds.minimum + patch.bounds.maximum) * .5f);
        }
    }
    if (trees_ && (!shadow || options_.treeShadows)) {
        treeVisibility_.query(clip, detailed_, cull, visible_, range);
        output.visibleTrees = visible_.size();
        for (auto& asset : assets_) for (auto& group : asset.visible) group.clear();
        for (const auto id : visible_) {
            const auto& tree = trees_->instances[id];
            auto& asset = assets_[tree.asset];
            const auto mode = asset.billboard && !shadow && camera.viewMode() == Camera::ViewMode::original
                ? treeBillboardMode(glm::vec3(tree.transform[3]), camera.position(), options_.billboardDistance)
                : TreeBillboardMode::Full;
            asset.visible[static_cast<std::size_t>(mode)].push_back(id);
        }
        for (const auto& asset : assets_) for (std::size_t level = 0; level < asset.visible.size(); ++level) {
            const auto& group = asset.visible[level];
            if (group.empty()) continue;
            const auto mode = static_cast<TreeBillboardMode>(level);
            for (std::size_t i = 0; i < asset.meshes.size(); ++i) {
                if (mode == TreeBillboardMode::Side && i != asset.billboard->sideDraw) continue;
                if (mode == TreeBillboardMode::Top && i != asset.billboard->topDraw) continue;
                const auto& mesh = asset.meshes[i];
                const auto indices = mesh.ranges.select(asset.shape, mode);
                output.draws.push_back({mesh.pass, mesh.image, indices.first, indices.count,
                                        indexOf(output.instances.size()), indexOf(group.size()), 0});
                for (auto id : group) {
                    const auto& root = trees_->instances[id].transform;
                    auto instance = mesh.instance;
                    instance.transform = root * instance.transform;
                    if (mode != TreeBillboardMode::Full)
                        instance.transform = billboard(instance.transform, glm::vec3(root[3]),
                                                       asset.billboard->topPivot, camera.position(), mode);
                    if (!shade_.empty()) instance.shade = shade_[id];
                    output.instances.push_back(instance);
                }
            }
        }
    }
    std::stable_sort(output.draws.begin(), output.draws.end(), [](const Draw& a, const Draw& b) {
        if (a.pass == Pass::Blend && b.pass == Pass::Blend) return a.distanceSquared > b.distanceSquared;
        return std::tie(a.pass, a.image) < std::tie(b.pass, b.image);
    });
}
} // namespace viewer::vulkan
