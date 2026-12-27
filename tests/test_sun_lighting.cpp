#include "sun_lighting.hpp"
#include "camera.hpp"
#include "visibility.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkReceivers(viewer::Camera camera, float aspect) {
    camera.setPosition({1234,75,-2345});
    for (const auto sun : {glm::vec3(0,1,0), glm::vec3(1,.08f,-.2f), viewer::SunLighting{}.direction}) {
        for (const int resolution : {256,1024,3072,4096,8192}) {
            const auto light = viewer::sunShadowView(camera.position(),sun,resolution);
            for (float pitch : {-75.f,0.f,50.f}) {
                camera.setOrientation(32,pitch);
                camera.setRollDegrees(17);
                const auto projection = camera.projection(aspect);
                const auto view = camera.view();
                const auto region = viewer::sunReceiverRegion(light,resolution,camera.position(),view,projection);
                const auto r = region.scissor;
                require(r.z*r.w < resolution*resolution, "Receiver scissor covered the whole map");
                const viewer::Frustum query(region.query);
                // Rays through corners and edges, including the filter footprint
                // and casters well outside the camera, towards the sun.
                for (int y=-6;y<=6;++y) for (int x=-10;x<=10;++x) {
                    const auto ray = glm::transpose(glm::mat3(view))*glm::normalize(
                        glm::vec3(x/10.f/projection[0][0],y/6.f/projection[1][1],-1));
                    for (float distance : {0.f,1.f,60.f,119.99f}) {
                        const auto point = camera.position()+ray*distance;
                        const auto uv = glm::vec2(light.projectionView()*glm::vec4(point,1));
                        const auto pixel = (uv+1.f)*(.5f*resolution);
                        require(pixel.x>=r.x+1 && pixel.x<=r.x+r.z-1 &&
                                pixel.y>=r.y+1 && pixel.y<=r.y+r.w-1, "Shadow filtering crosses scissor");
                        // Test the actual edges of the rasterized fan in texels,
                        // independent of the directions used to construct it.
                        auto a = region.footprint.back();
                        for (const auto b : region.footprint) {
                            const auto edge = b-a;
                            const auto inward = glm::normalize(glm::vec2(-edge.y,edge.x));
                            require(glm::dot(uv-a,inward)*(.5f*resolution) > 2.1f,
                                    "Shadow filtering crosses the receiver polygon");
                            a = b;
                        }
                        const auto caster = point+glm::normalize(sun)*100.f;
                        require(query.intersects(caster-glm::vec3(.01f),caster+glm::vec3(.01f)),
                                "Cropped query omitted an upstream caster");
                    }
                }
            }
        }
    }
}

void checkCoverage(glm::vec3 eye, glm::vec3 sun,int resolution) {
    const auto view = viewer::sunShadowView(eye, sun,resolution);
    const auto matrix = view.projectionView();
    // Sample the whole receiver sphere, rather than repeating the fit formula.
    for (int latitude = -90; latitude <= 90; latitude += 15)
        for (int longitude = 0; longitude < 360; longitude += 15) {
            const float pitch = glm::radians(static_cast<float>(latitude));
            const float yaw = glm::radians(static_cast<float>(longitude));
            const auto point = eye + viewer::SunLighting::shadowDistance *
                glm::vec3(std::cos(pitch) * std::cos(yaw), std::sin(pitch), std::cos(pitch) * std::sin(yaw));
            const auto clip = matrix * glm::vec4(point, 1);
            require(glm::all(glm::lessThanEqual(glm::abs(glm::vec3(clip) / clip.w), glm::vec3(1.0001f))),
                    "Shadow fit clipped a nearby receiver");
        }
    const viewer::Frustum frustum(matrix);
    const auto upstream = eye + glm::normalize(sun) * 200.0f;
    require(frustum.intersects(upstream - glm::vec3(1), upstream + glm::vec3(1)),
            "Offscreen upstream casters must remain in the light volume");
    const auto distant = eye + glm::normalize(sun) * 500.0f;
    require(!frustum.intersects(distant - glm::vec3(1), distant + glm::vec3(1)),
            "Distant casters must be culled");
}
}

int main() {
    try {
        viewer::Camera camera;
        do {
            for (float aspect : {.7f, 16.f/9, 32.f/9}) checkReceivers(camera, aspect);
            camera.cycleViewMode();
        } while (camera.viewMode() != viewer::Camera::ViewMode::original);
        for(const auto resolution:{1024,2048,3072}) {
            checkCoverage({0, 1.7f, 0}, {-0.4f, 0.85f, 0.3f},resolution);
            checkCoverage({1234, 75, -2345}, {-0.4f, 0.85f, 0.3f},resolution);
            checkCoverage({0, 1.7f, 0}, {0, 1, 0},resolution);
            checkCoverage({1234, 75, -2345}, {1, 0.07f, 0.02f},resolution);
            checkCoverage({1234, 75, -2345}, {-1, 0.07f, 0.02f},resolution);
            // A 16 cm step snaps to one texel at 1024 and 2048, two at 3072.
            // Check the projected step in pixels to detect a stale grid size.
            const float expectedPixels = resolution == 3072 ? 2.f : 1.f;
            const auto a=viewer::sunShadowView({0,0,0},{0,1,0},resolution).projectionView()*glm::vec4(0,0,0,1);
            const auto b=viewer::sunShadowView({.16f,0,0},{0,1,0},resolution).projectionView()*glm::vec4(0,0,0,1);
            require(std::abs(glm::length(glm::vec2(b-a))*resolution*.5f-expectedPixels)<.0001f,
                    "Shadow snapping does not follow selected pixel resolution");
        }
        const auto initial = viewer::sunShadowView({0, 0, 0}, {-0.4f, 0.85f, 0.3f}).projectionView();
        const auto moved = viewer::sunShadowView({0.001f, 0, 0}, {-0.4f, 0.85f, 0.3f}).projectionView();
        const auto point = glm::vec4(17, 0, -23, 1);
        require(glm::length(glm::vec2(initial * point) - glm::vec2(moved * point)) < 1e-7f,
                "Sub-texel walking motion must not move shadow texture coordinates");
        bool rejected = false;
        try { viewer::sunShadowView({0, 0, 0}, {0, 0, 0}); }
        catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "Zero sun direction must be rejected");
        rejected=false;try{viewer::sunShadowView({0,0,0},{0,1,0},0);}catch(const std::invalid_argument&){rejected=true;}
        require(rejected,"Invalid shadow resolution accepted");
        std::cout << "Sun lighting tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
