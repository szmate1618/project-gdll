#include "crop_layer.hpp"
#include "file_fingerprint.hpp"
#include "forest_layer.hpp"

#include <json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

namespace viewer {
namespace {
using Json = nlohmann::json;
constexpr std::array<const char*, cropCount> names{"maize", "sunflower", "wheat"};

// Start the mip chain one level down. Weight by coverage so transparent
// texels around the leaves don't darken the edges of the cutout.
ImageData cropTexture(const std::filesystem::path& path) {
    auto source = loadVegetationTexture(path);
    if (source.width < 2 || source.height < 2) return source;
    ImageData result{source.width/2, source.height/2, {}};
    result.rgba.reserve(result.width*result.height*4);
    for (int y=0; y<result.height; ++y) {
        for (int x=0; x<result.width; ++x) {
            const auto* p = source.rgba.data()+8*(y*source.width+x);
            const auto* q = p+4*source.width;
            const int a = p[3]+p[7]+q[3]+q[7];
            for (int c=0; c<3; ++c) {
                const int sum = p[c]*p[3]+p[c+4]*p[7]+q[c]*q[3]+q[c+4]*q[7];
                result.rgba.push_back(a ? (sum+a/2)/a : 0);
            }
            result.rgba.push_back((a+2)/4);
        }
    }
    return result;
}

glm::dvec2 point(const Json& p) {
    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number())
        throw std::runtime_error("Expected an east/north crop coordinate");
    return {p[0].get<double>(), p[1].get<double>()};
}

CropCell readCell(const Json& record) {
    if (!record.is_array() || (record.size() != 2 && record.size() != 3) ||
        !record[0].is_number_integer() || !record[1].is_number_integer())
        throw std::runtime_error("Invalid crop cell");
    const glm::dvec2 index(record[0].get<double>(),record[1].get<double>());
    if (glm::any(glm::greaterThan(glm::abs(index), glm::dvec2(10000))))
        throw std::runtime_error("Crop grid outside map");
    CropCell cell;
    cell.grid = glm::ivec2(index);
    const auto lo = index * cropCellMeters, hi = lo + cropCellMeters;
    if (record.size() == 2) {
        cell.full = true;
        cell.footprint.exterior = {lo, {hi.x,lo.y}, hi, {lo.x,hi.y}, lo};
    } else {
        const auto& rings = record[2];
        if (!rings.is_array() || rings.empty() || rings.size() > 65)
            throw std::runtime_error("Invalid crop cell rings");
        for (const auto& points : rings) {
            auto& ring = cell.footprint.exterior.empty() ? cell.footprint.exterior : cell.footprint.holes.emplace_back();
            if (!points.is_array() || points.size() < 4 || points.size() > 1024)
                throw std::runtime_error("Invalid crop ring");
            for (const auto& item : points) {
                const auto p = point(item);
                if (glm::any(glm::lessThan(p,lo)) || glm::any(glm::greaterThan(p,hi)))
                    throw std::runtime_error("Crop vertex outside its cell");
                ring.push_back(p);
            }
        }
    }
    return cell;
}

using Edges = std::set<std::array<float,4>>;

void addColumn(CropBlock& block, CropCell& cell, const ForestGround& ground,
               const Edges& edges, Primitive* meshes) {
    const auto height = cropHeight(block.crop);
    auto [sides, top] = forestVolume(cell.footprint, ground, cropCanopy(block.crop), 4.f);
    auto& canopy = meshes[0];
    const auto first = static_cast<std::uint32_t>(canopy.vertices.size());
    cell.volume[0] = {canopy.indices.size(), top.indices.size()};
    const glm::dvec2 cross(-block.axis.y, block.axis.x);
    for (auto v : top.vertices) {
        const glm::dvec2 p(v.position.x, -v.position.z);
        v.uv = glm::vec2(glm::dot(p,cross), glm::dot(p,block.axis)) / 7.2f;
        const float tone = .88f + .075f*std::sin(v.position.x*.13f+v.position.z*.05f) +
                            .065f*std::sin(v.position.z*.27f-v.position.x*.09f);
        v.color = {tone,tone,tone,1};
        canopy.vertices.push_back(v);
        block.bounds.minimum = glm::min(block.bounds.minimum, v.position - glm::vec3(.3f,height+.5f,.3f));
        block.bounds.maximum = glm::max(block.bounds.maximum, v.position + glm::vec3(.3f,.8f,.3f));
    }
    for (auto i : top.indices) canopy.indices.push_back(first+i);

    // Omit shared walls only when the adjacent polygon has the reverse
    // edge. Real field boundaries can also fall exactly on a grid line.
    auto& walls = meshes[1];
    cell.volume[1].first = walls.indices.size();
    for (std::size_t i=0; i<sides.vertices.size(); i+=4) {
        const auto a = sides.vertices[i].position, b = sides.vertices[i+1].position;
        if (edges.count({b.x,b.z,a.x,a.z})) continue;
        const auto base = static_cast<std::uint32_t>(walls.vertices.size());
        for (std::size_t j=0; j<4; ++j) {
            auto v = sides.vertices[i+j];
            const float light = j < 2 ? .22f : .94f;
            // Same cutout fringe as the strips at the moving opening.
            if (j>=2) v.position.y += height-cropCanopy(block.crop);
            v.color = {light,light,light,-1};
            walls.vertices.push_back(v);
        }
        for (auto j : {0u,1u,2u,0u,2u,3u}) walls.indices.push_back(base+j);
    }
    cell.volume[1].count = walls.indices.size() - cell.volume[1].first;
}

void addField(CropLayer& layer, const Json& field) {
    const auto name = field.at("crop").get<std::string>();
    const auto found = std::find(names.begin(), names.end(), name);
    if (found == names.end()) throw std::runtime_error("Unknown crop " + name);
    const auto kind = static_cast<std::size_t>(found - names.begin());
    const auto angle = field.at("row_radians").get<double>();
    if (!std::isfinite(angle) || !field.at("cells").is_array() || field.at("cells").empty())
        throw std::runtime_error("Missing field data");
    std::map<std::pair<int,int>,std::vector<CropCell>> groups;
    Edges edges;
    for (const auto& entry : field.at("cells")) {
        auto cell = readCell(entry);
        const auto& ring = cell.footprint.exterior;
        for (std::size_t i=1;i<ring.size();++i) {
            const auto a=ring[i-1], b=ring[i];
            edges.insert({float(a.x),float(-a.y),float(b.x),float(-b.y)});
        }
        const auto key = glm::ivec2(glm::floor(glm::vec2(cell.grid) / 8.f));
        groups[{key.x,key.y}].push_back(std::move(cell));
    }
    auto* meshes = &layer.columns.primitives[2*kind];
    for (auto& group : groups) {
        auto& block = layer.blocks.emplace_back();
        block.crop = static_cast<Crop>(kind);
        block.axis = {std::cos(angle),std::sin(angle)};
        block.bounds = {glm::vec3(1e9f),glm::vec3(-1e9f)};
        block.cells = std::move(group.second);
        for (int i=0;i<2;++i) block.volume[i].first = meshes[i].indices.size();
        for (auto& cell : block.cells) addColumn(block, cell, layer.ground, edges, meshes);
        for (int i=0;i<2;++i) block.volume[i].count = meshes[i].indices.size()-block.volume[i].first;
    }
}
} // namespace

