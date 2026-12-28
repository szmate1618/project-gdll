#pragma once

#include "graphics_settings.hpp"
#include "opengl.hpp"
#include <glm/mat4x4.hpp>
#include <filesystem>
#include <vector>

namespace viewer {

// The scene owns its color. Live AO owns the sampleable depth, a separate
// foliage depth for cutouts and the reduced-resolution contact shading.
class AmbientOcclusion {
public:
    AmbientOcclusion(const std::filesystem::path& shaders, AmbientOcclusionQuality quality);
    ~AmbientOcclusion();
    AmbientOcclusion(const AmbientOcclusion&) = delete;
    AmbientOcclusion& operator=(const AmbientOcclusion&) = delete;

    void resize(int width, int height, GLenum depthFormat, GLuint sceneColor);
    GLuint depthTexture() const { return depth_; }
    GLuint foliageTexture() const { return foliage_; }
    AmbientOcclusionQuality quality() const { return quality_; }
    void setQuality(AmbientOcclusionQuality quality);

    // Begin with the live scene framebuffer bound. Only vegetation draws
    // write the second color output. The normal depth buffer is unmodified.
    void beginFrame(const glm::mat4& view);
    struct FoliagePass {
        explicit FoliagePass(const AmbientOcclusion* ao);
        ~FoliagePass();
        bool enabled;
    };
    // Chassis-local box in metres, including the wheels and mirrors.
    void addVehicle(const glm::mat4& chassis, glm::vec3 dimensions, float pivotHeight);
    void draw(const glm::mat4& projection, bool reversed, GLuint sceneFramebuffer) const;

private:
    void loadPrograms(bool balanced);
    void resizeEstimate();
    void estimateVehicles(const glm::mat4& projection) const;

    std::filesystem::path shaders_;
    AmbientOcclusionQuality quality_;
    GLuint estimate_ = 0, apply_ = 0, vao_ = 0;
    GLuint depth_ = 0, foliage_ = 0, occlusion_ = 0, estimateFramebuffer_ = 0, colorFramebuffer_ = 0;
    GLint projection_, vehicleFromView_, vehicleExtents_, depthCoefficients_;
    // Only Balanced prepares a half-size, foliage-free view depth.
    GLuint prepare_ = 0, halfDepth_ = 0, halfDepthFramebuffer_ = 0;
    GLint prepareCoefficients_ = -1;
    int width_ = 0, height_ = 0, estimateWidth_ = 0, estimateHeight_ = 0;
    glm::mat4 view_{1};
    struct VehicleBox { glm::mat4 toView; glm::vec3 halfSize; };
    std::vector<VehicleBox> vehicles_;
};

} // namespace viewer
