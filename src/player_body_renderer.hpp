#pragma once
#include "opengl.hpp"
#include "player_body_pose.hpp"
#include "player_rig.hpp"
#include "player_kick.hpp"
#include "player_clothing.hpp"
#include <array>
#include <memory>
#include <filesystem>
#include <glm/glm.hpp>

namespace viewer {
class PlayerBody;
class VehicleLayer;
class VehiclePlayer;
class Camera;
struct PlayerSeatFit;
class StreetlightRenderer;
class StreetlightProgram;
// World-space physical body with depth-tested arm trails. Owns GPU resources;
// borrow the PlayerBody only while sampling/drawing. Does not clear scene depth.
class PlayerBodyRenderer {
public:
    explicit PlayerBodyRenderer(const std::filesystem::path& shaders);
    ~PlayerBodyRenderer();
    PlayerBodyRenderer(const PlayerBodyRenderer&) = delete;
    PlayerBodyRenderer& operator=(const PlayerBodyRenderer&) = delete;
    void prepareStreetlights(const StreetlightRenderer& lights);
    void enableRig(const std::vector<PlayerSkinVertex>& skin, const std::filesystem::path& clips = {},
                   const PlayerOutfit& outfit = playerOutfit());
    bool updatePhysical(const PlayerPalette& skin);
    // Traversal and kicks share the full first-person limb mesh.
    bool updateTraversal(const FPSState& player, PlayerGround ground, float dt, glm::vec3 eye,
                         bool visible = true, KickPose kick = {});
    void captureBody(const PlayerBody& body, float seconds);
    void drawBody(const PlayerBody& body, const glm::mat4& projectionView, int width, int height);
    void drawDriver(const VehiclePlayer& player, const VehicleLayer& cars, const PlayerSeatFit* seat,
                    const Camera& camera, int width, int height, const StreetlightRenderer* lights,
                    glm::vec3 tint);
    void capturePose(const PlayerBodyPose& pose, float seconds);
    // Delay trail samples to match an interpolated pose's simulation timestamp.
    void drawPose(const PlayerBodyPose& pose, const glm::mat4& projectionView, int width, int height,
                  float secondsBehindNewest = 0, const StreetlightRenderer* lights = nullptr,
                  glm::vec3 viewDirection = {}, glm::vec3 tint = glm::vec3(1));
private:
    enum class View { walking, seated, chase, strike, escape };
    void draw(const PlayerBodyPose& pose, const glm::mat4& projectionView, int width, int height,
              float secondsBehindNewest, const StreetlightRenderer* lights, glm::vec3 viewDirection,
              glm::vec3 tint, const PlayerPalette* driver, View view);
    struct Uniforms {
        GLint transform, opacity, projectionView, skinned, joints, tint;
        Uniforms() = default;
        explicit Uniforms(GLuint program);
    };
    void drawBodyTrail(const PlayerBodyPose& pose, const glm::mat4& projectionView, float secondsBehindNewest,
                       const Uniforms& uniforms, glm::vec3 viewDirection);
    struct BodySample {
        PlayerBodyPose pose;
        glm::vec3 hip{0};
        double time = 0;
    };
    std::array<BodySample, 4> bodyHistory_{}; // 50 ms covers the 32 ms shutter.
    std::size_t bodyHistoryCount_ = 0;
    double bodyTime_ = 0;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0;
    GLuint rigVao_ = 0, rigBuffer_ = 0;
    std::array<GLsizei, 2> armCounts_{};
    struct Traversal;
    std::unique_ptr<Traversal> traversal_;
    GLsizei vertexCount_ = 0;
    std::filesystem::path shaders_;
    std::unique_ptr<StreetlightProgram> lit_;
    Uniforms plainUniforms_, litUniforms_;
};
} // namespace viewer
