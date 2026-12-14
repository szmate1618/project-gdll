#include "player_fists.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/constants.hpp>

namespace viewer {
namespace {
using glm::vec3;
using Mesh = PlayerFistMesh::Mesh;
using Vertex = PlayerSkinVertex;
using Ring = std::array<Vertex, 8>;

float influence(const Vertex& v, int joint) {
    for (int i = 0; i < 4; ++i) if (int(v.joints[i]) == joint) return v.weights[i];
    return 0;
}

void bridge(Mesh& mesh, const Ring& a, const Ring& b) {
    for (int i = 0; i < 8; ++i) {
        const int j = (i + 1) % 8;
        mesh.insert(mesh.end(), {a[i], b[i], b[j], a[i], b[j], a[j]});
    }
}

// Palm coordinates in metres. +Y follows the fingers, +Z faces the palm.
// The knuckles fan out over the back of the hand. The thumb folds in front
// of the index and middle fingers. Mirror across the palm for the other side.
void closedFist(Mesh& mesh, const playerRig::Side& side, const Mesh& arm) {
    const auto frame = side.palmFrame();
    const auto point = [&](vec3 p) {
        return Vertex{side.wrist + frame * p, {float(side.hand), 0, 0, 0}};
    };
    const auto ring = [&](vec3 center, float width, float depth, float bend = 0.f) {
        Ring result;
        for (int i = 0; i < 8; ++i) {
            const float a = i * glm::quarter_pi<float>();
            const float z = depth * std::sin(a);
            result[i] = point(center + vec3(width * std::cos(a), -z * std::sin(bend), z * std::cos(bend)));
        }
        return result;
    };
    const auto cap = [&](const Ring& loop, vec3 tip, bool top) {
        for (int i = 0; i < 8; ++i) {
            const auto& a = loop[i];
            const auto& b = loop[(i + 1) % 8];
            mesh.insert(mesh.end(), {point(tip), top ? b : a, top ? a : b});
        }
    };
    // Preserve the eight blended wrist vertices, including their weights.
    // Sorting around their centroid keeps the seam closed during wrist roll.
    Mesh seam;
    for (const auto& v : arm) {
        if (influence(v, side.hand) == 0) continue;
        if (std::none_of(seam.begin(), seam.end(), [&](const Vertex& w) { return v.position == w.position; }))
            seam.push_back(v);
    }
    Ring wrist = ring({}, .034f, .026f);
    if (seam.size() == wrist.size()) {
        vec3 center{};
        for (const auto& v : seam) center += v.position / 8.f;
        const auto angle = [&](const Vertex& v) {
            const auto p = glm::transpose(frame) * (v.position - center);
            const float a = std::atan2(p.z, p.x);
            return a < -glm::pi<float>() / 8 ? a + glm::two_pi<float>() : a;
        };
        std::sort(seam.begin(), seam.end(), [&](const auto& a, const auto& b) { return angle(a) < angle(b); });
        std::copy(seam.begin(), seam.end(), wrist.begin());
    } else {
        cap(wrist, {0, -.015f, 0}, false);
    }
    const auto base = ring({0, .035f, -.003f}, .043f, .028f);
    const auto palm = ring({0, .081f, -.006f}, .048f, .029f);
    bridge(mesh, wrist, base);
    bridge(mesh, base, palm);
    cap(palm, {0, .104f, 0}, true);

    for (int i = 0; i < 4; ++i) {
        const float x = side.s * (i - 1.5f) * .022f;
        const float y = .112f - .004f * std::abs(i - 1) - (i == 3 ? .007f : 0);
        const auto root = ring({x * .91f, .069f, -.012f}, .012f, .013f);
        const auto knuckle = ring({x, y - .013f, -.012f}, .0126f, .016f, .45f);
        const auto curl = ring({x, y - .005f, .01f}, .0118f, .014f, 1.65f);
        const auto folded = ring({x * .94f, y - .024f, .025f}, .011f, .012f, 2.98f);
        cap(root, {x * .85f, .057f, -.01f}, false);
        bridge(mesh, root, knuckle);
        bridge(mesh, knuckle, curl);
        bridge(mesh, curl, folded);
        cap(folded, {x, y - .036f, .021f}, true);
    }
    const float x = -side.s;
    const auto thumb = ring({x * .026f, .032f, .01f}, .014f, .013f);
    const auto joint = ring({x * .036f, .057f, .024f}, .017f, .018f);
    const auto tip = ring({x * .014f, .077f, .039f}, .017f, .011f);
    cap(thumb, {x * .021f, .023f, .009f}, false);
    bridge(mesh, thumb, joint);
    bridge(mesh, joint, tip);
    cap(tip, {x * .003f, .085f, .039f}, true);
}
} // namespace

PlayerFistMesh::PlayerFistMesh(const Mesh& skin) {
    if (skin.empty() || skin.size() % 3) throw std::invalid_argument("Invalid player triangles");
    for (std::size_t i = 0; i < skin.size(); i += 3) {
        auto* group = &torso;
        for (int hand = 0; hand < 2; ++hand) {
            const playerRig::Side side(hand);
            float fingers = 0, limb = 0;
            for (int k = 0; k < 3; ++k) {
                const auto& v = skin[i + k];
                fingers += influence(v, side.hand);
                limb += influence(v, side.arm) + influence(v, side.forearm);
            }
            if (fingers > 1.55f) group = &open[hand];
            else if (limb + fingers > 1.5f) group = &arms[hand];
            if (group != &torso) break;
        }
        group->insert(group->end(), skin.begin() + i, skin.begin() + i + 3);
    }
    for (int i = 0; i < 2; ++i)
        if (!arms[i].empty()) closedFist(closed[i], playerRig::Side(i), arms[i]);
}
} // namespace viewer
