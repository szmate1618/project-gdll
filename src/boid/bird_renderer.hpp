#pragma once

#include "camera.hpp"
#include "bird_assets.hpp"
#include "atmosphere.hpp"
#include "opengl.hpp"
#include "player_attributes.hpp"

#include <filesystem>
#include <optional>
#include <vector>

namespace viewer {

struct FlockBird;
namespace boid { struct Checkpoint; }

struct BirdDrawStats {
    std::array<std::size_t, 3> instances{};
    std::size_t triangles = 0;
};

// Shared pigeon meshes with GPU vertex animation and screen-size LoD.
// Positions and velocities use the runtime's Y-up world meters. This renderer
// owns GPU resources only; flock movement and contacts stay in BirdFlocks.
class BirdRenderer {
public:
    BirdRenderer(const std::filesystem::path& shaderDirectory, const std::filesystem::path& assetPath);
    ~BirdRenderer();
    BirdRenderer(const BirdRenderer&) = delete;
    BirdRenderer& operator=(const BirdRenderer&) = delete;
    // The local observing player's attributes; simulation and flock contacts
    // remain independent of visual eyesight. Omission preserves asset previews.
    void setPlayerAttributes(const PlayerAttributes& attributes) { playerAttributes_ = attributes; }
    void clearPlayerAttributes() { playerAttributes_.reset(); }

    // At most three instanced draws; restores every GL state changed here.
    // Tint multiplies the existing display-space palette and directional shade.
    // Supply the scene's effective atmosphere; omission keeps asset previews clear.
    BirdDrawStats draw(const Camera& camera, float aspect, double seconds,
                       const std::vector<FlockBird>& birds, const glm::vec3& tint = glm::vec3(1.0f),
                       const Atmosphere* atmosphere = nullptr);

    // Called once in the loading scene's NPC sun pass, with its depth target bound.
    void warmDiveShadows();
    std::size_t drawDiveShadows(const glm::mat4& projectionView, double seconds,
                                const std::vector<FlockBird>& poses, const boid::Checkpoint& state);

private:
    void bindAnimation(const glm::mat4& projectionView, double seconds);
    void drawBatch(std::size_t level, const std::vector<FlockBird>& list);
    void drawShadowBatch(const glm::mat4& projectionView, double seconds, const std::vector<FlockBird>& list);
    void release() noexcept;
    struct Batch {
        GLuint vao = 0, uv = 0, indices = 0, instances = 0, samples = 0, animation = 0;
        GLsizei indexCount = 0;
        GLint vertexCount = 0;
    };
    GLuint program_ = 0, atlas_ = 0;
    std::array<Batch, 3> batches_{};
    GLint projectionViewLocation_ = -1, frameLocation_ = -1, frameCountLocation_ = -1, vertexCountLocation_ = -1;
    GLint dayNightTintLocation_ = -1;
    GLint eyesightEnabledLocation_ = -1, eyesightLocation_ = -1, eyeLocation_ = -1;
    GLint hazeColorLocation_ = -1, hazeDensityLocation_ = -1, hazeStartLocation_ = -1;
    GLint groundFogLocation_ = -1, actorFogScaleLocation_ = -1;
    std::optional<PlayerAttributes> playerAttributes_;
    float radius_ = 0, duration_ = 0;
    std::size_t frameCount_ = 0;
    bool firstDraw_ = true;
    std::array<std::vector<FlockBird>, 3> visible_;
};

} // namespace viewer
