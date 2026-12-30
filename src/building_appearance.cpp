#include "building_appearance.hpp"
#include "wall_finish.hpp"
#include "window_state.hpp"

#include <algorithm>
#include <iterator>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <string_view>
#include <tuple>

namespace viewer {
namespace {
constexpr glm::u8vec3 tiles[] = {
    {132,57,37}, {155,69,39}, {113,48,33}, {109,58,40}, {83,50,45}, {61,65,73}, {78,77,70}
};
constexpr glm::u8vec3 flatRoofs[] = {{78,79,77}, {105,102,94}, {69,73,76}, {118,110,101}};

std::uint32_t buildingSeed(std::string_view name) {
    std::uint32_t seed = 2166136261u;
    for (unsigned char c : name) seed = (seed ^ c) * 16777619u;
    return seed;
}

// The pane remains translucent. A narrow reveal, bevels, meeting rail and
// projecting sill are painted into the same mipmapped image as the glass.
glm::u8vec4 window(float u, float v, bool dark, bool paired) {
    const float x = std::min(u, 1.f - u);
    const float edge = std::min(x, std::min(v, 1.f - v));
    const auto paint = dark ? glm::vec3(92, 82, 72) : glm::vec3(227, 222, 207);
    if (edge < .017f) return {65, 59, 52, 255};
    if (v < .071f) return v < .04f ? glm::u8vec4(139,133,122,255) : glm::u8vec4(232,227,212,255);
    // A recessed seam separates the two painted edges when the leaves meet.
    if (paired && std::abs(u - .5f) < .008f && v < .97f) return glm::u8vec4(paint * .48f, 255);
    const float bar = paired ? std::abs(u - .5f) - .0465f : 1.f;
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

// Generated panels and wall runs have independent indices at each corner.
// Project along the wider horizontal axis even on diagonal facades.
template<class Map>
void mapComponents(Primitive& mesh, const glm::mat4& world, Map map) {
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
        const auto p = glm::vec3(world * glm::vec4(vertex.position, 1));
        const float u = size[axis] > .001f ? (p[axis] - b.low[axis]) / size[axis] : 0.f;
        map(vertex, p, u, b.low.y, size);
    }
}

void mapWindows(Primitive& mesh, const glm::mat4& world) {
    mapComponents(mesh, world, [](Vertex& v, glm::vec3 p, float u, float bottom, glm::vec3 size) {
        if (std::max(size.x, size.z) > .001f && size.y > .001f) v.uv = {u, (p.y - bottom) / size.y};
    });
}

struct Building {
    DrawInstance *walls = nullptr, *roof = nullptr, *detail = nullptr;
    std::vector<DrawInstance*> glass;
};

void shadeWalls(Primitive& mesh, DrawInstance& draw, const Primitive& shell,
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
    if (floor == std::numeric_limits<float>::lowest()) {
        floor = std::numeric_limits<float>::max();
        for (const auto& v : mesh.vertices)
            floor = std::min(floor, (draw.transform * glm::vec4(v.position, 1)).y - 1.f);
    }
    draw.buildingFloor = floor;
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
    mapComponents(mesh, draw.transform, [&](Vertex& vertex, glm::vec3 p, float u, float, glm::vec3 size) {
        const auto col = columns.find({p.x, p.z});
        const float top = col == columns.end() ? eaves : col->second.top;
        // Match building_details.py's evenly spaced window columns. A bay
        // spans one unit, with the opening centered halfway between joints.
        const float length = glm::length(glm::vec2(size.x, size.z));
        const float bays = std::max(1.f, std::floor((length + .001f) / 3.f));
        vertex.uv = {u * bays, top - p.y};
        if (col != columns.end() && col->second.corner)
            vertex.color = glm::vec4(cornerColor, vertex.color.a);
    });
}
} // namespace

void prepareBuildingAppearance(Model& model) {
    // Generated primitives have a single owner and no authored paint. Never
    // recolor a shared asset or replace a texture or vertex-color gradient.
    std::map<std::string, Building> buildings;
    std::vector<unsigned> users(model.primitives.size());
    for (const auto& draw : model.draws) ++users.at(draw.primitive);
    for (auto& draw : model.draws) {
        const auto& name = draw.name;
        if (name.rfind("building_", 0) != 0 || users[draw.primitive] != 1) continue;
        const auto& mesh = model.primitives[draw.primitive];
        if (mesh.material < 0 || mesh.vertices.empty()) continue;
        const auto& mat = model.materials.at(mesh.material);
        if (mat.baseColorTexture >= 0 || mat.unlit) continue;
        const auto owner = [&](std::string_view suffix) -> Building* {
            if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix))
                return nullptr;
            if (std::any_of(mesh.vertices.begin(), mesh.vertices.end(),
                            [](const Vertex& v) { return v.color != glm::vec4(1); })) return nullptr;
            return &buildings[name.substr(0, name.size() - suffix.size())];
        };
        if (mat.alphaMode == "BLEND") {
            if (auto* b = owner("_windows")) b->glass.push_back(&draw);
        } else if (mat.alphaMode == "OPAQUE" && !draw.horizontalMotionRadius) {
            if (auto* b = owner("_detailed_walls")) b->detail = &draw;
            else if (auto* b = owner("_walls")) b->walls = &draw;
            else if (auto* b = owner("_roof")) b->roof = &draw;
        }
    }

    int wallTexture = -1;
    int frames[4] = {-1, -1, -1, -1};
    std::map<std::tuple<int, int, WallFinish, bool>, int> materials;
    const auto finish = [&](const DrawInstance& draw, glm::vec4 color, int texture = -1,
                            WallFinish surface = WallFinish::None, bool flatWall = false) -> Primitive& {
        auto& mesh = model.primitives[draw.primitive];
        const auto entry = materials.try_emplace({mesh.material, texture, surface, flatWall},
                                                 static_cast<int>(model.materials.size()));
        if (entry.second) {
            auto mat = model.materials[mesh.material];
            mat.baseColor = glm::vec4(1);
            mat.baseColorTexture = texture;
            mat.wallFinish = surface;
            mat.flatWallNormals = flatWall;
            model.materials.push_back(mat);
        }
        mesh.material = entry.first->second;
        for (auto& vertex : mesh.vertices) vertex.color = color;
        return mesh;
    };
    for (const auto& [name, b] : buildings) {
        if (!b.walls || !b.roof) continue;
        const auto use = model.buildingUses.find(name);
        if (b.walls->detailGroup != name && use == model.buildingUses.end()) continue;
        const auto seed = buildingSeed(name);
        const bool authored=model.authoredFloorplans.count(name);
        // Keep authored finishes. Only generated glass with enabled hinges
        // needs the frame mask on an otherwise authored shell.
        for (const auto* glass : b.glass) {
            if (!b.detail || (authored && !glass->horizontalMotionRadius)) continue;
            const bool dark = ((seed >> 16) % 3) == 0;
            const bool paired = doubleWindows(name);
            auto& texture = frames[2*paired + dark];
            if (texture < 0) texture = addTexture(model, [dark,paired](float u, float v) { return window(u, v, dark, paired); });
            mapWindows(finish(*glass, glm::vec4(1), texture), glass->transform);
        }
        if (authored) continue;
        const auto paint = wallPaint(use == model.buildingUses.end() ? std::string_view{} : use->second.type, seed);
        // Opaque vertex alpha stores wear, leaving material sharing and the
        // compact byte upload intact. Distant packed solids reuse it for culling.
        const auto wear = seed >> 24;
        const auto color = glm::vec4(paint.color, wear) / 255.f;
        float eaves = std::numeric_limits<float>::max(), peak = -eaves;
        for (const auto& v : model.primitives[b.roof->primitive].vertices) {
            const float y = (b.roof->transform * glm::vec4(v.position, 1)).y;
            eaves = std::min(eaves, y);
            peak = std::max(peak, y);
        }
        const auto roof = peak - eaves > .2f ? tiles[(seed >> 8) % std::size(tiles)]
                                            : flatRoofs[(seed >> 8) % std::size(flatRoofs)];
        // The ground field projects opaque roofs to locate the wall footprint.
        // Store remaining finish so unpainted exteriors (alpha 1) stay clean.
        finish(*b.roof, glm::vec4(glm::vec3(roof), 255u - wear) / 255.f);
        const auto& shell = finish(*b.walls, color, -1, WallFinish::None, true);
        if (b.detail) {
            if (wallTexture < 0) {
                wallTexture = static_cast<int>(model.textures.size());
                model.textures.push_back({static_cast<int>(model.images.size())});
                model.images.push_back(wallPattern());
            }
            auto& detail = finish(*b.detail, color, wallTexture, paint.finish);
            shadeWalls(detail, *b.detail, shell, *b.walls, eaves, color);
        }
    }
}
} // namespace viewer
