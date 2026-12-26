#include "affine_transform.hpp"
#include "skinning_palette.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <random>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void poseConstruction() {
    const glm::vec3 center(3104.5f, -31, -214.25f), size(-2, .125f, 4);
    const auto rotation = glm::angleAxis(1.3f, glm::normalize(glm::vec3(3, -2, 1)));
    const auto scaled = glm::scale(viewer::poseTransform(center, rotation), size);
    require(scaled[3] == glm::vec4(center, 1), "TRS scaled the translation");
    const glm::vec3 p(.125f, 2, -11);
    require(glm::distance(glm::vec3(scaled * glm::vec4(p, 1)), center + rotation * (size * p)) < .001f,
            "Wrong rotation or scale order");
}

void offsetPose() {
    // Packed GLM matrices can start between SIMD boundaries.
    struct alignas(32) Buffer {
        float before = 7;
        glm::mat4 pose[2]{glm::mat4(1), glm::mat4(2)};
        float after = 9;
    } buffer;
    viewer::AnimatedModel model;
    model.skeleton.resize(2);
    model.skeleton[0].inverseBind[3] = {10, -5, 6, 1};
    model.skeleton[1].inverseBind[0] = {-2, 1, .5f, 0};
    const auto first = buffer.pose[0] * model.skeleton[0].inverseBind;
    const auto second = buffer.pose[1] * model.skeleton[1].inverseBind;
    viewer::applyInverseBinds(model, buffer.pose, buffer.pose);
    require(buffer.pose[0] == first && buffer.pose[1] == second, "Incorrect offset pose");
    require(buffer.before == 7 && buffer.after == 9, "Pose conversion overwrote its neighbors");
}

void palettes() {
    viewer::AnimatedModel model;
    viewer::applyInverseBinds(model, nullptr, nullptr);
    std::mt19937 rng(3928);
    std::uniform_real_distribution<float> value(-3.f, 3.f);
    for (const int count : {1, 2, 3, 25, 34, 65, 4097}) {
        model.skeleton.resize(count);
        std::vector<glm::mat4> pose(count), expected(count);
        for (int i = 0; i < count; ++i) {
            auto& bind = model.skeleton[i].inverseBind;
            // Include reflected, sheared and collapsed bases, large offsets
            // and a left operand whose last row is not exactly affine.
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 3; ++row) {
                    pose[i][column][row] = value(rng) * (column == 3 ? 1000 : 1);
                    bind[column][row] = value(rng);
                }
                pose[i][column].w = i % 2 ? value(rng) : float(column == 3);
            }
            if (i % 5 == 0) bind[0] = glm::vec4(0);
            expected[i] = pose[i] * bind;
            require(viewer::affineProduct(pose[i], bind) == expected[i], "Portable product differs from GLM");
        }
        const viewer::SkinningPalette palette(model, pose);
        require(palette.bones == expected, "Dispatched product differs from GLM");
        viewer::applyInverseBinds(model, pose.data(), pose.data());
        require(pose == expected, "In-place conversion corrupted a pose");
    }
    try {
        viewer::SkinningPalette wrong(model, {});
        throw std::runtime_error("Mismatched pose was accepted");
    } catch (const std::invalid_argument&) {}
}
} // namespace

int main() {
    poseConstruction();
    offsetPose();
    palettes();
}
