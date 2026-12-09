#pragma once
#include "protocol.hpp"
#include "camera.hpp"
#include "opengl.hpp"
#include "remote_weapon_playback.hpp"
#include "torch_item.hpp"
#include <map>
#include <memory>

namespace viewer { class WeaponOverlay; class StreetlightRenderer; class StreetlightProgram; }

namespace multiplayer {
class PlayerRenderer {
public:
    // Optional borrowed geometry owner must outlive this renderer.
    explicit PlayerRenderer(viewer::WeaponOverlay* sharedWeapon = nullptr);
    ~PlayerRenderer();
    void setAppearance(std::uint32_t player, const CharacterAppearance& appearance);
    void removeAppearance(std::uint32_t player);
    void receiveShots(const std::vector<SoundEvent>& shots, const std::vector<PlayerState>& players,
                      double serverSeconds);
    std::vector<viewer::MuzzleFlashLight> muzzleLights(double serverSeconds) const;
    std::vector<viewer::TorchFlame> torchFlames(const std::vector<PlayerState>& players,
        std::uint32_t self,double serverSeconds);
    // Display-space day/night tint applies to bodies and physical arms.
    void draw(const viewer::Camera& camera, const std::vector<PlayerState>& players,
              std::uint32_t self, int width, int height, double serverSeconds = 0,
              const glm::vec3& tint = glm::vec3(1.0f), const viewer::StreetlightRenderer* lights = nullptr);
private:
    viewer::WeaponOverlay* weapon_ = nullptr;
    RemoteWeaponPlayback weapons_;
    GLuint program_ = 0, vao_ = 0, vbo_ = 0;
    struct Uniforms {
        GLint lean, matrix, color, textured, dayNightTint, projectionView;
        Uniforms() = default;
        explicit Uniforms(GLuint program);
    };
    Uniforms plainUniforms_, litUniforms_;
    std::unique_ptr<viewer::StreetlightProgram> lit_;
    struct AppearanceTexture { GLuint texture = 0; glm::vec3 base{1}; };
    std::map<std::uint32_t, AppearanceTexture> appearances_;
};
} // namespace multiplayer
