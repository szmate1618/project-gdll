#pragma once
#include <array>
#include <filesystem>
#include <map>
#include "opengl.hpp"
#include "weapon_view_pose.hpp"
#include "axe_geometry.hpp"
#include "first_person_hands.hpp"
#include "weapon_motion.hpp"
#include "muzzle_flash.hpp"
#include "weapons.hpp"
#include "camera.hpp"
#include "torch_item.hpp"
#include <memory>

namespace viewer {
class FireRenderer;
struct DayNightLighting;
enum class WeaponHold { Equipped, Lowered, ModelOnly };
// Shared weapon meshes, without collision or shadow casters. The local overlay
// clears depth for self-occlusion; remote world draws retain scene depth.
class WeaponOverlay {
public:
    WeaponOverlay(const std::filesystem::path& shaders, const std::filesystem::path& models,
                  WeaponViewBody body = {}, const PlayerOutfit& outfit = playerOutfit(),
                  const Item& axe = defaultAxe());
    ~WeaponOverlay();
    void setOutfit(const PlayerOutfit& outfit) { outfit_=outfit; }
    void setLighting(const DayNightLighting& lighting, const Camera& camera);
    WeaponOverlay(const WeaponOverlay&) = delete;
    WeaponOverlay& operator=(const WeaponOverlay&) = delete;
    // Transform the configured model-local muzzle to eye-local meters.
    glm::vec3 muzzlePosition(std::size_t slot, glm::vec3 modelMuzzle, const WeaponMotionPose& motion = {}) const;
    // Same receiver and pump frame for first-person drawing and remote arm IK.
    glm::mat4 modelToEye(std::size_t slot, const WeaponMotionPose& motion) const;
    // Steady point light at the animated blade midpoint, in world space.
    MuzzleFlashLight swordLight(const WeaponMotionPose& motion, const glm::mat4& eyeToWorld) const;
    std::vector<TorchFlame> torchFlames(std::size_t slot,const Item* item,const WeaponMotionPose& motion,
        const glm::mat4& eyeToWorld) const;
    void draw(std::size_t slot, int width, int height, const MuzzleFlashLight& flash = {},
              const WeaponMotionPose& motion = {}, const Item* crafted = nullptr,double seconds = 0,
              glm::vec3 worldUpInEye = {0,1,0}, WeaponHold hold = WeaponHold::Equipped);
    // In the scene pass, share depth with the object being manipulated.
    void drawHandling(const Camera& camera, float aspect, const HandContacts& contacts,
                      bool rightOccupied, glm::vec3 tint = glm::vec3(1));
    // The remote player supplies its eye-to-world transform. Reuse the exact
    // local mount and geometry while testing against the viewing scene's depth.
    void drawWorld(std::size_t slot, const Camera& viewingCamera, float aspect, const glm::mat4& eyeToWorld,
                   const MuzzleFlashLight& worldFlash = {}, const WeaponMotionPose& motion = {}, const Item* crafted = nullptr);
private:
    void drawHands(const ViewHands& hands, const glm::mat4& projection, const MuzzleFlashLight& flash, glm::vec3 tint);
    GLuint handVao_ = 0, handBuffer_ = 0;
    std::vector<HandVertex> handVertices_;
    PlayerOutfit outfit_;
    ChopGeometry chop_;
    bool prepareCrafted(const Item* item);
    struct Range { GLint first = 0; GLsizei count = 0; };
    void drawMesh(GLuint vao, Range range, const glm::mat4& projection, const glm::mat4& modelToEye,
                  const MuzzleFlashLight& flash, float pumpTravel = 0);
    void drawGeometry(std::size_t slot, const glm::mat4& projection, const glm::mat4& modelToEye,
                      const MuzzleFlashLight& flash, float pumpTravel);
    void drawBlade(const glm::mat4& projection, const glm::mat4& modelToEye);
    Range blade_;
    GLuint bladeProgram_ = 0;
    GLint bladeProjection_ = -1, bladePose_ = -1, bladeDimensions_ = -1, bladeHalo_ = -1;
    std::array<Range, equipmentSlotCount> ranges_{};
    std::array<glm::mat4, equipmentSlotCount> poses_{};
    GLuint program_ = 0, vao_ = 0, buffer_ = 0;
    GLint transform_ = -1;
    GLint pose_ = -1, flashPosition_ = -1, flashColor_ = -1, flashRange_ = -1;
    GLint pumpTravel_ = -1, lightDirection_ = -1, lightTint_ = -1;
    glm::vec3 sunInEye_{-.5f,.8f,.6f}, displayTint_{1.f};
    struct CraftedMesh { GLuint vao=0,buffer=0; GLsizei count=0; };
    std::map<std::string,CraftedMesh> craftedMeshes_;
    const CraftedMesh* activeCrafted_=nullptr;
    std::filesystem::path shaderDirectory_;
    std::unique_ptr<FireRenderer> torchFire_;
};
} // namespace viewer
