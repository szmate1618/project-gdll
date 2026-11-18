#include "visibility_graph_trial.hpp"
#include "floorplan_layer.hpp"
#include "indoor_portal_grid.hpp"
#include "file_fingerprint.hpp"
#include <json.hpp>
#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace viewer::trial {
namespace {
using Json = nlohmann::json;
constexpr char shop[] = "building_way_1339109106_0";
constexpr float minimumCache = 160.f;
const std::array<VisibilityBounds,2> sidewalks{{
    {{-528.465f,-.67f,282.095f},{-524.465f,.93f,298.095f}},
    {{-658.325f,2.34f,215.86f},{-654.325f,3.94f,231.86f}}}};

Json point(glm::vec3 p) { return {p.x,p.y,p.z}; }
glm::vec3 readPoint(const Json& j) { return {j.at(0),j.at(1),j.at(2)}; }
// Batch IDs depend on the exact sidecars, transformed bounds and their order.
std::string batchFingerprint(const VisibilityIndex& items) {
    std::string bytes;
    bytes.reserve(items.size()*6*sizeof(float));
    for (std::size_t id=0;id<items.size();++id) {
        const auto& bounds=items.bounds(id);
        for (const auto point:{bounds.minimum,bounds.maximum})
            for (int axis=0;axis<3;++axis)
                bytes.append(reinterpret_cast<const char*>(&point[axis]),sizeof(float));
    }
    return dataSha256(bytes);
}
bool contains(const VisibilityBounds& b, glm::vec3 p) {
    return glm::all(glm::greaterThanEqual(p,b.minimum)) && glm::all(glm::lessThanEqual(p,b.maximum));
}
float maxDistance(const VisibilityBounds& a, const VisibilityBounds& b) {
    return glm::length(glm::max(glm::abs(a.maximum-b.minimum),glm::abs(b.maximum-a.minimum)));
}
// Only two-sided opaque sheets can block rays arriving from either direction.
void appendTriangles(Json& output, const Model& m, std::size_t id) {
    const auto& draw=m.draws.at(id);
    const auto& mesh=m.primitives.at(draw.primitive);
    if (draw.horizontalMotionRadius || draw.fence || mesh.material<0) return;
    const auto& material=m.materials.at(mesh.material);
    if (!material.doubleSided || material.alphaMode!="OPAQUE") return;
    for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        Json triangle=Json::array();
        for (int j=0;j<3;++j)
            triangle.push_back(point(glm::vec3(draw.transform*glm::vec4(mesh.vertices[mesh.indices[i+j]].position,1))));
        output.push_back(std::move(triangle));
    }
}
bool detailedWall(const DrawInstance& draw) {
    constexpr std::string_view suffix="_detailed_walls";
    return draw.name.size()>suffix.size() && draw.name.compare(draw.name.size()-suffix.size(),suffix.size(),suffix)==0;
}
// Below the closest possible LOD switch for every eye in the region, including
// the unzoomed view. Keep blockers in the live portion of every tested cache.
bool alwaysLive(const ModelVisibility& map, const Model& scene, std::size_t id, const VisibilityBounds& region) {
    const auto& draw=scene.draws[id];
    if (draw.lowDetail || maxDistance(map.drawBounds(id),region)+21 >= minimumCache) return false;
    for (int i=0;i<8;++i) {
        auto eye=region.minimum;
        for (int k=0;k<3;++k) if (i&(1<<k)) eye[k]=region.maximum[k];
        if (draw.detailDistance>0 && !buildingDetailsNear(map.detailBounds(id),draw.detailDistance,eye,glm::mat4(1))) return false;
    }
    return true;
}
struct StreetCell { VisibilityBounds region; std::vector<std::uint8_t> hidden, sources; };
}

void exportVisibilityGeometry(const Model& scene,const FloorplanLayer& floors,const VisibilityIndex& items,
                              const std::filesystem::path& mapPath,const std::filesystem::path& path) {
    ModelVisibility map(scene);
    Json data, indoor=Json::array();
    const auto& plan=floors.resident().at(shop);
    for (std::size_t id=0;id<scene.draws.size();++id)
        if (scene.draws[id].name==std::string(shop)+"_detailed_walls" &&
            alwaysLive(map,scene,id,{plan.minimum-glm::vec3(1),plan.maximum+glm::vec3(1)})) appendTriangles(indoor,scene,id);
    for (std::size_t id=0;id<plan.structure.draws.size();++id) appendTriangles(indoor,plan.structure,id);
    data["indoor"]=std::move(indoor);
    data["map_sha256"]=fileSha256(mapPath);
    data["batch_bounds_sha256"]=batchFingerprint(items);
    for (auto p:plan.footprint) data["footprint"].push_back({p.x,p.y});
    for (std::size_t i=0;i<items.size();++i)
        data["bounds"].push_back({point(items.bounds(i).minimum),point(items.bounds(i).maximum)});
    for (std::size_t i=0;i<scene.draws.size();++i)
        data["sources"].push_back({point(map.drawBounds(i).minimum),point(map.drawBounds(i).maximum)});
    for (const auto& block:sidewalks) for (int i=0;i<4;++i) {
        const auto mid=(block.minimum+block.maximum)*.5f;
        const float z=block.minimum.z+i*4.f;
        const VisibilityBounds cell{{mid.x-1,mid.y-.4f,z},{mid.x+1,mid.y+.4f,z+4}};
        Json triangles=Json::array();
        std::vector<std::size_t> nearby;
        map.query({cell.minimum-glm::vec3(110),cell.maximum+glm::vec3(110)},nearby);
        for (auto id:nearby) if (detailedWall(scene.draws[id]) && alwaysLive(map,scene,id,cell))
            appendTriangles(triangles,scene,id);
        data["streets"].push_back({{"region",{point(cell.minimum),point(cell.maximum)}},{"triangles",triangles}});
    }
    std::ofstream file(path);
    file << data;
    if (!file) throw std::runtime_error("Cannot export visibility geometry");
}

