#include "ground_texture.hpp"
#include "surface_noise.hpp"

#include <stb_image.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace viewer {

namespace {
std::vector<float> grass(const std::filesystem::path& image) {
    int width = 0, height = 0, channels = 0;
    if (!stbi_info(image.u8string().c_str(), &width, &height, &channels) ||
        width != 1024 || height != 1024)
        throw std::runtime_error("Expected 1K terrain grass texture: " + image.string());
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load(image.u8string().c_str(), &width, &height, &channels, 3), stbi_image_free);
    if (!pixels) throw std::runtime_error("Cannot decode terrain grass texture: " + image.string());

    // Normalize in linear light, preserving the satellite image's color and
    // average brightness.
    std::array<float, 256> linear{};
    for (std::size_t i = 0; i < linear.size(); ++i) {
        const float value = static_cast<float>(i) / 255.0f;
        linear[i] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
    }
    const auto count = static_cast<std::size_t>(width) * height;
    std::vector<float> luminance(count);
    double sum = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto* rgb = pixels.get() + i * 3;
        luminance[i] = .2126f * linear[rgb[0]] + .7152f * linear[rgb[1]] + .0722f * linear[rgb[2]];
        sum += luminance[i];
    }
    const float mean = std::max(static_cast<float>(sum / count), .001f);
    // Short, sloping strokes in the existing repeating detail map. Keep both
    // coordinates periodic so the texture and its normals tile at every mip.
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        const int bend = int(48.f*surface::noise(x,y,width,8));
        const int u = (x+y+bend) & (width-1);
        const float stroke = surface::noise(u,y,width,64,32);
        const float straw = glm::smoothstep(.59f,.69f,stroke);
        auto& sample = luminance[y*width+x];
        sample = std::clamp(.65f*sample/mean + .35f + .44f*(stroke-.5f) + .21f*(straw-.25f), .5f, 1.5f);
    }
    return luminance;
}

using surface::noise;
using surface::randomAt;

std::vector<float> road(GroundSurface surface, int size) {
    std::vector<float> values(size*size);
    for (int y=0; y<size; ++y) for (int x=0; x<size; ++x) {
        const float grain = randomAt(x,y,size) - .5f;
        const float grit = noise(x,y,size,128) - .5f;
        const float dust = noise(x,y,size,16) - .5f;
        float value = 1.f + .52f*grain + .24f*grit + .14f*dust;
        if (surface == GroundSurface::Dirt)
            value = 1.f + .27f*grain + .31f*grit + .36f*dust + .23f*(noise(x,y,size,64)-.5f);
        if (surface == GroundSurface::Gravel) {
            // Rounded, randomly tinted aggregate with darker gaps.
            float nearest = 2.f, tint = 0;
            const auto p = glm::vec2(x,y) * (64.f/size);
            for (int j=int(p.y)-1; j<=int(p.y)+1; ++j) for (int i=int(p.x)-1; i<=int(p.x)+1; ++i) {
                const auto delta = p - glm::vec2(i,j) - glm::vec2(randomAt(i,j,64), randomAt(i+23,j+7,64));
                const float d = glm::dot(delta,delta);
                if (d < nearest) { nearest = d; tint = randomAt(i+5,j+31,64); }
            }
            value = 1.06f + .46f*(tint-.5f) + .28f*grain - .4f*glm::smoothstep(.07f,.45f,nearest);
        }
        values[y*size+x] = value;
    }
    if (surface == GroundSurface::Asphalt) {
        // Thin meandering cracks with a darker core. Subpixel coverage
        // keeps diagonal segments connected across the tile seam.
        for (int line=0; line<8; ++line) {
            glm::vec2 p(randomAt(line,41,64)*size, randomAt(line,15,64)*size);
            float angle = 6.28f*randomAt(line,5,64);
            for (int i=0; i<96; ++i) {
                if (i%7 == 0) angle += (randomAt(line,i,128)-.5f)*1.5f;
                const float direction = angle + (randomAt(i,line,128)-.5f)*1.3f;
                p += glm::vec2(std::cos(direction), std::sin(direction));
                const float strength = .82f * (1.f - glm::smoothstep(20.f,48.f,float(std::abs(i-48))));
                for (int y=int(std::floor(p.y)); y<=int(std::floor(p.y))+1; ++y)
                    for (int x=int(std::floor(p.x)); x<=int(std::floor(p.x))+1; ++x) {
                        auto& value = values[((y+size)%size)*size + (x+size)%size];
                        const float d = glm::distance(p, glm::vec2(x,y));
                        value = std::min(value, 1.f - strength*(1.f-glm::smoothstep(.42f,1.27f,d)));
                    }
            }
        }
    }
    return values;
}

