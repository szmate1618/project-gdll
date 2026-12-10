#include "building_appearance.hpp"

#include <algorithm>
#include <iterator>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <string_view>

namespace viewer {
namespace {
// Linear RGB in byte steps keeps the town's compact color upload lossless.
constexpr glm::u8vec3 plaster[] = {
    {209,192,157}, {222,211,183}, {193,176,139}, {221,183,113}, {205,153,95},
    {200,137,104}, {221,170,135}, {168,176,140}, {149,166,146}, {153,161,165},
    {175,171,160}, {213,208,198}, {229,224,208}, {184,156,132}
};
constexpr glm::u8vec3 tiles[] = {
    {135,57,34}, {159,70,37}, {104,44,32}, {103,62,46}, {84,54,46}, {63,67,71}, {78,79,73}
};
constexpr glm::u8vec3 flatRoofs[] = {{78,79,77}, {105,102,94}, {69,73,76}, {118,110,101}};

std::uint32_t buildingSeed(std::string_view name) {
    std::uint32_t seed = 2166136261u;
    for (unsigned char c : name) seed = (seed ^ c) * 16777619u;
    return seed;
}

// Two independent distances in metres use the existing UVs. Clamp beyond
// the first metre so the foundation and eave profiles never repeat upstairs.
glm::u8vec4 masonry(float aboveFloor, float belowRoof) {
    const float footing = .53f + .13f * glm::smoothstep(0.f, .38f, aboveFloor);
    float value = glm::mix(footing, 1.f, glm::smoothstep(.42f, .445f, aboveFloor));
    value *= 1.f - .19f * (1.f - glm::smoothstep(.45f, .55f, aboveFloor));
    value *= .62f + .38f * glm::smoothstep(.035f, .36f, belowRoof);
    return glm::u8vec4(glm::round(glm::vec3(255.f) * value), 255);
}

// The pane remains translucent. A narrow reveal, bevels, meeting rail and
// projecting sill are painted into the same mipmapped image as the glass.
glm::u8vec4 window(float u, float v, bool dark) {
    const float x = std::min(u, 1.f - u);
    const float edge = std::min(x, std::min(v, 1.f - v));
    const auto paint = dark ? glm::vec3(92, 82, 72) : glm::vec3(227, 222, 207);
    if (edge < .017f) return {65, 59, 52, 255};
    if (v < .071f) return v < .04f ? glm::u8vec4(139,133,122,255) : glm::u8vec4(232,227,212,255);
    const float bar = std::min(std::abs(u - .5f) - .019f, std::abs(v - .68f) - .016f);
    const float pane = std::min(edge - .066f, bar);
    if (pane < 0.f) {
        const float bevel = pane > -.009f ? .68f : (v > .962f || x < .032f) ? .83f : 1.f;
        return glm::u8vec4(paint * bevel, 255);
    }
    const float inset = glm::smoothstep(0.f, .045f, pane) * glm::smoothstep(.065f, .16f, 1.f - v);
    return glm::u8vec4(glm::vec3(143,182,203) * (.44f + .56f * inset), 175.f - 73.f * inset);
}

template<class Sample>
int addTexture(Model& model, Sample sample) {
    constexpr int size = 128;
    const auto imageIndex = static_cast<int>(model.images.size());
    auto& image = model.images.emplace_back();
    image.width = image.height = size;
    image.rgba.reserve(size * size * 4);
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        const auto rgba = sample((x + .5f) / size, (y + .5f) / size);
        image.rgba.insert(image.rgba.end(), {rgba.r, rgba.g, rgba.b, rgba.a});
    }
    constexpr int clampToEdge = 33071;
    model.textures.push_back({imageIndex, 9987, 9729, clampToEdge, clampToEdge});
    return static_cast<int>(model.textures.size()) - 1;
}

// Each indexed connected component is one window. Use the wider horizontal
// axis for a stable projection even on diagonal facades and split triangles.
void mapWindows(Primitive& mesh, const glm::mat4& world) {
    std::vector<std::uint32_t> parent(mesh.vertices.size());
    std::iota(parent.begin(), parent.end(), 0u);
    const auto root = [&](std::uint32_t i) {
        while (parent[i] != i) { parent[i] = parent[parent[i]]; i = parent[i]; }
        return i;
    };
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto a = root(mesh.indices[i]);
        parent[root(mesh.indices[i + 1])] = a;
        parent[root(mesh.indices[i + 2])] = a;
    }
    struct Bounds {
        glm::vec3 low{std::numeric_limits<float>::max()}, high{-low};
    };
    std::vector<Bounds> bounds(parent.size());
    for (std::size_t i = 0; i < parent.size(); ++i) {
        auto& b = bounds[root(i)];
        const auto p = glm::vec3(world * glm::vec4(mesh.vertices[i].position, 1));
        b.low = glm::min(b.low, p);
        b.high = glm::max(b.high, p);
    }
    for (std::size_t i = 0; i < parent.size(); ++i) {
        auto& vertex = mesh.vertices[i];
        const auto& b = bounds[root(i)];
        const auto size = b.high - b.low;
        const int axis = size.x > size.z ? 0 : 2;
        const auto p = glm::vec3(world * glm::vec4(vertex.position, 1)) - b.low;
        if (size[axis] > .001f && size.y > .001f) vertex.uv = {p[axis] / size[axis], p.y / size.y};
    }
}

