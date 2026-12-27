#include "vehicle_patch_renderer.hpp"
#include "collision_world.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"
#include "vehicle_rolling_wheels.hpp"
#include "vehicle_panels.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <cstddef>
#include <cmath>

namespace viewer {
VehiclePatchRenderer::VehiclePatchRenderer(const std::filesystem::path& shaders, const CollisionWorld& ground)
    : ground_(ground) {
    program_ = createShaderProgram(shaders / "vehicle_patch.vert", shaders / "vehicle_patch.frag");
    projectionView_ = glGetUniformLocation(program_, "uProjectionView");
    sky_ = glGetUniformLocation(program_, "uSky");
    ParticleDrawState state;
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    const auto attribute = [](GLuint index, GLint size, std::size_t offset) {
        glEnableVertexAttribArray(index);
        glVertexAttribPointer(index, size, GL_FLOAT, GL_FALSE, sizeof(Patch), reinterpret_cast<const void*>(offset));
        glVertexAttribDivisor(index, 1);
    };
    attribute(0, 4, offsetof(Patch, centerOpacity));
    attribute(1, 3, offsetof(Patch, across));
    attribute(2, 4, offsetof(Patch, along));
}

VehiclePatchRenderer::~VehiclePatchRenderer() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

void VehiclePatchRenderer::add(std::size_t id, std::uint64_t revision, float distance,
                              const VehicleConfig& config, const glm::mat4& chassis,
                              const std::array<glm::mat4,4>& wheels, const RollingWheels* rolling, bool engineSmoke,
                              const VehiclePanelLayout& layout,const VehiclePanels& state, bool reflections) {
    // At most eight plumes share the existing nearby contact draw.
    if (engineSmoke && smoke_.size() < 8) {
        const auto origin = chassis * glm::vec4(-.1f * config.dimensions.x,
            .54f * config.dimensions.y - vehiclePivotHeight, -.35f * config.dimensions.z, 1);
        smoke_.push_back({glm::vec3(origin), 1.f-glm::smoothstep(14.f,range,distance), float(id)*.413f});
    }
    if (chassis[1].y < .55f) return;
    auto& fit = cache_[id];
    if (fit.revision != revision) {
        fit.revision = revision;
        fit.patches.clear();
        // Static receivers exclude the vehicle itself. Measure clearance along
        // the receiving normal so a wheel on a grade stays in contact.
        const auto place = [&](glm::vec3 hub, glm::vec3 axle, float radius, float width, float length, float opacity) {
            const float bottom = hub.y - radius;
            const auto hit = ground_.staticGroundAt(hub.x, hub.z, bottom-.55f, bottom+.25f);
            if (!hit || hit->normal.y < .6f) return;
            const auto n = hit->normal;
            const float gap = (hub.y-hit->height)*n.y - radius;
            opacity *= 1.f-glm::smoothstep(.055f,.34f,gap);
            if (opacity <= 0.f) return;
            const auto along = glm::cross(axle,n);
            if (glm::dot(along,along) < .1f) return;
            const auto center = hub - (radius+gap-.025f)*n;
            const auto forward = glm::normalize(along);
            fit.patches.push_back({{center,opacity},glm::cross(n,forward)*width,{forward*length,0}});
        };
        place(chassis[3],chassis[0],vehiclePivotHeight,config.dimensions.x*.68f,config.dimensions.z*.60f,.32f);
        const auto count = rolling ? rolling->mounts.size() : wheels.size();
        for (std::size_t i=0; i<count; ++i) {
            // Both Ural rear axles use the same two rear suspension poses.
            const auto index = i<4 ? i : i-2;
            const auto offset = rolling ? rolling->mounts[i].offset : glm::vec3(0);
            const auto& wheel = wheels[index];
            const float radius = rolling ? vehiclePivotHeight+config.wheels[index].y+offset.y : config.tireRadius;
            place(wheel[3]+chassis*glm::vec4(offset,0),wheel[1],radius,
                  config.tireWidth*.75f+.14f,radius*.68f+.16f,.56f);
        }
    }
    const float fade = 1.f-glm::smoothstep(14.f,range,distance);
    for (auto patch : fit.patches) {
        patch.centerOpacity.w *= fade;
        instances_.push_back(patch);
    }
    if (reflections && config.id == "ural_4320") reflectCabWindows(chassis,fade,layout,state);
}

void VehiclePatchRenderer::reflectCabWindows(const glm::mat4& chassis,float fade,
                                             const VehiclePanelLayout& layout,const VehiclePanels& state) {
    // The Ural has open apertures. Place the reflection just inside the
    // frame, facing outwards, so neither the cab nor the driver view changes.
    const glm::mat3 rotation(chassis);
    const auto eye = glm::transpose(rotation)*(eye_-glm::vec3(chassis[3]));
    const auto reflectPane = [&](glm::vec3 center, glm::vec3 across, glm::vec3 up) {
        const auto normal = glm::normalize(glm::cross(up,across));
        if (glm::dot(eye-center,normal) < .05f) return;
        const auto view = glm::normalize(center-eye);
        const float sky = glm::smoothstep(-.08f,.55f,(rotation*glm::reflect(view,normal)).y);
        const float grazing = 1.f+glm::dot(view,normal);
        const float opacity = fade*(.32f+.22f*grazing*grazing);
        const auto position = glm::vec3(chassis*glm::vec4(center,1));
        instances_.push_back({{position,opacity},rotation*across,{rotation*up,.66f+.18f*sky}});
        ++reflections_;
    };
    for (unsigned i=0;i<2;++i) {
        const float side=i?1.f:-1.f;
        if (!state.brokenPane(i?VehiclePart::WindshieldRight:VehiclePart::WindshieldLeft))
            reflectPane({side*.395f,1.64f,-1.899f},{.395f,0,side*.057f},{0,.22f,-.034f});
        const auto glass=i?VehiclePart::RightGlass:VehiclePart::LeftGlass;
        if (state.brokenPane(glass)) continue;
        const auto hinge=layout.hingeTransform(VehiclePart(i),state);
        const auto up=glm::vec3(-side*.019f,.218f,0);
        const float slide=state.slide(glass);
        const auto center=glm::vec3(side*.847f,1.636f,-1.423f)-slide*up;
        reflectPane(glm::vec3(hinge*glm::vec4(center,1)),
                    glm::mat3(hinge)*glm::vec3(side*.017f,0,side*.335f),glm::mat3(hinge)*up*(1-slide));
    }
}

void VehiclePatchRenderer::draw(const glm::mat4& projectionView, glm::vec3 sky, const glm::mat4& view, double seconds) {
    const auto camera = glm::transpose(glm::mat3(view));
    for (const auto& source : smoke_) {
        for (int i = 0; i < 9; ++i) {
            const float age = glm::fract(float(std::fmod(seconds * .43, 1.0)) + source.phase + i / 9.f);
            const float size = .16f + .44f * age;
            const float opacity = source.fade * .31f * glm::smoothstep(0.f,.13f,age) * (1-age);
            const auto center = source.origin + glm::vec3(.55f*age*age + .08f*std::sin(12*age + i),
                                                          1.95f*age, .14f*std::cos(6*age + i));
            instances_.push_back({{center,opacity}, camera[0]*size, {camera[1]*size,-1.f-age}});
            ++smokePuffs_;
        }
    }
    if (instances_.empty()) return;
    ParticleDrawState state;
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glUseProgram(program_);
    glUniformMatrix4fv(projectionView_, 1, GL_FALSE, glm::value_ptr(projectionView));
    glUniform3fv(sky_, 1, glm::value_ptr(sky));
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(instances_.size()*sizeof(Patch)), instances_.data(), GL_STREAM_DRAW);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(instances_.size()));
}
}
