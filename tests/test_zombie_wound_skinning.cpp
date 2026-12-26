#include "zombie_layer.hpp"

#include <stdexcept>

namespace {
using namespace viewer;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

AnimatedModel mesh() {
    AnimatedModel asset;
    asset.skeleton.resize(8);
    for (auto& bone : asset.skeleton) bone.name = "spine";
    asset.ragdollBones[std::size_t(RagdollPart::torso)] = 0;
    // Each of the three joint sequences occurs nine times across two
    // primitives, giving one full batch and one leftover per sequence.
    for (int p = 0; p < 2; ++p) {
        auto& primitive = asset.model.primitives.emplace_back();
        auto& animation = asset.animation.emplace_back();
        for (int t = 0; t < 5 - p; ++t) {
            for (int corner = 0; corner < 3; ++corner) {
                Vertex vertex;
                vertex.position = {float(p * 20 + t * 3 + (corner == 1)), float(corner == 2), 0};
                primitive.indices.push_back(static_cast<std::uint32_t>(primitive.vertices.size()));
                primitive.vertices.push_back(vertex);
                auto& skin = animation.skinning.emplace_back();
                if (corner == 0) {
                    skin.joints = {2};
                    skin.weights = {1};
                } else if (corner == 1) {
                    const float weight = (p * 5 + t + 1) / 32.f;
                    skin.joints = {3, 0, 0, 2, 0, 0, 0, 3};
                    skin.weights = {weight, 0, 0, .5f, 0, 0, 0, .5f - weight};
                } else {
                    skin.joints = {7, 5, 6, 3, 2, 1, 0, 4};
                    skin.weights.fill(.125f);
                }
            }
        }
    }
    return asset;
}

void checkPoints(const AnimatedModel& asset, const ZombieWoundGeometry& geometry) {
    std::vector<glm::mat4> pose(asset.skeleton.size(), glm::mat4(1));
    for (std::size_t i = 0; i < pose.size(); ++i) {
        const float k = float(i) + .25f;
        pose[i][0] = {-k, .07f * k, .13f, 0};
        pose[i][1] = {k + .1f, 2, k, 0};
        pose[i][3] = {k * 1.3f, k * k, -k, 1};
    }
    const auto point = [&](std::size_t p, std::size_t v) {
        const auto& skin = asset.animation[p].skinning[v];
        const auto bind = glm::vec4(asset.model.primitives[p].vertices[v].position, 1);
        glm::vec4 total(0);
        for (std::size_t i = 0; i < skin.weights.size(); ++i)
            total += pose[skin.joints[i]] * bind * skin.weights[i];
        return glm::vec3(total);
    };
    const auto triangles = zombieWoundTriangles(asset, geometry, nullptr, pose);
    require(triangles.size() == 9 + geometry.closures.size(), "Missing triangles");
    std::size_t i = 0;
    for (std::size_t p = 0; p < asset.model.primitives.size(); ++p)
        for (auto v : asset.model.primitives[p].indices) {
            require(triangles[i/3][i%3] == point(p, v), "Vertex, weight or triangle order changed");
            ++i;
        }
    for (const auto& face : geometry.closures)
        for (const auto& v : face) {
            require(triangles[i/3][i%3] == point(v.primitive, v.vertex), "Closure used the wrong vertex");
            ++i;
        }
}

void checkDamage(const AnimatedModel& asset, const ZombieWoundGeometry& geometry) {
    const std::vector<glm::mat4> pose(asset.skeleton.size(), glm::mat4(1));
    ZombieInstance actor;
    actor.transform = glm::mat4(1);
    ZombieWound hole;
    hole.removedTriangles.resize(geometry.triangleCount);
    hole.removedTriangles[5] = 1;
    hole.vertexMask.resize(4);
    hole.vertexMask[1] = 0x80; // First vertex of the second primitive.
    const auto hit = [&](const ZombieWound* wound, float x) {
        float distance = 0;
        return zombieWoundRay(asset, geometry, wound, actor, pose, {x, .25f, 2}, {0, 0, -1}, distance)
            && distance == 2;
    };
    require(hit(nullptr, 20.25f), "Missed intact surface");
    require(!hit(&hole, 20.25f), "Removed face or rim still obstructs the ray");
    require(hit(&hole, 23.25f) && hit(nullptr, 20.25f), "Damage leaked into another triangle or actor");
    require(zombieWoundTriangles(asset, geometry, &hole, pose).size() == 16, "Melee and ray masks disagree");
}
} // namespace

int main() {
    const auto asset = mesh();
    const auto geometry = prepareZombieWoundRegion(asset, ZombieWoundRegion::torso);
    require(geometry.closures.size() == 9, "Fixture needs an independent closure for each triangle");
    checkPoints(asset, geometry);
    checkDamage(asset, geometry);
    // A render-only surface has no precomputed query data.
    checkPoints(asset, prepareZombieWoundSurface(asset));
}
