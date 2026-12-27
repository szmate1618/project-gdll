#include "renderer.hpp"
#include "affine_transform.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_paint.hpp"
#include "vehicle_patch_renderer.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
void Renderer::resetVehicleVisibility() {
    if (vehiclePatches_) vehiclePatches_->reset();
    vehicleInstances_.clear(); vehicleBounds_.clear();
    vehicleVisibility_ = {};
    vehicleRangeCandidates_.clear(); visibleVehicles_.clear();
}
void Renderer::updateVehicles(const VehicleLayer& vehicles, std::optional<std::size_t> driver,
                              const std::vector<std::size_t>& remoteDrivers, bool thirdPerson) {
    if (vehicleSource_ != &vehicles || vehicleSourceIdentity_ != vehicles.instanceId()) resetVehicleVisibility();
    vehicleSource_ = &vehicles;
    vehicleSourceIdentity_ = vehicles.instanceId();
    vehicleDriver_ = driver;
    vehicleThirdPerson_ = thirdPerson;
    headlightVehicles_.clear();
    // Preserve the standalone parked-car light when the viewer is on foot.
    const auto addHeadlights = [&](std::size_t car) {
        if (car < vehicles.count() && headlightVehicles_.size() < maxHeadlightVehicles &&
            std::find(headlightVehicles_.begin(), headlightVehicles_.end(), car) == headlightVehicles_.end())
            headlightVehicles_.push_back(car);
    };
    addHeadlights(driver.value_or(0));
    for (auto car : remoteDrivers) addHeadlights(car);
}
void Renderer::syncVehicleInstances() {
    const auto count = vehicleSource_->count(), oldCount = vehicleInstances_.size();
    const bool rebuild = count != oldCount;
    vehicleInstances_.resize(count); vehicleBounds_.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto& instance = vehicleInstances_[i];
        if (i >= oldCount) {
            const auto& config = vehicleSource_->config(i);
            const auto& id = config.id;
            loadVehicleRenderAsset(config);
            instance.lods = &vehicleAssets_.at(id);
            if (!instance.lods->empty() && instance.lods->front().paintLuminance > 0) {
                instance.finish = glm::vec4(vehiclePaintTint(i,id,instance.lods->front().paintLuminance),0);
                instance.weathering = vehicleWeathering(i,id);
            }
            for (const auto& lod : *instance.lods) instance.radius = std::max(instance.radius,lod.radius);
        }
        const auto revision = vehicleSource_->poseRevision(i);
        if (instance.revision == revision) continue;
        const auto pose = vehicleSource_->pose(i);
        const auto& config = vehicleSource_->config(i);
        instance.center = pose.chassis.center;
        instance.chassis = poseTransform(instance.center, pose.chassis.rotation);
        instance.wheels = pose.wheels;
        instance.panels.update(vehicleSource_->panelLayout(i),pose.panels,instance.panels.inside);
        // All 24 bits fit exactly in the existing single-precision attribute.
        instance.finish.w = float((unsigned(instance.weathering) << 18) | (unsigned(pose.damage.bits) << 2) |
                                  (pose.brakeLights ? 1u : 0u) | (pose.reverseLights ? 2u : 0u));
        instance.engineSmoke = pose.damage.leaking() || pose.damage.wrecked();
        if (!instance.lods->empty() && instance.lods->front().wheels)
            instance.wheelsAtRest = wheelsAtRestPose(instance.chassis,pose.wheels,config);
        // Include the furthest rotated shell point, including an elevated hatch.
        float radius=instance.radius;
        for (const auto& pass:instance.panels.passes)
            radius=std::max(radius,instance.radius+glm::length(glm::vec3(pass.transform[3])));
        VisibilityBounds bounds{instance.center-glm::vec3(radius),instance.center+glm::vec3(radius)};
        if (instance.lods->empty()) {
            instance.radius = std::max(instance.radius,glm::length(config.dimensions)+vehiclePivotHeight);
            bounds = {instance.center-glm::vec3(instance.radius),instance.center+glm::vec3(instance.radius)};
            // Prototype geometry includes independently suspended wheels. Their
            // configured anchors can extend beyond the normal chassis sphere.
            instance.chassis = pose.chassis.transform();
            const auto tireScale = glm::vec3(config.tireRadius/VehicleLayer::wheelRadius,
                                             config.tireWidth/VehicleLayer::wheelWidth,
                                             config.tireRadius/VehicleLayer::wheelRadius);
            for (auto& wheel : instance.wheels) wheel = glm::scale(wheel,tireScale);
            for (const auto& wheel : pose.wheels) {
                bounds.minimum = glm::min(bounds.minimum,glm::vec3(wheel[3])-glm::vec3(.5f));
                bounds.maximum = glm::max(bounds.maximum,glm::vec3(wheel[3])+glm::vec3(.5f));
            }
        }
        vehicleBounds_[i] = bounds;
        if (rebuild || vehicleVisibility_.update(i,bounds)) ++vehicleStats_.boundsUpdated;
        instance.revision = revision;
    }
    if (rebuild) vehicleVisibility_ = VisibilityIndex(vehicleBounds_);
}
void Renderer::prepareVehicleDraws(const Camera& camera, const glm::mat4& projection) {
    vehicleEye_ = camera.position();
    vehicleProjectionScale_ = projection[1][1];
    vehicleStats_ = {};
    cameraInCabin_ = false;
    if (vehiclePatches_) vehiclePatches_->beginFrame(vehicleEye_);
    // Retire the shared geometry after one full frame without a user in
    // any pass. Camera and shadow passes may need different sets of cars.
    for (auto& asset : vehicleAssets_) {
        if (asset.second.empty()) continue;
        auto& wheels = asset.second.front().wheels;
        if (!wheels || wheels->geometry.meshes.empty()) continue;
        if (!wheels->used) {
            releaseModel(wheels->geometry);
            wheels->geometry = {};
        } else {
            ++vehicleStats_.residentWheelSets;
            wheels->used = false;
        }
    }
    if (!vehicleSource_) return;
    syncVehicleInstances();
    if (!vehicleThirdPerson_ && drivingSeat()) {
        const auto& car = vehicleInstances_[*vehicleDriver_];
        const auto eye = glm::transpose(glm::mat3(car.chassis)) * (vehicleEye_ - car.center);
        const auto& seats = vehicleSource_->config(*vehicleDriver_).seats;
        // Include a full seated lean, but exclude exterior and diagnostic views.
        cameraInCabin_ = std::any_of(seats.begin(),seats.end(),[&](const auto& seat) {
            return glm::distance(eye,seat.eyePosition) < .42f;
        });
    }
    vehicleRangeLimited_ = vehicleDistanceDetail_ && std::isfinite(vehicleProjectionScale_) && vehicleProjectionScale_ > 0;
    if (vehicleRangeLimited_) {
        const float radius = 300 * vehicleProjectionScale_ / std::sqrt(3.0f);
        vehicleRange_ = {vehicleEye_-glm::vec3(radius),vehicleEye_+glm::vec3(radius)};
        vehicleVisibility_.query(vehicleRange_,vehicleRangeCandidates_);
        vehicleStats_.rangeCandidates = vehicleRangeCandidates_.size();
        vehicleStats_.distanceCulled = vehicleInstances_.size()-vehicleRangeCandidates_.size();
        for (auto i : vehicleRangeCandidates_) {
            auto& instance = vehicleInstances_[i];
            instance.detail = vehicleCameraDetail(glm::distance(instance.center,vehicleEye_),vehicleProjectionScale_,instance.detail.level);
            if (!instance.detail.visible) ++vehicleStats_.distanceCulled;
        }
        if (vehicleDriver_ && *vehicleDriver_ < vehicleInstances_.size()) {
            auto& occupied = vehicleInstances_[*vehicleDriver_];
            // Occupancy overrides the distance policy even for a diagnostic
            // camera placed outside the normal range. Frustum culling remains.
            if (std::find(vehicleRangeCandidates_.begin(),vehicleRangeCandidates_.end(),*vehicleDriver_) == vehicleRangeCandidates_.end() ||
                !occupied.detail.visible) --vehicleStats_.distanceCulled;
            occupied.detail = {};
        }
    } else vehicleStats_.rangeCandidates = vehicleInstances_.size();
}
} // namespace viewer
