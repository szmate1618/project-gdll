#include "crop_layer.hpp"
#include "file_fingerprint.hpp"
#include "forest_layer.hpp"
#include "prepared_vegetation.hpp"
#include "scrub_clumps.hpp"
#include "vegetation_blast.hpp"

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
constexpr std::array<const char*, cropCount> names{"maize", "sunflower", "wheat", "reedbed", "hedge", "scrub"};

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

void addColumn(CropBlock& block, CropCell& cell, const ForestGround& ground,
               const CropEdges& edges, Primitive* meshes) {
    const auto height = cropHeight(block.crop);
    const bool hedge = block.crop==Crop::Hedge;
    const bool reeds = block.crop==Crop::Reedbed;
    auto [sides, top] = forestVolume(cell.footprint, ground, cropCanopy(block.crop), reeds ? 5.9f : 4.f);
    auto& canopy = meshes[0];
    const auto first = static_cast<std::uint32_t>(canopy.vertices.size());
    cell.volume[0] = {canopy.indices.size(), top.indices.size()};
    const glm::dvec2 cross(-block.axis.y, block.axis.x);
    for (auto v : top.vertices) {
        const glm::dvec2 p(v.position.x, -v.position.z);
        v.uv = glm::vec2(glm::dot(p,cross), glm::dot(p,block.axis)) / (hedge ? 3.2f : 7.2f);
        const float tone = .88f + .075f*std::sin(v.position.x*.13f+v.position.z*.05f) +
                            .065f*std::sin(v.position.z*.27f-v.position.x*.09f);
        v.color = {tone,tone,tone,1};
        canopy.vertices.push_back(v);
        // Include the tallest varied strip and its buried root in the shear.
        const float reach = (reeds ? .65f : .3f) + VegetationBlastMotion::maxSlope*(height+.5f);
        block.bounds.minimum = glm::min(block.bounds.minimum, v.position - glm::vec3(reach,height+.5f,reach));
        block.bounds.maximum = glm::max(block.bounds.maximum, v.position + glm::vec3(reach,reeds ? 1.1f : .8f,reach));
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
            // Project the same face continuously through every clipped tile.
            if (hedge) v.uv.x = hedgeU(a,b,v.position);
            const float light = j < 2 ? .22f : .94f;
            // Same cutout fringe as the strips at the moving opening.
            if (j>=2) v.position.y += height-cropCanopy(block.crop);
            // The reed image is already solid below the plumes. Leave the
            // entire silhouette open above its lower roof.
            v.color = {light,light,light,reeds ? 1.f : -1.f};
            walls.vertices.push_back(v);
        }
        for (auto j : {0u,1u,2u,0u,2u,3u}) walls.indices.push_back(base+j);
    }
    cell.volume[1].count = walls.indices.size() - cell.volume[1].first;
}

void addField(CropLayer& layer, CropField& field) {
    const auto kind = static_cast<std::size_t>(field.crop);
    std::map<std::pair<int,int>,std::vector<CropCell>> groups;
    const auto edges = cropEdges(field);
    for (auto& cell : field.cells) {
        const auto key = glm::ivec2(glm::floor(glm::vec2(cell.grid) / 8.f));
        groups[{key.x,key.y}].push_back(std::move(cell));
    }
    auto* meshes = &layer.columns.primitives[2*kind];
    for (auto& group : groups) {
        auto& block = layer.blocks.emplace_back();
        block.crop = field.crop;
        block.axis = field.axis;
        block.bounds = {glm::vec3(1e9f),glm::vec3(-1e9f)};
        block.cells = std::move(group.second);
        for (int i=0;i<2;++i) block.volume[i].first = meshes[i].indices.size();
        for (auto& cell : block.cells) addColumn(block, cell, layer.ground, edges, meshes);
        for (int i=0;i<2;++i) block.volume[i].count = meshes[i].indices.size()-block.volume[i].first;
    }
}

