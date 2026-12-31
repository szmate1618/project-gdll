#pragma once

#include "model.hpp"
#include "zombie_skeleton.hpp"
#include "visibility.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

namespace viewer {

struct PreparedZombieAnimation;

// Canonical FP32 baked samples in asset scene-space meters, before the zombie's
// instance/world transform. GPU packing is separate from this representation.
struct AnimationVertex {
    glm::vec4 position{0.0f};
    glm::vec4 normal{0.0f};
};

struct SkinningVertex {
    std::array<std::uint32_t, 8> joints{};
    std::array<float, 8> weights{};
};

struct SkeletonBone {
    std::string name;
    int parent = -1;
    glm::mat4 referenceWorld{1.0f};
    glm::mat4 inverseBind{1.0f};
};

struct AnimatedPrimitive {
    // Frame-major; every frame contains the corresponding primitive's vertices.
    std::vector<AnimationVertex> frames;
    // Empty for a non-skinned primitive. Joint indices refer to AnimatedModel::skeleton.
    std::vector<SkinningVertex> skinning;
    // After upload we retain these exact bind positions in place of the
    // full vertex and skinning arrays on uploaded severed variants only.
    std::vector<glm::vec3> bindPositions{};
};

// Validated mesh levels can share one table per clip. Keep the samples alive
// independently of the original model and isolate edits to copied rigs.
class BoneFrames {
    using Table = std::vector<glm::mat4>;
    std::shared_ptr<Table> samples_;
public:
    BoneFrames() = default;
    BoneFrames(Table samples) : samples_(std::make_shared<Table>(std::move(samples))) {}
    BoneFrames(std::initializer_list<glm::mat4> samples) : BoneFrames(Table(samples)) {}

    const Table& values() const {
        static const Table empty;
        return samples_ ? *samples_ : empty;
    }
    Table& edit() {
        if (!samples_) samples_ = std::make_shared<Table>();
        else if (!samples_.unique()) samples_ = std::make_shared<Table>(*samples_);
        return *samples_;
    }
    bool operator==(const BoneFrames& other) const { return values() == other.values(); }
    bool operator!=(const BoneFrames& other) const { return !(*this == other); }
    bool empty() const { return values().empty(); }
    std::size_t size() const { return values().size(); }
    const glm::mat4* data() const { return values().data(); }
    const glm::mat4& at(std::size_t i) const { return values().at(i); }
    const glm::mat4& operator[](std::size_t i) const { return values()[i]; }
    glm::mat4& operator[](std::size_t i) { return edit()[i]; }
    void push_back(const glm::mat4& value) { edit().push_back(value); }
    void assign(std::size_t count, const glm::mat4& value) { edit().assign(count, value); }
};

struct BakedAnimationClip {
    std::string name;
    float duration = 0;
    std::size_t frameCount = 0;
    // Offset into each AnimatedPrimitive::frames, measured in frames (not vertices).
    std::size_t firstFrame = 0;
    BoneFrames boneFrames;
    bool loop = true; // Attacks include their endpoint and play once.
};

struct AnimatedModel {
    // Flattened scene: one primitive and identity-transform draw per source draw.
    // Vertex positions/normals are bind-pose data for live skinning; baked animation
    // frames contain scene-world positions for the normal rendering path.
    Model model;
    std::vector<AnimatedPrimitive> animation;
    std::vector<SkeletonBone> skeleton;
    // Frame-major asset-space bone world transforms, before inverse binds.
    // Sampled at exactly the same times as animation's baked vertex frames.
    BoneFrames boneFrames;
    std::array<int, ragdollPartCount> ragdollBones = [] {
        std::array<int, ragdollPartCount> result{};
        result.fill(-1);
        return result;
    }();
    std::string clipName;
    float duration = 0.0f;
    std::size_t frameCount = 0;
    // Idle stays at offset zero. Optional locomotion and attack frames follow in each
    // primitive's shared vertex buffer; bind geometry and materials remain shared.
    std::optional<BakedAnimationClip> walkClip, runClip;
    std::optional<BakedAnimationClip> attackLeftClip, attackRightClip;
    // Asset scene-space meters, before instance transforms or FP16 expansion.
    // Retained when CPU vertex frames are released after GPU upload.
    std::optional<VisibilityBounds> bakedBounds;
    // On a prepared client the vertex frames live on disk until GPU upload.
    // Bone matrices and bind geometry still come from the original rig.
    std::shared_ptr<const PreparedZombieAnimation> preparedAnimation;
    std::size_t totalFrameCount() const;
};

// Bakes at 30 Hz in the original scene scale. Frame i samples i*duration/frameCount;
// the duplicate endpoint is excluded so rendering can interpolate and wrap.
// An empty clipName prefers "idle", then a name ending in a separated "idle"
// token, then a unique name containing "idle" (all case-insensitive).
// Throws a path-qualified error for unsupported/invalid data or an ambiguous clip.
AnimatedModel loadIdleModel(const std::filesystem::path& path,
                            const std::string& clipName = "");

// Also bake optional walk/run and left/right attack clips. Missing clips retain idle playback; malformed
// or ambiguous matching clips fail loading rather than silently being ignored.
AnimatedModel loadZombieModel(const std::filesystem::path& path);
// For verified prepared animation only. Sample the identical CPU poses and
// retain mesh winding, using the offline idle extent for normalization.
AnimatedModel loadZombieRig(const std::filesystem::path& path, bool severed, const VisibilityBounds& idle);
// Quadruped clips: idle, walk, run and a single non-looping attack are required.
AnimatedModel loadDogModel(const std::filesystem::path& path);

// Reduce shared clip time in double precision before applying each actor's phase.
// The float base may round to frameCount: keep it unwrapped so adding the phase
// retains the same rounding as animatedFrame. Use the same frameCount below.
float animatedFrameBase(float duration, std::size_t frameCount, double seconds);
float animatedFrameFromBase(float base, std::size_t frameCount, float phase);
float animatedFrame(float duration, std::size_t frameCount, double seconds, float phase = 0);
float clampedAnimationFrame(float duration, std::size_t frameCount, double seconds);

// Match the displayed baked pose, including per-instance cycle phase. Linear
// matrix interpolation preserves the shader's interpolated vertex positions;
// interpolated rotations can consequently contain a small amount of shear/scale.
// Models without boneFrames return their referenceWorld transforms instead.
std::vector<glm::mat4> sampleAnimatedPose(const AnimatedModel& model,
                                        double seconds, float phase = 0,
                                        const BakedAnimationClip* clip = nullptr);

}  // namespace viewer
