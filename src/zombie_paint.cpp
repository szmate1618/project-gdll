#include "zombie_paint.hpp"
#include "animated_model.hpp"
#include "file_fingerprint.hpp"
#include <glm/gtc/color_space.hpp>
#include <json.hpp>
#include <stb_image.h>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace viewer {
namespace {
// Rows of the colour tables from tools/paint_zombies.py. Dimensions are
// centimetres in the original Y-up, arms-out bind pose, before rig scaling.
enum Region { head, mouth, chest, torso, arm, hand, thigh, shin, foot, rows };

Region region(glm::vec3 p) {
    const float x = std::abs(p.x);
    if (x < 14 && (p.y > 145 || (p.y > 141 && p.z > 6)))
        return p.z > 4.4f && x < 5.2f && p.y < 153 ? mouth : head;
    if (x > 63.5f) return hand;
    if (x > 21) return arm;
    if (p.y > 94) return x < 16.5f && p.z > 1.5f ? chest : torso;
    if (p.y > 50) return thigh;
    return p.y > 11 ? shin : foot;
}

ImageData readPaint(const std::filesystem::path& path, const std::string& hash, int width, int height) {
    int w, h, channels;
    const auto name = path.u8string();
    if (fileSha256(path) != hash || !stbi_info(name.c_str(), &w, &h, &channels) || w != width || h != height)
        throw std::runtime_error("Mismatched zombie paint: " + name);
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load(name.c_str(), &w, &h, &channels, 4), stbi_image_free);
    if (!pixels || w != width || h != height) throw std::runtime_error("Invalid zombie paint: " + name);
    return {w, h, {pixels.get(), pixels.get() + w * h * 4}};
}

void paintBody(Model& model, const ImageData& palette, const ImageData& wear) {
    // Severed meshes retain a separate, unpainted cut surface.
    auto& body = model.primitives.at(0);
    const auto texture = model.materials.at(body.material).baseColorTexture;
    if (texture >= 0) {
        auto& sampler = model.textures.at(texture);
        model.images.at(sampler.image) = wear;
        sampler.minFilter = 9987; // LINEAR_MIPMAP_LINEAR
    }
    for (auto& vertex : body.vertices) {
        // The last column is for distant prisms without palette coordinates.
        int column = 256;
        const auto p = vertex.position;
        if (texture >= 0) {
            const auto cell = glm::ivec2(glm::fract(vertex.uv) * 16.f);
            column = cell.y * 16 + cell.x;
            vertex.uv = glm::vec2(p.x + .71f * p.z + 100, p.y - .37f * p.z + 12) / 200.f;
        }
        const auto* rgb = palette.rgba.data() + 4 * (region(p) * palette.width + column);
        const auto dye = glm::convertSRGBToLinear(glm::vec3(rgb[0], rgb[1], rgb[2]) / 255.f);
        // The wear map's neutral grey is 0.8 in linear light.
        vertex.color = glm::vec4(texture >= 0 ? dye * 1.25f : dye, vertex.color.a);
    }
}
} // namespace

void applyZombiePaint(const std::filesystem::path& path, AnimatedModel& base,
                      std::vector<AnimatedModel>& lods, std::vector<AnimatedModel>& parts) {
    const auto directory = path.parent_path().parent_path() / "paint";
    const auto record = directory / "manifest.json";
    if (!std::filesystem::exists(record)) return;
    std::ifstream stream(record);
    const auto manifest = nlohmann::json::parse(stream);
    if (manifest.at("version") != 1) throw std::runtime_error("Unsupported zombie paint version");
    const auto& models = manifest.at("models");
    const auto entry = models.find(path.filename().u8string());
    if (entry == models.end() || entry->at("source_sha256") != fileSha256(path)) return;

    const auto palette = readPaint(directory / (path.stem().u8string() + ".png"),
                                   entry->at("palette_sha256"), 257, rows);
    const auto wear = readPaint(directory / "wear.png", manifest.at("wear_sha256"), 256, 256);
    paintBody(base.model, palette, wear);
    for (auto& lod : lods) paintBody(lod.model, palette, wear);
    for (auto& part : parts) paintBody(part.model, palette, wear);
}
} // namespace viewer