struct Building {
    const DrawInstance *walls = nullptr, *roof = nullptr, *detail = nullptr, *glass = nullptr;
};

void shadeWalls(Primitive& mesh, const DrawInstance& draw, const Primitive& shell,
                const DrawInstance& walls, float eaves, glm::vec3 color) {
    // The simple shell retains paired foundation and roof samples. Match
    // columns in world X/Z so the shadow follows sloping gable edges too.
    struct Column {
        float bottom = std::numeric_limits<float>::max(), top = -bottom;
        glm::vec3 normal{0};
        bool corner = false;
    };
    std::map<std::pair<float, float>, Column> columns;
    for (const auto& vertex : shell.vertices) {
        const auto p = walls.transform * glm::vec4(vertex.position, 1);
        auto& col = columns[{p.x, p.z}];
        col.bottom = std::min(col.bottom, p.y);
        col.top = std::max(col.top, p.y);
    }
    float floor = std::numeric_limits<float>::lowest();
    for (const auto& [key, col] : columns)
        if (col.top > col.bottom + .1f) floor = std::max(floor, col.bottom + .08f);
    if (walls.buildingFloor) floor = *walls.buildingFloor;
    // Unpaired samples cannot establish a level foundation. Use the plain
    // middle of the profile in that case, keeping the roof shading.
    const bool hasFloor = floor != std::numeric_limits<float>::lowest();
    const auto cornerColor = glm::round(color * (.83f * 255.f)) / 255.f;
    for (const auto& vertex : mesh.vertices) {
        const auto p = draw.transform * glm::vec4(vertex.position, 1);
        auto it = columns.find({p.x, p.z});
        if (it == columns.end()) continue;
        auto& col = it->second;
        if (p.y < col.top - .01f) continue;
        if (col.normal != glm::vec3(0) && glm::dot(col.normal, vertex.normal) < .95f) col.corner = true;
        col.normal = vertex.normal;
    }
    for (auto& vertex : mesh.vertices) {
        const auto p = draw.transform * glm::vec4(vertex.position, 1);
        const auto col = columns.find({p.x, p.z});
        const float top = col == columns.end() ? eaves : col->second.top;
        vertex.uv = {hasFloor ? p.y - floor : 1.f, top - p.y};
        if (col != columns.end() && col->second.corner)
            vertex.color = glm::vec4(cornerColor, 1);
    }
}
} // namespace

