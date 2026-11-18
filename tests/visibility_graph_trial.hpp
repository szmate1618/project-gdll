#pragma once

#include "camera_occlusion.hpp"
#include <filesystem>
#include <memory>

namespace viewer::trial {
// The exported meshes and camera batch IDs belong to this benchmark's map,
// floorplan, and batching configuration. Rebake before changing any of them.
void exportVisibilityGeometry(const Model& scene, const FloorplanLayer& floors,
                              const VisibilityIndex& cameraItems, const std::filesystem::path& mapPath,
                              const std::filesystem::path& path);

class VisibilityGraphTrial final : public CameraOcclusion {
public:
    enum class Kind { Portals, Street };
    VisibilityGraphTrial(const Model& scene, Kind kind, const std::filesystem::path& bake,
                         const VisibilityIndex* cameraItems,const std::filesystem::path& mapPath={});
    ~VisibilityGraphTrial() override;
    const std::optional<OcclusionView>& evaluate(const ModelVisibility&, const FloorplanLayer*,
        glm::vec3, const glm::mat4&, const glm::mat4&, int, int, float) override;
    bool usedProof() const { return usedProof_; }
private:
    struct Data;
    std::unique_ptr<Data> data_;
    Kind kind_;
    std::optional<OcclusionView> result_;
    bool usedProof_ = false;
};
} // namespace viewer::trial