struct VisibilityGraphTrial::Data {
    std::optional<IndoorPortalGrid> grid;
    std::vector<StreetCell> streets;
};

VisibilityGraphTrial::VisibilityGraphTrial(const Model& scene,Kind kind,const std::filesystem::path& bake,
        const VisibilityIndex* items,const std::filesystem::path& mapPath) : CameraOcclusion(scene,CameraOcclusionMode::IndoorFullView), data_(std::make_unique<Data>()),kind_(kind) {
    std::ifstream input(bake);
    Json j; input >> j;
    if (!mapPath.empty() && j.at("map_sha256")!=fileSha256(mapPath))
        throw std::runtime_error("Rebake visibility for this map file");
    if (kind==Kind::Street) {
        // A null index is the empty-map crowd benchmark.
        if (!items || !items->size()) return;
        if (j.at("item_count").get<std::size_t>()!=items->size() ||
            j.at("source_count").get<std::size_t>()!=scene.draws.size() ||
            j.at("batch_bounds_sha256")!=batchFingerprint(*items))
            throw std::runtime_error("Rebake street visibility for this map and batching configuration");
        for (const auto& entry:j.at("streets")) {
            StreetCell cell{{readPoint(entry.at("region")[0]),readPoint(entry.at("region")[1])},
                            std::vector<std::uint8_t>(items->size(),0),std::vector<std::uint8_t>(scene.draws.size(),0)};
            for (auto id:entry.at("hidden")) cell.hidden.at(id.get<std::size_t>())=1;
            for (auto id:entry.at("sources")) cell.sources.at(id.get<std::size_t>())=1;
            data_->streets.push_back(std::move(cell));
        }
        return;
    }
    const auto& grid=j.at("grid");
    auto& g=data_->grid.emplace(readPoint(grid.at("origin")),readPoint(grid.at("u")),
                                grid.at("cuts").get<IndoorPortalGrid::Cuts>());
    for (const auto& entry:grid.at("faces")) {
        std::vector<IndoorPortalGrid::Aperture> openings;
        for (const auto& t:entry.at("open")) {
            const auto a=g.world(readPoint(t[0])), b=g.world(readPoint(t[1])), c=g.world(readPoint(t[2]));
            openings.push_back({a,b,c,c});
        }
        const auto& link=entry.at("links")[0];
        g.setOpenings(link[0],link[1],std::move(openings));
    }
}
VisibilityGraphTrial::~VisibilityGraphTrial()=default;

const std::optional<OcclusionView>& VisibilityGraphTrial::evaluate(const ModelVisibility& map,const FloorplanLayer* floors,
        glm::vec3 eye,const glm::mat4& view,const glm::mat4& projection,int w,int h,float cache) {
    usedProof_=false;
    const auto& baseline=CameraOcclusion::evaluate(map,floors,eye,view,projection,w,h,cache);
    if (baseline || (cache>0 && cache<minimumCache)) return baseline;
    if (kind_==Kind::Portals) {
        if (!floors) return baseline;
        const auto plan=floors->resident().find(shop);
        if (plan==floors->resident().end() || !plan->second.containsInterior(eye)) return baseline;
        result_=data_->grid->evaluate(eye,view,projection,w,h);
        usedProof_=result_.has_value();
    } else {
        result_.reset();
        // Every selected blocker is at least 2 m from this eye region. Its
        // part intersecting the camera frustum must be beyond the near plane.
        const float near=projection[3][2]/(projection[2][2]-1.f);
        const float slope=glm::length(glm::vec3(1/projection[0][0],1/projection[1][1],1));
        if (near*slope+.05f>=2.f) return baseline;
        for (const auto& cell:data_->streets) if (contains(cell.region,eye)) {
            result_.emplace(); result_->query=projection*view; result_->hiddenItems=&cell.hidden; result_->hiddenSources=&cell.sources;
            usedProof_=true;
            break;
        }
    }
    return result_;
}
} // namespace viewer::trial