std::vector<ScrubPlant> readScrub(const Json& shrubs, const ForestGround& ground) {
    if (!shrubs.is_array() || shrubs.empty()) throw std::runtime_error("Missing scrub placements");
    std::vector<ScrubPlant> plants;
    plants.reserve(shrubs.size());
    for (const auto& entry : shrubs) {
        if (!entry.is_array() || entry.size()!=5 ||
            !std::all_of(entry.begin(),entry.end(),[](const Json& n){ return n.is_number(); }))
            throw std::runtime_error("Invalid scrub placement");
        const auto p = glm::dvec2(entry[0].get<double>(),entry[1].get<double>());
        const float scale = entry[2].get<float>(), height = entry[3].get<float>(), angle = entry[4].get<float>();
        if (!(scale>0 && scale<=1 && height>0 && height<=2 && std::isfinite(angle)))
            throw std::runtime_error("Invalid scrub dimensions");
        const auto y = ground(p);
        if (!y) throw std::runtime_error("Scrub has no terrain support");
        plants.push_back({{float(p.x),*y-.08f,float(-p.y)},scale,height,angle});
    }
    return plants;
}

// Render mapped scrub separately from forest trees, even when both use the same atlas.
void addScrub(CropLayer& layer, const std::vector<ScrubPlant>& shrubs, const Primitive& cards, bool prepareClumps) {
    std::map<std::pair<int,int>, std::vector<ScrubPlant>> groups;
    for (const auto& plant : shrubs) {
        const auto key = glm::ivec2(glm::floor(glm::vec2(plant.root.x,-plant.root.z)/64.f));
        groups[{key.x,key.y}].push_back(plant);
    }
    const int slot = 2*int(Crop::Scrub);
    auto& batch = layer.columns.primitives[slot+1];
    auto& volumes = layer.columns.primitives[slot];
    for (const auto& group : groups) {
        auto& block = layer.blocks.emplace_back();
        block.crop = Crop::Scrub;
        block.bounds = {glm::vec3(1e9f),glm::vec3(-1e9f)};
        auto& range = block.volume[1];
        range.first = batch.indices.size();
        ScrubClumps clumps;
        if (prepareClumps) {
            const auto first = volumes.indices.size(), v = volumes.vertices.size();
            clumps = appendScrubClumps(group.second,layer.ground,volumes,layer.scrubAnchors[0]);
            block.clumps = clumps.count;
            block.volume[0] = {first,volumes.indices.size()-first};
            for (auto k=v; k<volumes.vertices.size(); ++k) {
                block.bounds.minimum = glm::min(block.bounds.minimum,volumes.vertices[k].position);
                block.bounds.maximum = glm::max(block.bounds.maximum,volumes.vertices[k].position);
            }
        }
        std::array<std::vector<std::uint32_t>,3> facing;
        for (auto& plane : facing) plane.reserve(6*group.second.size());
        for (const auto& bush : group.second) {
            const auto rotation = bush.rotation();
            const float c = rotation[0].x, s = rotation[0].z;
            const glm::vec3 size(bush.scale,bush.height,bush.scale);
            const auto first = static_cast<std::uint32_t>(batch.vertices.size());
            const float reach = VegetationBlastMotion::maxSlope*bush.height;
            const glm::vec3 pad(reach,0,reach);
            for (auto v : cards.vertices) {
                layer.scrubAnchors[1].emplace_back(bush.center(),v.position.y*bush.height);
                const float tone = (.8f+.17f*c)*(.53f+.52f*v.position.y);
                v.color = {tone,tone,tone,1};
                v.position = bush.root+rotation*(v.position*size);
                v.normal = rotation*v.normal;
                block.bounds.minimum = glm::min(block.bounds.minimum,v.position-pad);
                block.bounds.maximum = glm::max(block.bounds.maximum,v.position+pad);
                batch.vertices.push_back(v);
            }
            // Group whole quads by the nearest world axis after rotation.
            // A distant block can then draw one card per bush with one range.
            // The atlas mesh has Z, X and Y normals before rotation.
            const int side = std::abs(c)>std::abs(s) ? 2 : 0;
            std::size_t i = 0;
            for (int axis : {side, 2-side, 1}) {
                for (int j=0; j<6; ++j) facing[axis].push_back(first+cards.indices[i++]);
            }
        }
        for (const auto& plane : facing) batch.indices.insert(batch.indices.end(),plane.begin(),plane.end());
        range.count = batch.indices.size()-range.first;
        if (block.clumps) {
            // Preserve the original index order in both the close and reference
            // paths. Only duplicate indices for the remaining distant cards.
            block.looseCards.first = batch.indices.size();
            for (const auto& plane : facing) {
                for (std::size_t i=0; i<group.second.size(); ++i)
                    if (!clumps.merged[i])
                        batch.indices.insert(batch.indices.end(),plane.begin()+6*i,plane.begin()+6*(i+1));
            }
            block.looseCards.count = batch.indices.size()-block.looseCards.first;
        }
    }
}
} // namespace

