#include "terrain_grass.hpp"

#include <stb_image.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

namespace viewer {

TerrainGrass::TerrainGrass(GLuint townProgram, const std::filesystem::path& image) {
    int width = 0, height = 0, channels = 0;
    if (!stbi_info(image.u8string().c_str(), &width, &height, &channels) ||
        width != 1024 || height != 1024)
        throw std::runtime_error("Expected 1K terrain grass texture: " + image.string());
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load(image.u8string().c_str(), &width, &height, &channels, 3), stbi_image_free);
    if (!pixels) throw std::runtime_error("Cannot decode terrain grass texture: " + image.string());

    // Normalize in linear light, preserving the satellite image's color and
    // average brightness. A single linear R8 channel needs 1.33 MiB with mips.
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
    std::vector<std::uint8_t> detail(count);
    for (std::size_t i = 0; i < count; ++i)
        detail[i] = static_cast<std::uint8_t>(std::lround(127.5f *
            std::clamp(luminance[i] / mean, .5f, 1.5f)));

    enabledLocation_ = glGetUniformLocation(townProgram, "uTerrainGrass");
    samplerLocation_ = glGetUniformLocation(townProgram, "uGrassDetail");
    glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, detail.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D);
}

TerrainGrass::~TerrainGrass() { glDeleteTextures(1, &texture_); }

void TerrainGrass::bind() const {
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glUniform1i(samplerLocation_, 6);
    glActiveTexture(GL_TEXTURE0);
}

void TerrainGrass::setTerrain(bool terrain) {
    if (active_ == terrain) return;
    glUniform1i(enabledLocation_, terrain);
    active_ = terrain;
}

} // namespace viewer
