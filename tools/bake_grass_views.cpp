// Offline artwork for the terrain shader. All positions are in world X/Z
// metres until projection. The overhead tile and all 16 side views share blades.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <random>
#include <vector>

namespace {
using glm::vec2;
constexpr int side = 512, samples = 4, extent = side * samples;
constexpr int columns = 4, views = columns * columns;
constexpr float tau = 6.28318530718f, metres = 4.f, pixels = extent / metres;

vec2 direction(float angle) { return {std::cos(angle), std::sin(angle)}; }

struct Blade {
    vec2 root, lean, bend;
    float height, width, brightness;
    bool seedHead;
};

std::vector<Blade> meadow(std::mt19937& rng) {
    const auto random = [&] { return float(rng() >> 8) / 16777216.f; };
    const auto disk = [&](float radius) {
        const float distance = std::sqrt(random()) * radius;
        return direction(random() * tau) * distance;
    };
    std::vector<Blade> blades;
    for (int clump = 0; clump < 355; ++clump) {
        const vec2 center{random() * metres, random() * metres};
        const auto flow = disk(.035f);
        const float height = .075f + random() * .068f, radius = .07f + random() * .075f;
        const float light = .75f + random() * .3f;
        const int clusters = 28 + int(rng() % 36);
        for (int cluster = 0; cluster < clusters; ++cluster) {
            const auto offset = disk(radius);
            const float taper = 1.f - .36f * glm::dot(offset, offset) / (radius * radius);
            const float tuft = height * taper * (.85f + .35f * random());
            for (int i = 0; i < 4; ++i) {
                const auto lean = flow + offset * .27f + disk(.042f);
                const float length = tuft * (.48f + random() * .65f);
                const bool seed = i == 0 && random() < .042f;
                blades.push_back({center + offset + disk(.013f), lean, disk(.025f), length * (seed ? 1.24f : 1.f),
                                  .0028f + random() * .0039f, light * (.60f + .41f * random()), seed});
            }
        }
    }
    // A lower, less saturated layer fills some of the gaps between clumps.
    for (int i = 0; i < 11000; ++i)
        blades.push_back({{random() * metres, random() * metres}, disk(.065f), disk(.02f),
                          .018f + random() * .039f, .0035f + random() * .004f, .34f + random() * .29f, false});
    return blades;
}

struct Point {
    vec2 pixel;
    float height, light;
};

struct Tile {
    std::vector<float> depth = std::vector<float>(extent * extent, -1.f);
    std::vector<float> light;

    void stroke(Point a, Point b, float radius) {
        const vec2 delta = b.pixel - a.pixel;
        const float inverse = 1.f / std::max(.00001f, glm::dot(delta, delta));
        const auto lo = glm::ivec2(glm::floor(glm::min(a.pixel, b.pixel) - radius));
        const auto hi = glm::ivec2(glm::ceil(glm::max(a.pixel, b.pixel) + radius));
        for (int y = lo.y; y <= hi.y; ++y) for (int x = lo.x; x <= hi.x; ++x) {
            const vec2 offset = vec2(x + .5f, y + .5f) - a.pixel;
            const float t = std::clamp(glm::dot(offset, delta) * inverse, 0.f, 1.f);
            const auto diff = offset - delta * t;
            if (glm::dot(diff, diff) > radius * radius) continue;
            // Wrap before the depth test, including negative coordinates.
            const auto index = (unsigned(y) % extent) * extent + unsigned(x) % extent;
            const float height = a.height + (b.height - a.height) * t;
            if (height < depth[index]) continue;
            depth[index] = height;
            light[index] = a.light + (b.light - a.light) * t;
        }
    }

    void paint(const Blade& blade, vec2 ray) {
        Point previous{};
        for (int step = 0; step <= 12; ++step) {
            const float s = step / 12.f, t = s * (1.15f - .15f * s);
            const float height = blade.height * t;
            const auto p = blade.root + blade.lean * (s * s) + blade.bend * (s * (1.f - s) * 1.6f);
            // The plane 5.2 cm above the roots minimizes ghosting during turns.
            const auto uv = (p + ray * ((height - .052f) * 2.45f)) * pixels;
            const float shade = (.48f + std::min(.55f, height * 5.5f)) * blade.brightness;
            const bool seed = blade.seedHead && step >= 11;
            const Point current{uv, height, seed ? .98f : .055f + (.1f + .89f * t) * shade};
            const float radius = seed ? .0036f : .5f * blade.width * (1.f - .86f * s * s);
            // Foreshortened tips need a wider brush to survive mip filtering.
            const float brush = ray == vec2(0.f) ? std::max(.82f, 1.65f * pixels * radius)
                                                 : std::max(.32f, pixels * radius);
            if (step) stroke(previous, current, brush);
            previous = current;
        }
    }

    std::uint8_t resolve(int x, int y) const {
        float total = 0;
        for (int j = 0; j < samples; ++j) for (int i = 0; i < samples; ++i)
            total += light[(y * samples + j) * extent + x * samples + i];
        return std::uint8_t(std::clamp(int(255.f * total / (samples * samples) + .5f), 0, 255));
    }
};

// Keep the overhead tips sharp and soften the gaps between clumps with
// their silhouettes averaged over all azimuths. This stays in the bake so
// the overhead tile has no preferred direction and needs only one lookup.
void finishOverhead(std::vector<std::uint8_t>& overhead, const std::vector<std::uint8_t>& atlas) {
    const auto mean = [](const auto& data) {
        return float(std::accumulate(data.begin(), data.end(), 0.0) / data.size());
    };
    const float topMean = mean(overhead), sideMean = mean(atlas);
    for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
        float sum = 0.f;
        for (int view = 0; view < views; ++view)
            sum += atlas[(view / columns * side + y) * (side * columns) + view % columns * side + x];
        auto& tip = overhead[y * side + x];
        // Match clump contrast and the side atlas' average brightness.
        const float relief = .65f * (tip - topMean) + .52f * (sum / views - sideMean);
        tip = std::uint8_t(std::clamp(sideMean + relief + .5f, 0.f, 255.f));
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: bake_grass_views grass_views.png grass_overhead.png\n";
        return 2;
    }
    std::mt19937 rng(764432);
    const auto blades = meadow(rng);
    std::vector<float> soil(extent * extent);
    for (auto& sample : soil) sample = .15f + float(rng() >> 8) * (.16f / 16777216.f);
    constexpr int width = side * columns;
    std::vector<std::uint8_t> atlas(width * width);
    const auto paint = [&](vec2 ray, std::uint8_t* output, int stride) {
        Tile tile;
        tile.light = soil;
        for (const auto& blade : blades) tile.paint(blade, ray);
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x)
            output[y * stride + x] = tile.resolve(x, y);
    };
    for (int view = 0; view < views; ++view) {
        const int first = (view / columns * width + view % columns) * side;
        paint(direction(tau * view / views), atlas.data() + first, width);
    }
    // Orthographic overhead projection keeps each blade at its true X/Z.
    std::vector<std::uint8_t> overhead(side * side);
    paint(vec2(0.f), overhead.data(), side);
    finishOverhead(overhead, atlas);
    return stbi_write_png(argv[1], width, width, 1, atlas.data(), width) &&
           stbi_write_png(argv[2], side, side, 1, overhead.data(), side) ? 0 : 1;
}
