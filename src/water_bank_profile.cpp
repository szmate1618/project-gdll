#include "water_bank_profile.hpp"
#include "collision_world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace viewer {
namespace {
struct FaceSpan {
    double start = 0, end = 1;
    double height, rise; // Height extrapolated to t=0, and rise per unit t.
    double at(double t) const { return height + t * rise; }
};

double cross(glm::dvec2 a, glm::dvec2 b) { return a.x * b.y - a.y * b.x; }

// Each barycentric weight is linear along the segment. Its zero clips the
// segment to a triangle edge, and the same weights interpolate surface height.
std::optional<FaceSpan> clipFace(const StaticCollisionFace& face, glm::dvec2 from, glm::dvec2 to) {
    const auto& v = face.vertices;
    const glm::dvec2 a(v[0].x, v[0].z);
    const auto ab = glm::dvec2(v[1].x, v[1].z) - a, ac = glm::dvec2(v[2].x, v[2].z) - a;
    const double area = cross(ab, ac);
    if (std::abs(area) < 1e-12) return {};
    const auto weights = [&](glm::dvec2 p) {
        const double b = cross(p - a, ac) / area, c = cross(ab, p - a) / area;
        return glm::dvec3(1 - b - c, b, c);
    };
    const auto first = weights(from), last = weights(to);
    const glm::dvec3 y(v[0].y, v[1].y, v[2].y);
    FaceSpan span{0, 1, glm::dot(first, y), glm::dot(last - first, y)};
    for (int i = 0; i < 3; ++i) {
        const double w0 = std::abs(first[i]) < 1e-10 ? 0 : first[i];
        const double w1 = std::abs(last[i]) < 1e-10 ? 0 : last[i];
        if (w0 < 0 && w1 < 0) return {};
        if (w0 >= 0 && w1 >= 0) continue;
        const double edge = w0 / (w0 - w1);
        if (w0 < 0) span.start = std::max(span.start, edge);
        else span.end = std::min(span.end, edge);
    }
    if (span.end - span.start <= 1e-10) return {};
    return span;
}

const FaceSpan* covering(const std::vector<FaceSpan>& faces, double t) {
    for (const auto& face : faces)
        if (face.start <= t && t <= face.end) return &face;
    return nullptr;
}

// Keep creases and vertical jumps, coalescing points on the same slope.
void append(std::vector<BankShift>& profile, BankShift next) {
    if (!profile.empty()) {
        auto& last = profile.back();
        const double fraction = (last.end - last.start) / (next.end - last.start);
        const double middle = glm::mix(last.startY, next.endY, fraction);
        if (std::abs(last.endY - next.startY) < 1e-5 && std::abs(last.endY - middle) < 1e-5) {
            last.end = next.end;
            last.endY = next.endY;
            return;
        }
    }
    profile.push_back(next);
}
}

std::vector<BankShift> waterBankProfile(glm::vec2 from, glm::vec2 to,
                                       const CollisionWorld& reference, const CollisionWorld& banks) {
    const glm::vec3 lo(std::min(from.x, to.x), std::numeric_limits<float>::lowest(), std::min(from.y, to.y));
    const glm::vec3 hi(std::max(from.x, to.x), std::numeric_limits<float>::max(), std::max(from.y, to.y));
    std::vector<FaceSpan> original, decks, ground;
    std::vector<double> cuts{0, 1};
    auto collect = [&](const StaticCollisionFace& face, std::vector<FaceSpan>& spans) {
        if (auto span = clipFace(face, from, to)) {
            spans.push_back(*span);
            cuts.push_back(span->start);
            cuts.push_back(span->end);
        }
    };
    for (const auto& face : reference.staticFaces(lo, hi, false))
        if (face.terrain) collect(face, face.hardSurface ? decks : original);
    if (original.empty()) return {};
    for (const auto& face : banks.staticFaces(lo, hi, false)) collect(face, ground);
    std::sort(cuts.begin(), cuts.end());
    std::vector<BankShift> result;
    for (std::size_t i = 1; i < cuts.size(); ++i) {
        const double start = cuts[i - 1], end = cuts[i];
        if (end - start <= 1e-10) continue;
        const double mid = (start + end) / 2;
        const auto* old = covering(original, mid);
        const auto* bed = covering(ground, mid);
        if (!old || !bed) {
            append(result, {start, end, 0, 0});
            continue;
        }
        const auto* deck = covering(decks, mid);
        auto shift = [&](double t) {
            double support = bed->at(t);
            if (deck) support = std::max(support, deck->at(t));
            return support - old->at(t);
        };
        // A slab can enter the bank between triangle edges.
        if (deck) {
            const double a = bed->at(start) - deck->at(start), b = bed->at(end) - deck->at(end);
            if (a * b < 0) {
                const double t = glm::mix(start, end, a / (a - b));
                append(result, {start, t, shift(start), shift(t)});
                append(result, {t, end, shift(t), shift(end)});
                continue;
            }
        }
        append(result, {start, end, shift(start), shift(end)});
    }
    if (std::none_of(result.begin(), result.end(), [](const auto& s) {
            return std::abs(s.startY) > 1e-4 || std::abs(s.endY) > 1e-4;
        })) result.clear();
    return result;
}
}
