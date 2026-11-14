#include "renderer.hpp"
#include "zombie_animation.hpp"
#include "zombie_animation_blend.hpp"
#include "zombie_bounds.hpp"

#include <algorithm>

namespace viewer {
float Renderer::zombieRenderAnimationFrame(std::size_t id) const {
    const auto& render = zombieRenderStates_[id];
    const auto& batch = zombieBatches_[render.asset];
    const auto& timing = batch.clipTimings[static_cast<std::size_t>(render.clip)];
    if (render.ragdoll) return 0;
    if (render.clip == ZombieRenderClip::AttackLeft || render.clip == ZombieRenderClip::AttackRight)
        return clampedAnimationFrame(timing.duration, timing.frameCount, render.animationSeconds);
    const float phase = batch.staging[render.local].phase;
    return render.clip == ZombieRenderClip::Idle && render.animationSeconds < 0 ?
        animatedFrameFromBase(batch.idleFrameBase, timing.frameCount, phase) :
        animatedFrame(timing.duration, timing.frameCount, render.animationSeconds, phase);
}

void Renderer::beginZombiePoseTransition(std::size_t id, bool full) {
    const auto& render = zombieRenderStates_[id];
    const auto& source = zombieSource_->instances[id];
    const auto& model = zombieSource_->assets[source.asset];
    auto& batch = zombieBatches_[source.asset];
    if (full || source.removed || source.hasPhysicalPose()) {
        if (zombiePoseTransitions_.erase(id)) batch.palettes->release(render.local);
        return;
    }
    const auto clip = static_cast<ZombieRenderClip>(zombieAnimationClipId(model, source));
    if ((!render.ragdoll && clip == render.clip) || render.displayedFrame < 0 ||
        render.displayedDistance > 16.f || !batch.canBlendAnimations) return;

    ZombiePoseTransition next;
    next.blend = std::make_shared<ZombieAnimationBlend>();
    const auto previous = zombiePoseTransitions_.find(id);
    const auto physical = displayedZombieAttacks_.find(id);
    if (previous != zombiePoseTransitions_.end()) next.blend->fromPose = previous->second.blend->pose;
    else if (render.ragdoll && physical != displayedZombieAttacks_.end()) {
        for (std::size_t bone = 0; bone < model.skeleton.size(); ++bone)
            next.blend->fromPose.push_back(physical->second.bones.at(bone) * glm::inverse(model.skeleton[bone].inverseBind));
    } else if (!render.ragdoll) {
        ZombieInstance displayed;
        displayed.displayedAnimationFrame = render.displayedFrame;
        displayed.displayedAnimationClip = static_cast<int>(render.clip);
        next.blend->fromPose = sampleZombiePose(model, displayed, 0);
    } else return;
    next.blend->pose = next.blend->fromPose;
    // Palette versions for transitions and physical rigs have separate clocks.
    batch.palettes->release(render.local);
    zombiePoseTransitions_[id] = std::move(next);
}

void Renderer::updateZombieTransitionBounds(std::size_t id, const std::vector<glm::mat4>& palette) {
    auto& render = zombieRenderStates_[id];
    auto& batch = zombieBatches_[render.asset];
    auto bounds = batch.animationBounds;
    for (const auto& bone : palette)
        includeZombieBounds(bounds, transformedZombieBounds(batch.bindBounds, bone));
    batch.poseBounds[render.local] = bounds;
    bounds = transformedZombieBounds(bounds, batch.staging[render.local].transform);
    batch.instanceBounds[render.local] = bounds;
    render.center = (bounds.minimum + bounds.maximum) * .5f;
    // Visibility borrows this box until the renderer is released.
    zombieVisibility_.update(id, batch.instanceBounds[render.local]);
    const auto root = glm::vec3(batch.staging[render.local].transform[3]);
    const auto extent = glm::max(glm::abs(bounds.minimum - root), glm::abs(bounds.maximum - root));
    zombieEyesightPadding_ = std::max({zombieEyesightPadding_, extent.x, extent.y, extent.z});
}

void Renderer::finishZombiePoseTransition(std::size_t id) {
    if (!zombiePoseTransitions_.erase(id)) return;
    const auto& render = zombieRenderStates_[id];
    zombieBatches_[render.asset].palettes->release(render.local);
    updateZombieTransitionBounds(id, {});
}

void Renderer::prepareZombiePoseTransitions(double seconds) {
    // Sparse, short-lived work for previously visible nearby actors. Ordinary
    // crowds keep sharing their baked GPU frames without sampling skeletons.
    auto it = zombiePoseTransitions_.begin();
    while (it != zombiePoseTransitions_.end()) {
        const auto id = it->first;
        auto& transition = (it++)->second;
        if (transition.startSeconds < 0 || seconds < transition.startSeconds) transition.startSeconds = seconds;
        transition.blend->elapsed = float(seconds - transition.startSeconds);
        if (transition.blend->elapsed >= zombieAnimationBlendSeconds) {
            finishZombiePoseTransition(id);
            continue;
        }
        const auto& render = zombieRenderStates_[id];
        const auto& model = zombieSource_->assets[render.asset];
        ZombieInstance target;
        target.displayedAnimationClip = static_cast<int>(render.clip);
        target.displayedAnimationFrame = zombieRenderAnimationFrame(id);
        transition.blend->pose = blendZombiePose(model, transition.blend->fromPose, sampleZombiePose(model, target, 0),
            zombieAnimationBlendWeight(transition.blend->elapsed));
        transition.palette.resize(model.skeleton.size());
        for (std::size_t bone = 0; bone < model.skeleton.size(); ++bone)
            transition.palette[bone] = transition.blend->pose[bone] * model.skeleton[bone].inverseBind;
        ++transition.revision;
        updateZombieTransitionBounds(id, transition.palette);
    }
}
} // namespace viewer