CropEdges cropEdges(const CropField& field) {
    CropEdges edges;
    for (const auto& cell : field.cells) {
        const auto& ring = cell.footprint.exterior;
        for (std::size_t i=1;i<ring.size();++i) {
            const auto a=ring[i-1], b=ring[i];
            edges.insert({float(a.x),float(-a.y),float(b.x),float(-b.y)});
        }
    }
    return edges;
}

float hedgeU(glm::vec3 a, glm::vec3 b, glm::vec3 position) {
    return (std::abs(a.x-b.x)>std::abs(a.z-b.z) ? position.x : position.z)/4.3f;
}

ScrubDraw selectScrub(const CropBlock& block, glm::vec3 eye, bool useClumps) {
    const auto& b = block.bounds;
    const auto near = eye-glm::clamp(eye,b.minimum,b.maximum);
    if (glm::dot(near,near)<35.f*35.f) return {block.volume[1],{}};
    const bool merge = useClumps && block.clumps;
    auto range = merge ? block.looseCards : block.volume[1];
    const auto view = glm::abs(eye-.5f*(b.minimum+b.maximum));
    const auto axis = view.y>std::max(view.x,view.z) ? 1 : view.x>view.z ? 0 : 2;
    range.count /= 3;
    range.first += axis*range.count;
    return {range,merge ? block.volume[0] : CropRange{}};
}

CropLayout loadCropLayout(const std::filesystem::path& map, const std::filesystem::path& textures,
                          const Model& scene) {
    std::ifstream input(map.parent_path() / "osm/crops.json");
    if (!input) throw std::runtime_error("Missing osm/crops.json, run tools/prepare_crops.py");
    const auto doc = Json::parse(input);
    const bool cover = doc.at("version")==2;
    if (doc.at("schema")!="godollo.crop-fields" || (!cover && doc.at("version")!=1) || doc.at("cell_m")!=cropCellMeters ||
        !doc.at("fields").is_array() || doc.at("fields").empty())
        throw std::runtime_error("Unsupported crop layer");
    if (!scene.geographicFrame || doc.at("crs")!=scene.geographicFrame->crs ||
        glm::length(point(doc.at("origin_projected_m"))-scene.geographicFrame->origin)>1e-5 ||
        doc.at("map_sha256")!=fileSha256(map))
        throw std::runtime_error("Crop layer does not match map, rerun tools/prepare_crops.py");
    const auto water = map.parent_path() / "water.glb";
    if (cover && (doc.contains("water_sha256")!=std::filesystem::exists(water) ||
                  (doc.contains("water_sha256") && doc.at("water_sha256")!=fileSha256(water))))
        throw std::runtime_error("Water companion changed, rerun tools/prepare_crops.py");
    CropLayout layout;
    layout.ground = vegetationGround(scene);
    for (const auto& field : doc.at("fields")) {
        const auto name = field.at("crop").get<std::string>();
        const auto found = std::find(names.begin(), names.end(), name);
        if (found==names.end() || (!cover && found>=names.begin()+int(Crop::Reedbed)))
            throw std::runtime_error("Unknown crop " + name);
        const auto kind = static_cast<std::size_t>(found - names.begin());
        const auto crop = static_cast<Crop>(kind);
        auto& placement = layout.fields.emplace_back();
        placement.crop = crop;
        if (crop==Crop::Scrub) {
            layout.masks[kind] = textures.parent_path()/"forests/shrub.png";
            placement.shrubs = readScrub(field.at("shrubs"),layout.ground);
        } else {
            layout.masks[kind] = textures/(name+".png");
            const auto angle = field.at("row_radians").get<double>();
            if (!std::isfinite(angle) || !field.at("cells").is_array() || field.at("cells").empty())
                throw std::runtime_error("Missing field data");
            placement.axis = {std::cos(angle),std::sin(angle)};
            placement.cells.reserve(field.at("cells").size());
            for (const auto& entry : field.at("cells")) placement.cells.push_back(readCell(entry));
        }
    }
    return layout;
}

