#include "railing_visibility.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
// Inspect the uploaded mip chain once per material. The driver chooses
// the downsampling filter. Only read the small tail, coarsest level first.
glm::dvec2 invisibleMip(const Model& scene, const Material& material, const std::vector<GLuint>& textures) {
    const auto id = material.baseColorTexture;
    if (id < 0 || std::size_t(id) >= textures.size() || !textures[id] ||
        material.baseColor.a != 1 || material.wallFinish != WallFinish::None) return glm::dvec2(0);
    const auto& texture = scene.textures[id];
    if (texture.minFilter != GL_LINEAR_MIPMAP_LINEAR && texture.minFilter != GL_NEAREST_MIPMAP_LINEAR &&
        texture.minFilter != GL_LINEAR_MIPMAP_NEAREST && texture.minFilter != GL_NEAREST_MIPMAP_NEAREST)
        return glm::dvec2(0);
    // Thin fences can request both anisotropic filtering and a lower cutoff.
    for (const auto& other : scene.materials)
        if (other.baseColorTexture == id && other.minifiedAlphaCutoff > 0) return glm::dvec2(0);
    const auto& image = scene.images[texture.image];
    int last = 0;
    for (int n = std::max(image.width, image.height); n > 1; n /= 2) ++last;
    // Only read into tightly packed client memory.
    for (const auto param : {GL_PIXEL_PACK_BUFFER_BINDING, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS}) {
        GLint value = 0;
        glGetIntegerv(param, &value);
        if (value) return glm::dvec2(0);
    }
    GLint previous = 0, alignment = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glBindTexture(GL_TEXTURE_2D, textures[id]);
    glm::dvec2 result(0);
    for (int level = last; level > 0; --level) {
        const int w = std::max(1, image.width >> level), h = std::max(1, image.height >> level);
        if (w > 16 || h > 16) break;
        std::array<unsigned char, 16 * 16 * 4> rgba{};
        glGetTexImage(GL_TEXTURE_2D, level, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        int maximum = 0;
        for (int i = 3; i < 4*w*h; i += 4) maximum = std::max(maximum, int(rgba[i]));
        // Bilinear and trilinear filtering cannot exceed the largest input.
        // Allow two alpha steps for rounding and retain ties at the cutoff.
        if (maximum + 2 >= 255.f * material.alphaCutoff) break;
        // LOD uses the base dimensions, even after the shorter axis has
        // reached a single texel or an odd dimension has been rounded.
        result = glm::dvec2(image.width, image.height) / double(1u << level);
    }
    glBindTexture(GL_TEXTURE_2D, GLuint(previous));
    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    return result;
}

float cellSpan(const Primitive& mesh, glm::dvec2 texels) {
    double largest = 0;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto& a = mesh.vertices[mesh.indices[i]];
        const auto& b = mesh.vertices[mesh.indices[i+1]];
        const auto& c = mesh.vertices[mesh.indices[i+2]];
        if (a.color.a != 1 || b.color.a != 1 || c.color.a != 1) return 0;
        const auto uv0 = (glm::dvec2(b.uv) - glm::dvec2(a.uv)) * texels;
        const auto uv1 = (glm::dvec2(c.uv) - glm::dvec2(a.uv)) * texels;
        const double det = uv0.x*uv1.y - uv1.x*uv0.y;
        if (std::abs(det) < 1.e-10) return 0;
        const auto e0 = glm::dvec3(b.position) - glm::dvec3(a.position);
        const auto e1 = glm::dvec3(c.position) - glm::dvec3(a.position);
        // Invert the UV mapping. The Frobenius norm bounds the length
        // of a one-texel step in any direction, including sheared cards.
        const auto du = (e0*uv1.y - e1*uv0.y) / det;
        const auto dv = (e1*uv0.x - e0*uv1.x) / det;
        const double span2 = glm::dot(du,du) + glm::dot(dv,dv);
        if (!std::isfinite(span2)) return 0;
        largest = std::max(largest, span2);
    }
    return float(std::sqrt(largest));
}
} // namespace

std::vector<float> railingMaskSpans(const Model& scene, const std::vector<Primitive>& cells,
                                    const std::vector<GLuint>& textures) {
    std::vector<float> result(cells.size());
    std::vector<glm::dvec2> levels(scene.materials.size(), glm::dvec2(-1));
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const auto id = cells[i].material;
        if (id < 0 || scene.materials[id].alphaMode != "MASK") continue;
        auto& level = levels[id];
        if (level.x < 0) level = invisibleMip(scene, scene.materials[id], textures);
        if (level.x > 0) result[i] = cellSpan(cells[i], level);
    }
    return result;
}

float railingProjectionScale(int width, int height, const glm::mat4& projection, const glm::mat4& lens) {
    const float focal = .5f * std::max(width*projection[0][0], height*projection[1][1]);
    // Perspective magnification at the screen corner is focal / (distance * cos²(angle)).
    // Leave a full mip of slack for footprint estimation and the transition between levels.
    const glm::vec2 corner(1.f / lens[0][0], 1.f / lens[1][1]);
    return 2.f * focal * (1.f + glm::dot(corner,corner));
}
} // namespace viewer
