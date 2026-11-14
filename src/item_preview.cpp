#include "item_preview.hpp"
#include "item_model_geometry.hpp"
#include "file_fingerprint.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
constexpr int edge = 256, samples = 2;
struct PreviewVertex { glm::vec3 position, normal, color; };
using Triangle = std::array<PreviewVertex, 3>;
std::vector<Triangle> triangles(const Model& model) {
    std::vector<Triangle> result;
    for (const auto& draw : model.draws) {
        const auto& primitive = model.primitives.at(draw.primitive);
        const auto normalMatrix = glm::transpose(glm::inverse(glm::mat3(draw.transform)));
        const auto color = primitive.material < 0 ? glm::vec3(1) : glm::vec3(model.materials.at(primitive.material).baseColor);
        for (std::size_t i = 0; i + 2 < primitive.indices.size(); i += 3) {
            Triangle triangle;
            for (int j = 0; j < 3; ++j) {
                const auto& v = primitive.vertices.at(primitive.indices[i + j]);
                auto& out = triangle[j];
                out.position = glm::vec3(draw.transform * glm::vec4(v.position, 1));
                out.normal = normalMatrix * v.normal;
                out.color = glm::clamp(color * glm::vec3(v.color), glm::vec3(0), glm::vec3(1));
                for (int axis = 0; axis < 3; ++axis)
                    if (!std::isfinite(out.position[axis]) || !std::isfinite(out.normal[axis]) || !std::isfinite(out.color[axis]))
                        throw std::invalid_argument("Nonfinite inventory preview geometry");
            }
            if (glm::length(glm::cross(triangle[1].position - triangle[0].position,
                triangle[2].position - triangle[0].position)) > 1e-12f) result.push_back(triangle);
        }
    }
    if (result.empty()) throw std::invalid_argument("Inventory preview requires visible geometry");
    return result;
}
void dimensions(int columns, int rows) {
    if (columns < 1 || columns > 16 || rows < 1 || rows > 16) throw std::invalid_argument("Invalid preview footprint");
}
glm::mat3 orientation(const std::vector<Triangle>& mesh, int columns, int rows) {
    glm::vec3 low(std::numeric_limits<float>::infinity()), high(-low);
    for (const auto& triangle : mesh) for (const auto& v : triangle) {
        low = glm::min(low, v.position); high = glm::max(high, v.position);
    }
    const auto size = high - low;
    int longest = 0;
    for (int i = 1; i < 3; ++i) if (size[i] > size[longest]) longest = i;
    // Keep long guns horizontal and slings/tools vertical in their unrotated
    // storage footprint. A slight fixed tilt exposes depth without a turntable.
    const int right = columns == rows ? 0 : columns > rows ? longest : longest == 0 ? 2 : 0;
    const int up = columns == rows ? 1 : columns < rows ? longest : longest == 1 ? 2 : 1;
    glm::vec3 r(0), u(0); r[right] = 1; u[up] = 1;
    const glm::mat3 basis = glm::transpose(glm::mat3(r, u, glm::cross(r, u)));
    return glm::mat3(glm::rotate(glm::rotate(glm::mat4(1), glm::radians(12.f), {1,0,0}),
        glm::radians(-18.f), {0,1,0})) * basis;
}
float cross(glm::vec2 a, glm::vec2 b) { return a.x*b.y - a.y*b.x; }
}
std::string itemPreviewKey(const Model& model, int columns, int rows) {
    dimensions(columns, rows);
    std::string bytes = "gdll-item-preview-v2";
    const auto integer = [&](std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<char>((value >> shift) & 255));
    };
    integer(columns); integer(rows);
    // Canonical little-endian IEEE float components, without native padding or
    // size_t values. Renaming, mass, tags and world pose never affect the key.
    for (const auto& triangle : triangles(model)) for (const auto& v : triangle)
        for (const auto vector : {v.position, v.normal, v.color}) for (int axis = 0; axis < 3; ++axis) {
            const float value = vector[axis] == 0 ? 0.f : vector[axis];
            std::uint32_t bits; static_assert(sizeof(bits) == sizeof(value));
            std::memcpy(&bits, &value, sizeof(bits)); integer(bits);
        }
    return dataSha256(bytes);
}
ImageData renderItemPreview(const Model& model, int columns, int rows) {
    dimensions(columns, rows);
    auto mesh = triangles(model);
    const auto turn = orientation(mesh, columns, rows);
    glm::vec3 low(std::numeric_limits<float>::infinity()), high(-low);
    for (auto& triangle : mesh) for (auto& v : triangle) {
        v.position = turn * v.position; v.normal = turn * v.normal;
        low = glm::min(low, v.position); high = glm::max(high, v.position);
    }
    const int width = std::max(32, edge * columns / std::max(columns, rows));
    const int height = std::max(32, edge * rows / std::max(columns, rows));
    const int w = width*samples, h = height*samples;
    const auto center = (low + high)*.5f;
    const float scale = .88f * std::min(w / std::max(high.x-low.x, 1e-6f), h / std::max(high.y-low.y, 1e-6f));
    const auto light = glm::normalize(glm::vec3(-.4f,.7f,1));
    std::vector<float> depth(std::size_t(w)*h, -std::numeric_limits<float>::infinity());
    std::vector<glm::vec4> pixels(depth.size(), glm::vec4(0));
    for (const auto& triangle : mesh) {
        std::array<glm::vec2,3> p;
        for (int i = 0; i < 3; ++i) p[i] = {w*.5f + (triangle[i].position.x-center.x)*scale,
            h*.5f - (triangle[i].position.y-center.y)*scale};
        const float area = cross(p[1]-p[0], p[2]-p[0]);
        if (std::abs(area) < 1e-6f) continue;
        const int left = std::clamp(int(std::floor(std::min({p[0].x,p[1].x,p[2].x}))), 0, w-1);
        const int right = std::clamp(int(std::ceil(std::max({p[0].x,p[1].x,p[2].x}))), 0, w-1);
        const int top = std::clamp(int(std::floor(std::min({p[0].y,p[1].y,p[2].y}))), 0, h-1);
        const int bottom = std::clamp(int(std::ceil(std::max({p[0].y,p[1].y,p[2].y}))), 0, h-1);
        for (int y = top; y <= bottom; ++y) for (int x = left; x <= right; ++x) {
            const glm::vec2 q(x+.5f,y+.5f);
            const float a = cross(p[1]-q,p[2]-q)/area, b = cross(p[2]-q,p[0]-q)/area, c = 1-a-b;
            if (a < 0 || b < 0 || c < 0) continue;
            const auto index = std::size_t(y)*w+x;
            const float z = triangle[0].position.z*a + triangle[1].position.z*b + triangle[2].position.z*c;
            if (z < depth[index]) continue;
            auto normal = triangle[0].normal*a + triangle[1].normal*b + triangle[2].normal*c;
            if (glm::length(normal) < 1e-6f) normal = glm::cross(triangle[1].position-triangle[0].position, triangle[2].position-triangle[0].position);
            const float shading = .38f + .62f*std::max(0.f,glm::dot(glm::normalize(normal),light));
            const auto color = (triangle[0].color*a + triangle[1].color*b + triangle[2].color*c)*shading;
            pixels[index] = glm::vec4(glm::pow(glm::clamp(color,glm::vec3(0),glm::vec3(1)),glm::vec3(1/2.2f)),1);
            depth[index] = z;
        }
    }
    ImageData result{width,height,std::vector<std::uint8_t>(std::size_t(width)*height*4)};
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        glm::vec4 pixel(0);
        for (int sy = 0; sy < samples; ++sy) for (int sx = 0; sx < samples; ++sx)
            pixel += pixels[std::size_t(y*samples+sy)*w+x*samples+sx]/float(samples*samples);
        if (pixel.a > 0) { pixel.r /= pixel.a; pixel.g /= pixel.a; pixel.b /= pixel.a; }
        for (int i = 0; i < 4; ++i) result.rgba[(std::size_t(y)*width+x)*4+i] = std::uint8_t(std::lround(std::clamp(pixel[i],0.f,1.f)*255));
    }
    return result;
}
}