void prepareBuildingAppearance(Model& model) {
    // Generated primitives have a single owner and no authored paint. Never
    // recolor a shared asset or replace a texture or vertex-color gradient.
    std::map<std::string, Building> buildings;
    std::vector<unsigned> users(model.primitives.size());
    for (const auto& draw : model.draws) ++users.at(draw.primitive);
    for (const auto& draw : model.draws) {
        const auto& name = draw.name;
        if (name.rfind("building_", 0) != 0 || users[draw.primitive] != 1 || draw.horizontalMotionRadius > 0) continue;
        const auto& mesh = model.primitives[draw.primitive];
        if (mesh.material < 0 || mesh.vertices.empty()) continue;
        const auto& mat = model.materials.at(mesh.material);
        if (mat.baseColorTexture >= 0 || mat.unlit) continue;
        const auto assign = [&](std::string_view suffix, const DrawInstance* Building::* member) {
            if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix))
                return false;
            if (std::all_of(mesh.vertices.begin(), mesh.vertices.end(),
                            [](const Vertex& v) { return v.color == glm::vec4(1); }))
                buildings[name.substr(0, name.size() - suffix.size())].*member = &draw;
            return true;
        };
        if (mat.alphaMode == "BLEND") assign("_windows", &Building::glass);
        if (mat.alphaMode != "OPAQUE") continue;
        if (assign("_detailed_walls", &Building::detail)) continue;
        if (assign("_walls", &Building::walls)) continue;
        assign("_roof", &Building::roof);
    }

    int wallTexture = -1;
    int frames[2] = {-1, -1};
    std::map<std::pair<int, int>, int> materials;
    const auto finish = [&](const DrawInstance& draw, glm::vec3 color, int texture = -1) -> Primitive& {
        auto& mesh = model.primitives[draw.primitive];
        const auto entry = materials.try_emplace({mesh.material, texture}, static_cast<int>(model.materials.size()));
        if (entry.second) {
            auto mat = model.materials[mesh.material];
            mat.baseColor = glm::vec4(1);
            mat.baseColorTexture = texture;
            model.materials.push_back(mat);
        }
        mesh.material = entry.first->second;
        for (auto& vertex : mesh.vertices) vertex.color = glm::vec4(color, 1);
        return mesh;
    };
    for (const auto& [name, b] : buildings) {
        if (!b.walls || !b.roof || model.authoredFloorplans.count(name)) continue;
        if (b.walls->detailGroup != name && !model.buildingUses.count(name)) continue;
        const auto seed = buildingSeed(name);
        const auto color = glm::vec3(plaster[seed % std::size(plaster)]) / 255.f;
        float eaves = std::numeric_limits<float>::max(), peak = -eaves;
        for (const auto& v : model.primitives[b.roof->primitive].vertices) {
            const float y = (b.roof->transform * glm::vec4(v.position, 1)).y;
            eaves = std::min(eaves, y);
            peak = std::max(peak, y);
        }
        const auto roof = peak - eaves > .2f ? tiles[(seed >> 8) % std::size(tiles)]
                                            : flatRoofs[(seed >> 8) % std::size(flatRoofs)];
        finish(*b.roof, glm::vec3(roof) / 255.f);
        const auto& shell = finish(*b.walls, color);
        if (b.detail) {
            if (wallTexture < 0) wallTexture = addTexture(model, masonry);
            auto& detail = finish(*b.detail, color, wallTexture);
            shadeWalls(detail, *b.detail, shell, *b.walls, eaves, color);
        }
        if (b.glass && b.detail) {
            const bool dark = ((seed >> 16) % 3) == 0;
            auto& texture = frames[dark];
            if (texture < 0) texture = addTexture(model, [dark](float u, float v) { return window(u, v, dark); });
            mapWindows(finish(*b.glass, glm::vec3(1), texture), b.glass->transform);
        }
    }
}
} // namespace viewer
