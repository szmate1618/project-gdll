#include "lightning_renderer.hpp"
#include "shader_program.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <random>
#include <vector>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
// Local XY on a vertical plane. One unit spans the distance to the strike.
struct Segment {
    glm::vec2 a, b;
    float strength;
};

class Bolt {
public:
    explicit Bolt(std::uint32_t seed) : random_(seed ^ 0x626f6c74u) {}

    float range(float low, float high) {
        return glm::mix(low, high, static_cast<float>(random_() >> 8) / 16777216.f);
    }

    void generate() {
        segments.reserve(128 + 6 * (32 + 16));
        const auto trunk = path<128>({range(-.16f, .16f), .95f}, {0, -.06f}, 1.f);
        // Stagger the fork roots down the channel. Each twig starts at an
        // actual vertex so it stays connected at any magnification.
        float side = range(-1, 1) < 0 ? -1.f : 1.f;
        for (int i = 0; i < 6; ++i) {
            const auto root = trunk[14 + 17 * i + random_() % 13];
            const auto tip = root + glm::vec2(side * range(.09f, .25f), -range(.07f, .24f));
            const auto fork = path<32>(root, tip, range(.52f, .79f));
            const auto joint = fork[7 + random_() % 14];
            path<16>(joint, joint + glm::vec2(side * range(-.035f, .08f), -range(.04f, .12f)), .43f);
            side = -side;
        }
    }

    std::vector<Segment> segments;

private:
    // Midpoint displacement at progressively finer scales gives a few
    // large bends with short, irregular steps between them.
    template<int Steps>
    std::array<glm::vec2, Steps + 1> path(glm::vec2 start, glm::vec2 end, float strength) {
        std::array<glm::vec2, Steps + 1> p;
        p[0] = start;
        p[Steps] = end;
        for (int step = Steps; step > 1; step /= 2) {
            for (int i = 0; i < Steps; i += step) {
                const auto d = p[i + step] - p[i];
                const float bend = step == Steps ? .15f : .27f;
                p[i + step / 2] = p[i] + d * range(.4f, .6f) + glm::vec2(-d.y, d.x) * range(-bend, bend);
            }
        }
        for (int i = 0; i < Steps; ++i) {
            const float taper = strength == 1.f ? 1.f : 1.f - .8f * float(i) / Steps;
            segments.push_back({p[i], p[i + 1], strength * taper});
        }
        return p;
    }

    std::mt19937 random_;
};
} // namespace

LightningRenderer::LightningRenderer(const std::filesystem::path& shaders) {
    program_ = createShaderProgram(shaders / "lightning.vert", shaders / "lightning.frag");
    transform_ = glGetUniformLocation(program_, "uTransform");
    intensity_ = glGetUniformLocation(program_, "uIntensity");
    fog_ = glGetUniformLocation(program_, "uFog");
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &buffer_);
}

LightningRenderer::~LightningRenderer() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

void LightningRenderer::prepare(const Camera& camera, LightningStrike strike) {
    Bolt bolt(strike.seed);
    // Pick a bearing once, then leave the plane fixed in the world even
    // if the camera turns between the primary and return strokes.
    const float yaw = glm::radians(camera.yawDegrees() + bolt.range(-26.f, 26.f));
    const auto offset = glm::vec3(std::cos(yaw), 0, std::sin(yaw)) * strike.distanceMeters();
    plane_[0] = glm::vec4(-offset.z, 0, offset.x, 0);
    plane_[1] = glm::vec4(0, glm::length(offset), 0, 0);
    plane_[3] = glm::vec4(camera.position() + offset, 1);
    bolt.generate();
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(bolt.segments.size() * sizeof(Segment)),
                 bolt.segments.data(), GL_DYNAMIC_DRAW);
    if (!segments_) {
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Segment), nullptr);
        glVertexAttribDivisor(0, 1);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, sizeof(Segment),
                              reinterpret_cast<void*>(offsetof(Segment, strength)));
        glVertexAttribDivisor(1, 1);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    segments_ = static_cast<GLsizei>(bolt.segments.size());
    seed_ = strike.seed;
}

void LightningRenderer::draw(const Camera& camera, const glm::mat4& projectionView,
                             LightningStrike strike, const Atmosphere& atmosphere) {
    glBindVertexArray(vao_);
    if (!segments_ || strike.seed != seed_) prepare(camera, strike);
    glUseProgram(program_);
    const auto transform = projectionView * plane_;
    glUniformMatrix4fv(transform_, 1, GL_FALSE, glm::value_ptr(transform));
    const float distance = glm::distance(camera.position(), glm::vec3(plane_[3]));
    const float haze = atmosphere.density * glm::max(0.f, distance - atmosphere.startDistance);
    glUniform1f(intensity_, strike.brightness * std::exp(-.5f * haze));
    const auto& fog = atmosphere.groundFog;
    glUniform3f(fog_, (fog.baseHeight - plane_[3].y) / plane_[1].y, fog.height / plane_[1].y,
                fog.density * glm::max(0.f, distance - fog.startDistance));
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, segments_);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

} // namespace viewer
