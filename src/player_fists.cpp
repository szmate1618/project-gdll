#include "player_fists.hpp"
#include "../assets/player/work_gloves.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/constants.hpp>

namespace viewer {
PlayerFistMesh::Mesh PlayerFistMesh::grip(int index) const {
    const playerRig::Side side(index);
    const auto frame = side.palmFrame();
    auto hand = open[index];
    for (auto& vertex : hand) {
        auto p = glm::transpose(frame) * (vertex.position-side.wrist);
        const float length = p.y-.093f;
        if (length <= 0) continue;
        constexpr float radius = .042f;
        const float angle = length/radius;
        p.y = .093f + (radius-p.z)*std::sin(angle);
        p.z = radius - (radius-p.z)*std::cos(angle);
        vertex.position = side.wrist + frame*p;
    }
    return hand;
}

namespace {
using glm::vec3;
using Mesh = PlayerFistMesh::Mesh;
using Vertex = PlayerSkinVertex;
using Ring = std::array<Vertex, 8>;

float influence(const Vertex& v, int joint) {
    for (int i = 0; i < 4; ++i) if (int(v.joints[i]) == joint) return v.weights[i];
    return 0;
}

void bridge(Mesh& mesh, const Ring& a, const Ring& b, glm::vec4 garment = {}) {
    for (int i = 0; i < 8; ++i) {
        const int j = (i + 1) % 8;
        for (auto v : {a[i], b[i], b[j], a[i], b[j], a[j]}) {
            v.garment = garment;
            v.fabric = 0; // A cuff or glove replaces any underlying shirt panel.
            mesh.push_back(v);
        }
    }
}

// The generator cuts the packed bind mesh. Check its corner mapping before
// replacing any triangles so a different development rig can still draw bare.
template<std::size_t N, std::size_t F>
std::optional<Ring> fitGlove(const Mesh& skin, Mesh& open, Mesh& strip, const playerRig::Side& side,
                             const PlayerOutfit& outfit,
                             const gloves::Point (&points)[N], const gloves::Panel (&panels)[F],
                             const gloves::Anchor (&rim)[8]) {
    const auto* sleeve = outfit.longSleeve();
    const auto underCuff = sleeve ? glm::vec4(outfit.sleeveColor(), 1) : glm::vec4(0);
    if (!outfit.glove) {
        for (auto& v : strip) v.garment = underCuff;
        return {};
    }
    const auto& style = *outfit.glove;
    if (open.size() != 3 * F || strip.size() != 48) return {};
    std::array<Vertex, N> shell;
    for (std::size_t i = 0; i < N; ++i) {
        if (points[i].source >= skin.size()) return {};
        shell[i] = skin[points[i].source];
        if (!influence(shell[i], side.hand)) return {};
    }
    for (std::size_t i = 0; i < open.size(); ++i)
        if (open[i].position != shell[panels[i/3].corners[i%3]].position) return {};

    const auto onStrip = [&](const Vertex& point) {
        return std::any_of(strip.begin(), strip.end(), [&](const Vertex& v) {
            return v.position == point.position && v.joints == point.joints && v.weights == point.weights;
        });
    };
    Ring forearm, wrist;
    for (std::size_t i = 0; i < wrist.size(); ++i) {
        if (rim[i].forearm >= skin.size()) return {};
        forearm[i] = skin[rim[i].forearm];
        wrist[i] = shell[rim[i].wrist];
        if (!onStrip(forearm[i]) || !onStrip(wrist[i]) || influence(forearm[i], side.forearm) != 1.f ||
            glm::distance(wrist[i].position, forearm[i].position) <= gloves::cuff[0].distance) return {};
    }
    std::array<bool, N> covered{};
    for (const auto& panel : panels)
        if (!style.fingerless || !panel.tip)
            for (auto index : panel.corners) covered[index] = true;
    const float extra = style.thickness - gloves::padding;
    for (std::size_t i = 0; i < N; ++i) {
        if (!covered[i]) continue;
        const auto& p = points[i];
        shell[i].position += p.offset + glm::normalize(p.offset) * (extra * p.scale);
    }
    open.clear();
    for (const auto& panel : panels) {
        for (auto index : panel.corners) {
            auto v = shell[index];
            if (!style.fingerless || !panel.tip) {
                v.garment = glm::vec4(outfit.gloveColor(panel.material), 1);
                v.fabric = 0;
            }
            open.push_back(v);
        }
    }

    // Replace the last strip of forearm, including the uncovered portion.
    // Every band shares its edges with the next, even when the wrist rolls.
    strip.clear();
    Ring previous = forearm;
    for (const auto& band : gloves::cuff) {
        Ring next;
        for (std::size_t i = 0; i < wrist.size(); ++i) {
            const auto& base = wrist[i];
            const auto& end = forearm[i];
            auto& v = next[i];
            v = shell[rim[i].wrist];
            if (band.distance == 0) continue; // Exact seam in both hand poses.
            const float t = band.distance / glm::distance(base.position, end.position);
            const auto outward = glm::normalize(v.position - base.position);
            const float padding = band.padding > 0 ? band.padding + extra : 0;
            v.position = glm::mix(base.position, end.position, t) + padding * outward;
            const float hand = (1 - t) * influence(base, side.hand);
            v.joints = {side.hand, side.forearm, 0, 0};
            v.weights = {hand, 1 - hand, 0, 0};
        }
        bridge(strip, previous, next, band.padding > 0 ? glm::vec4(outfit.gloveColor(band.material), 1) : underCuff);
        previous = next;
    }
    return previous;
}

// Other rigs still attach the unpadded fist to their blended wrist, when
// possible. Use the same order as the generator's palm-space loop.
std::optional<Ring> bareWrist(const Mesh& arm, const playerRig::Side& side) {
    Mesh seam;
    for (const auto& v : arm) {
        if (influence(v, side.hand) == 0) continue;
        if (std::none_of(seam.begin(), seam.end(), [&](const Vertex& w) { return v.position == w.position; }))
            seam.push_back(v);
    }
    Ring wrist;
    if (seam.size() != wrist.size()) return {};
    vec3 center{};
    for (const auto& v : seam) center += v.position / 8.f;
    const auto frame = glm::transpose(side.palmFrame());
    const auto angle = [&](const Vertex& v) {
        const auto p = frame * (v.position - center);
        const float a = std::atan2(p.z, p.x);
        return a < -glm::pi<float>() / 8 ? a + glm::two_pi<float>() : a;
    };
    std::sort(seam.begin(), seam.end(), [&](const auto& a, const auto& b) { return angle(a) < angle(b); });
    std::copy(seam.begin(), seam.end(), wrist.begin());
    return wrist;
}

// Palm coordinates in metres. +Y follows the fingers, +Z faces the palm.
// The knuckles fan out over the back of the hand. The thumb folds in front
// of the index and middle fingers. Mirror across the palm for the other side.
void closedFist(Mesh& mesh, const playerRig::Side& side, const Mesh& arm, const std::optional<Ring>& fitted,
                const PlayerOutfit& outfit) {
    const auto* style = outfit.glove;
    const auto cloth = [&](gloves::Material material, bool tip = false) {
        return fitted && !(tip && style->fingerless) ? glm::vec4(outfit.gloveColor(material), 1) : glm::vec4(0);
    };
    const auto frame = side.palmFrame();
    const auto point = [&](vec3 p) {
        return Vertex{side.wrist + frame * p, {float(side.hand), 0, 0, 0}};
    };
    const auto ring = [&](vec3 center, float width, float depth, float bend = 0.f, bool tip = false) {
        if (fitted && !(tip && style->fingerless)) {
            width += style->thickness * (width > .03f ? 1.f : .35f);
            depth += style->thickness;
        }
        Ring result;
        for (int i = 0; i < 8; ++i) {
            const float a = i * glm::quarter_pi<float>();
            const float z = depth * std::sin(a);
            result[i] = point(center + vec3(width * std::cos(a), -z * std::sin(bend), z * std::cos(bend)));
        }
        return result;
    };
    const auto cap = [&](const Ring& loop, vec3 tip, bool top, glm::vec4 color) {
        for (int i = 0; i < 8; ++i) {
            const auto& a = loop[i];
            const auto& b = loop[(i + 1) % 8];
            for (auto v : {point(tip), top ? b : a, top ? a : b}) {
                v.garment = color;
                mesh.push_back(v);
            }
        }
    };
    const auto seam = fitted ? fitted : bareWrist(arm, side);
    const auto wrist = seam ? *seam : ring({}, .034f, .026f);
    if (!seam) cap(wrist, {0, -.015f, 0}, false, {});
    const auto base = ring({0, .035f, -.003f}, .043f, .028f);
    const auto palm = ring({0, .081f, -.006f}, .048f, .029f);
    bridge(mesh, wrist, base, cloth(gloves::canvas));
    bridge(mesh, base, palm, cloth(gloves::suede));
    cap(palm, {0, .104f, 0}, true, cloth(gloves::leather));

    for (int i = 0; i < 4; ++i) {
        const float x = side.s * (i - 1.5f) * .022f;
        const float y = .112f - .004f * std::abs(i - 1) - (i == 3 ? .007f : 0);
        const auto root = ring({x * .91f, .069f, -.012f}, .012f, .013f);
        const auto knuckle = ring({x, y - .013f, -.012f}, .0126f, .016f, .45f);
        const auto curl = ring({x, y - .005f, .01f}, .0118f, .014f, 1.65f);
        const auto folded = ring({x * .94f, y - .024f, .025f}, .011f, .012f, 2.98f, true);
        cap(root, {x * .85f, .057f, -.01f}, false, cloth(gloves::rubber));
        bridge(mesh, root, knuckle, cloth(gloves::canvas));
        bridge(mesh, knuckle, curl, cloth(gloves::rubber));
        bridge(mesh, curl, folded, cloth(gloves::leather, true));
        cap(folded, {x, y - .036f, .021f}, true, cloth(gloves::rubber, true));
    }
    const float x = -side.s;
    const auto thumb = ring({x * .026f, .032f, .01f}, .014f, .013f);
    const auto joint = ring({x * .036f, .057f, .024f}, .017f, .018f);
    const auto tip = ring({x * .014f, .077f, .039f}, .017f, .011f, 0, true);
    cap(thumb, {x * .021f, .023f, .009f}, false, cloth(gloves::rubber));
    bridge(mesh, thumb, joint, cloth(gloves::canvas));
    bridge(mesh, joint, tip, cloth(gloves::leather, true));
    cap(tip, {x * .003f, .085f, .039f}, true, cloth(gloves::rubber, true));
}
} // namespace

PlayerFistMesh::PlayerFistMesh(Mesh skin, const PlayerOutfit& outfit) {
    if (skin.empty() || skin.size() % 3) throw std::invalid_argument("Invalid player triangles");
    const bool compatible = fitPlayerClothing(skin, outfit);
    std::array<Mesh, 2> strips;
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
            else if (limb + fingers > 1.5f) group = fingers > 0 ? &strips[hand] : &arms[hand];
            if (group != &torso) break;
        }
        group->insert(group->end(), skin.begin() + i, skin.begin() + i + 3);
    }
    for (int i = 0; i < 2; ++i) {
        const playerRig::Side side(i);
        auto& strip = strips[i];
        std::optional<Ring> wrist;
        if (compatible) {
            wrist = i == 0 ?
                fitGlove(skin, open[i], strip, side, outfit, gloves::leftPoints, gloves::leftPanels, gloves::leftRim) :
                fitGlove(skin, open[i], strip, side, outfit, gloves::rightPoints, gloves::rightPanels, gloves::rightRim);
        }
        arms[i].insert(arms[i].end(), strip.begin(), strip.end());
        if (!arms[i].empty()) closedFist(closed[i], side, arms[i], wrist, outfit);
    }
}
} // namespace viewer