auto loadGrassImage(const std::filesystem::path& image, int width, int height) {
    int w = 0, h = 0, channels = 0;
    if (!stbi_info(image.u8string().c_str(), &w, &h, &channels) || w != width || h != height || channels != 1)
        throw std::runtime_error("Expected " + std::to_string(width) + "x" + std::to_string(height) +
                                 " grayscale grass image: " + image.string());
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load(image.u8string().c_str(), &w, &h, &channels, 1), stbi_image_free);
    if (!pixels) throw std::runtime_error("Cannot decode grass image: " + image.string());
    return pixels;
}
} // namespace

GrassViews loadGrassViews(const std::filesystem::path& directory) {
    const auto terrain = directory.parent_path() / "assets/terrain";
    constexpr int side = GrassViews::side, columns = 4;
    constexpr int width = side * columns, height = side * (GrassViews::azimuths / columns);
    const auto atlas = loadGrassImage(terrain / "grass_views.png", width, height);
    const auto overhead = loadGrassImage(terrain / "grass_overhead.png", side, side);

    // Split the atlas before generating mipmaps so opposite sides wrap
    // within the same patch. The last pair blends back into layer zero.
    GrassViews result;
    result.pixels.reserve(side * side * GrassViews::count);
    const auto origin = [&](int view) {
        return atlas.get() + side * ((view / columns) * width + view % columns);
    };
    for (int view = 0; view < GrassViews::azimuths; ++view) {
        const auto* first = origin(view);
        const auto* next = origin((view + 1) % GrassViews::azimuths);
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
            const int i = y * width + x;
            result.pixels.emplace_back(first[i], next[i]);
        }
    }
    // Keep the overhead tile in the same BC5 array and sampler. Only R is read.
    for (int i = 0; i < side * side; ++i) result.pixels.emplace_back(overhead.get()[i], 0);
    return result;
}

GroundTexture makeGroundTexture(GroundSurface surface, const std::filesystem::path& directory) {
    const bool terrain = surface == GroundSurface::Grass;
    const int size = terrain ? 1024 : 512;
    const auto values = terrain ? grass(directory.parent_path() / "assets/terrain/Grass004_1K-JPG_Color.jpg")
                                : road(surface,size);
    const auto at = [&](int x, int y) { return values[(y&(size-1))*size + (x&(size-1))]; };
    // Pack linear luminance, X/Z normal offsets and an independent broad
    // pattern. The shader samples alpha at a much larger world scale.
    std::vector<glm::u8vec4> pixels(size*size);
    for (int y=0; y<size; ++y) for (int x=0; x<size; ++x) {
        const float patches = .55f*noise(x,y,size,8) + .25f*noise(x,y,size,16)
                            + .14f*noise(x,y,size,32) + .06f*noise(x,y,size,128);
        const glm::vec4 sample(at(x,y)*.5f, .5f + .55f*(at(x-1,y)-at(x+1,y)),
                                .5f + .55f*(at(x,y-1)-at(x,y+1)), patches);
        pixels[y*size+x] = glm::u8vec4(glm::clamp(sample,0.f,1.f)*255.f + .5f);
    }
    return {size, std::move(pixels)};
}

} // namespace viewer