CropLayer loadCropLayer(const std::filesystem::path& map, const std::filesystem::path& textures,
                        const Model& scene) {
    std::ifstream input(map.parent_path() / "osm/crops.json");
    if (!input) throw std::runtime_error("Missing osm/crops.json, run tools/prepare_crops.py");
    const auto doc = Json::parse(input);
    if (doc.at("schema")!="godollo.crop-fields" || doc.at("version")!=1 || doc.at("cell_m")!=cropCellMeters ||
        !doc.at("fields").is_array() || doc.at("fields").empty())
        throw std::runtime_error("Unsupported crop layer");
    if (!scene.geographicFrame || doc.at("crs")!=scene.geographicFrame->crs ||
        glm::length(point(doc.at("origin_projected_m"))-scene.geographicFrame->origin)>1e-5 ||
        doc.at("map_sha256")!=fileSha256(map))
        throw std::runtime_error("Crop layer does not match map, rerun tools/prepare_crops.py");
    CropLayer layer;
    layer.ground = vegetationGround(scene);
    auto& model = layer.columns;
    for (const auto* name : names) {
        for (const auto* suffix : {"_top.png", ".png"}) {
            const auto idx = static_cast<int>(model.images.size());
            model.images.push_back(cropTexture(textures / (std::string(name)+suffix)));
            Texture texture;
            texture.image = idx;
            if (idx%2) {
                texture.minFilter = 9984; // Match tree cards. Filter the repeating roof separately.
                texture.magFilter = 9728;
                texture.wrapT = 33071;
            }
            model.textures.push_back(texture);
            Material material;
            material.unlit = true;
            material.doubleSided = true;
            if (idx%2) material.baseColor = idx/2 == int(Crop::Wheat)
                ? glm::vec4(.76f,.55f,.29f,1) : glm::vec4(.72f,.73f,.84f,1);
            material.baseColorTexture = idx;
            material.alphaCutoff = .35f;
            model.materials.push_back(material);
            model.primitives.emplace_back().material = idx;
        }
    }
    for (const auto& field : doc.at("fields")) addField(layer,field);
    std::vector<VisibilityBounds> bounds;
    for (const auto& block : layer.blocks) bounds.push_back(block.bounds);
    layer.index = VisibilityIndex(bounds);
    return layer;
}
} // namespace viewer