CropLayer loadCropLayer(const std::filesystem::path& map, const std::filesystem::path& textures,
                        const Model& scene, bool prepareClumps, PreparedVegetation* prepared) {
    return prepareCropLayer(loadCropLayout(map,textures,scene),prepareClumps,prepared);
}

CropLayer prepareCropLayer(CropLayout layout, bool prepareClumps, PreparedVegetation* prepared) {
    CropLayer layer;
    layer.ground = std::move(layout.ground);
    auto& model = layer.columns;
    Primitive shrubCards;
    if (prepared) *prepared = {};
    const auto addImage = [&](const std::string& kind, const std::filesystem::path& path) {
        auto asset = loadVegetationAsset(kind,path,prepared!=nullptr);
        if (kind=="forest_shrub") shrubCards = std::move(asset.model.primitives.at(0));
        // Image order depends on which crops the map uses. Keep prepared
        // entries aligned even if an individual image falls back to PNG.
        if (prepared) prepared->images.push_back(asset.prepared ? asset.prepared->images.at(0) : PreparedImage{});
        model.images.push_back(std::move(asset.model.images.at(0)));
    };
    model.textures.resize(2*cropCount);
    model.materials.resize(2*cropCount);
    model.primitives.resize(2*cropCount);
    for (auto& field : layout.fields) {
        const auto crop = field.crop;
        const auto kind = static_cast<std::size_t>(crop);
        const auto& mask = layout.masks[kind];
        // Only load materials present on this map. Even slots hold opaque
        // roofs, odd slots hold the corresponding alpha-mask textures.
        for (int face=0; face<2; ++face) {
            const int idx = int(2*kind)+face;
            auto& texture = model.textures[idx];
            if (texture.image>=0 || (crop==Crop::Scrub && idx%2==0)) continue;
            texture.image = static_cast<int>(model.images.size());
            if (crop==Crop::Scrub) {
                addImage("forest_shrub",mask);
                texture.wrapS = 33071;
            } else {
                addImage(face ? "crop_side" : "crop_top",
                         face ? mask : mask.parent_path()/(std::string(names[kind])+"_top.png"));
            }
            if (idx%2) {
                texture.minFilter = 9984; // Match tree cards. Filter the repeating roof separately.
                texture.magFilter = 9728;
                texture.wrapT = 33071;
            }
            auto& material = model.materials[idx];
            material.unlit = true;
            material.doubleSided = true;
            if (idx%2 && crop!=Crop::Scrub) material.baseColor = crop==Crop::Wheat
                ? glm::vec4(.76f,.55f,.29f,1) : glm::vec4(.72f,.73f,.84f,1);
            if (crop==Crop::Hedge && idx%2==0) material.baseColor = {.56f,.6f,.68f,1};
            if (crop==Crop::Reedbed) material.baseColor = idx%2
                ? glm::vec4(.59f,.61f,.57f,1) : glm::vec4(1.03f,.91f,.86f,1);
            material.baseColorTexture = idx;
            material.alphaCutoff = .35f;
            model.primitives[idx].material = idx;
        }
        if (crop==Crop::Scrub) addScrub(layer,field.shrubs,shrubCards,prepareClumps);
        else addField(layer,field);
    }
    const int scrub = 2*int(Crop::Scrub);
    if (!model.primitives[scrub].indices.empty()) {
        auto& texture = model.textures[scrub];
        texture.image = static_cast<int>(model.images.size());
        texture.minFilter = 9984;
        texture.magFilter = 9728;
        addImage("scrub_top",layout.masks[std::size_t(Crop::Scrub)].parent_path()/"top.png");
        model.primitives[scrub].material = scrub;
        model.materials[scrub].baseColorTexture = scrub;
        model.materials[scrub].unlit = true;
    }
    std::vector<VisibilityBounds> bounds;
    for (const auto& block : layer.blocks) bounds.push_back(block.bounds);
    layer.index = VisibilityIndex(bounds);
    return layer;
}
} // namespace viewer
