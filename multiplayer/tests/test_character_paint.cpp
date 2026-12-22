#include "client/character_canvas.hpp"
#include "client/character_paint.hpp"
#include "player_model.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;

void occlusion() {
    // Two overlapping triangles. The farther one must remain hidden even
    // when the front one is an unpaintable garment.
    std::vector<CharacterVertex> triangles;
    for (float z : {0.f, .2f}) {
        triangles.push_back({{-.2f, 0, z}, {0, 0}, 0});
        triangles.push_back({{ .2f, 0, z}, {1, 0}, 0});
        triangles.push_back({{0, .4f, z}, {.5f, 1}, 0});
    }
    const auto pick = [&] { return pickCharacter(triangles, {0, .1f, 1}, {0, 0, -3}); };
    const auto hit = pick();
    if (!hit || glm::distance(*hit, {0, .1f, .2f}) > 1e-5f)
        throw std::runtime_error("Brush missed the nearest visible triangle");
    for (int i = 3; i < 6; ++i) triangles[i].garment.a = 1;
    if (pick()) throw std::runtime_error("Brush passed through a garment");
    if (pickCharacter(triangles, {0, .1f, -1}, {0, 0, 1}))
        throw std::runtime_error("Brush selected a culled back face");
}

void surfaceCoverage() {
    CharacterMesh mesh(viewer::playerModel({}, {}));
    auto& vertices = mesh.vertices;
    vertices.resize(mesh.openCount());
    CharacterCanvas canvas;
    struct Sample { glm::vec3 position; const std::uint8_t* texel; };
    std::vector<Sample> samples;
    for (std::size_t i = 0; i < vertices.size(); i += 3) {
        const auto& a = vertices[i];
        if (a.garment.a != 0) continue;
        const auto& b = vertices[i+1];
        const auto& c = vertices[i+2];
        const auto& image = canvas.painting().at(int(a.face));
        const auto uv = (a.uv + b.uv + c.uv) / 3.f;
        const int x = std::clamp(int(uv.x * image.width), 0, image.width - 1);
        const int y = std::clamp(int(uv.y * image.height), 0, image.height - 1);
        samples.push_back({(a.position + b.position + c.position) / 3.f, image.rgba.data() + 4*(x + image.width*y)});
    }
    if (samples.empty()) throw std::runtime_error("No paintable model surfaces");

    // Give each dab a unique color. Compare the rendered triangle centers
    // in metres, independently of the layer and scale chosen for each one.
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const CharacterCanvas::Color color{std::uint8_t(i), std::uint8_t(i >> 8), 211, 255};
        canvas.setBrushColor(color);
        paintCharacter(canvas, vertices, samples[i].position);
        for (const auto& other : samples) {
            const float distance = glm::distance(samples[i].position, other.position);
            const bool painted = std::equal(color.begin(), color.end(), other.texel);
            if (!painted && distance < .5f * CharacterCanvas::brushRadius)
                throw std::runtime_error("Brush missed nearby skin at a texture seam");
            if (painted && distance > 2 * CharacterCanvas::brushRadius)
                throw std::runtime_error("Distant body parts share a paint texel");
        }
    }
    std::cout << "Checked brush coverage on " << samples.size() << " player triangles\n";
}
} // namespace

int main() {
    try { occlusion(); surfaceCoverage(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
