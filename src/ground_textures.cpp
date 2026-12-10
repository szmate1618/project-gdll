#include "ground_detail.hpp"
#include "ground_effect_grid.hpp"

#include <stb_image.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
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
    for (auto& sample : luminance) sample = std::clamp(sample / mean, .5f, 1.5f);
    return luminance;
}

// Periodic value noise. All grid sizes divide the tile, including the
// derivative taps that wrap across the seam.
float randomAt(int x, int y, int cells) {
    const auto h = groundCellSeed({x & (cells-1), y & (cells-1)});
    return float(h >> 8) / 16777216.f;
}

float noise(int x, int y, int size, int cells) {
    const int step = size / cells, i = x / step, j = y / step;
    const float u = glm::smoothstep(0.f, float(step), float(x % step));
    const float v = glm::smoothstep(0.f, float(step), float(y % step));
    return glm::mix(glm::mix(randomAt(i,j,cells), randomAt(i+1,j,cells), u),
                    glm::mix(randomAt(i,j+1,cells), randomAt(i+1,j+1,cells), u), v);
}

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
} // namespace

void GroundDetail::uploadTexture(GroundSurface surface, const std::filesystem::path& directory) {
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
    auto& texture = textures[static_cast<int>(surface)];
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
}
} // namespace viewer
