#pragma once
#include "protocol.hpp"
#include "camera.hpp"
#include "character_mesh.hpp"
#include "opengl.hpp"
#include "remote_weapon_playback.hpp"
#include "remote_locomotion.hpp"
#include "torch_item.hpp"
#include <map>
#include <memory>

namespace viewer { class WeaponOverlay; class StreetlightRenderer; class StreetlightProgram; class PlayerBodyRenderer; }

namespace multiplayer {
class PlayerRenderer {
public:
    // Optional borrowed geometry owner must outlive this renderer.
    explicit PlayerRenderer(viewer::WeaponOverlay* sharedWeapon = nullptr);
    ~PlayerRenderer();
    void prepareStreetlights(const viewer::StreetlightRenderer& lights);
    // Load the embedded model or a local override and attach the shared motion library.
    bool loadLocalRig(viewer::PlayerBodyRenderer* firstPerson = nullptr,
                      const viewer::PlayerOutfit& localOutfit = viewer::playerOutfit(), bool campaign = false);
    void enableRig(const std::vector<viewer::PlayerSkinVertex>& mesh, const std::filesystem::path& clips, bool campaign = false);
    void updateLocomotion(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                          const viewer::CollisionWorld& world, PlayerPoseSources sources = {});
    void resetLocomotion();
    void setAppearance(std::uint32_t player, const CharacterAppearance& appearance);
    void removeAppearance(std::uint32_t player);
    void clearAppearances();
    void receiveShots(const std::vector<SoundEvent>& shots, const std::vector<PlayerState>& players,
                      double serverSeconds);
    struct WeaponEffects {
        std::vector<viewer::MuzzleFlashLight> lights;
        std::vector<viewer::TorchFlame> flames;
    };
    WeaponEffects weaponEffects(const std::vector<PlayerState>& players, std::uint32_t self, double serverSeconds);
    // Display-space day/night tint applies to bodies and physical arms.
    void draw(const viewer::Camera& camera, const std::vector<PlayerState>& players,
              std::uint32_t self, int width, int height, double serverSeconds = 0,
              const glm::vec3& tint = glm::vec3(1.0f), const viewer::StreetlightRenderer* lights = nullptr,
              const std::vector<OperatorBody>& fallen = {});
private:
    viewer::WeaponOverlay* weapon_ = nullptr;
    RemoteWeaponPlayback weapons_;
    GLuint program_ = 0, vao_ = 0, vbo_ = 0;
    struct Rig {
        Rig(const std::vector<viewer::PlayerSkinVertex>& skin,const viewer::CharacterOutfit* clothes);
        Rig(const Rig&)=delete;
        ~Rig();
        GLuint vao = 0, vbo = 0;
        GLsizei count = 0;
        std::array<CharacterMesh::HandRange, 2> hands{};
        viewer::CharacterOutfit outfit;
    };
    std::vector<viewer::PlayerSkinVertex> skin_;
    std::shared_ptr<Rig> defaultRig_;
    std::unique_ptr<RemoteLocomotion> locomotion_;
    struct Uniforms {
        CharacterFabric fabric;
        GLint lean, matrix, color, textured, dayNightTint, projectionView, skinned, joints;
        Uniforms() = default;
        explicit Uniforms(GLuint program);
    };
    Uniforms plainUniforms_, litUniforms_;
    std::unique_ptr<viewer::StreetlightProgram> lit_;
    struct AppearanceTexture {
        GLuint texture = 0;
        glm::vec3 base{1};
        std::shared_ptr<Rig> rig;
    };
    AppearanceTexture legacyBody_;
    void uploadAppearance(AppearanceTexture& target,const CharacterAppearance& appearance,bool fallen);
    std::map<std::uint32_t, AppearanceTexture> appearances_;
};
} // namespace multiplayer
