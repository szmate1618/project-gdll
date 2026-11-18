#include "visibility_graph_trial.hpp"
#include "floorplan_layer.hpp"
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
using TileMask = OcclusionTiles::TileMask;
constexpr int columns=OcclusionTiles::columns, rows=OcclusionTiles::rows;

// Project a convex aperture and keep every tile it could touch. Clipping in
// homogeneous coordinates also handles portals between the eye and near plane.
template<std::size_t N>
void passRays(const std::array<glm::vec3,N>& points,const glm::mat4& clip,
              const TileMask& incoming,TileMask& reached,glm::vec2 pixelGuard) {
    std::array<glm::vec3,12> vertices{}, scratch{};
    int count=0;
    float nearest=std::numeric_limits<float>::max();
    for (auto p:points) {
        const auto h=clip*glm::vec4(p,1);
        vertices[count++]={h.x,h.y,h.w};
        nearest=std::min(nearest,h.w);
    }
    if (nearest<.01f) {
        constexpr std::array<glm::vec3,4> sides{{{1,0,1},{-1,0,1},{0,1,1},{0,-1,1}}};
        for (const auto n:sides) {
            int out=0;
            for (int i=0;i<count;++i) {
                const auto a=vertices[i], b=vertices[(i+1)%count];
                const float da=glm::dot(n,a)+.003f, db=glm::dot(n,b)+.003f;
                if (da>=0) scratch[out++]=a;
                if ((da>=0)!=(db>=0)) scratch[out++]=a+(b-a)*(da/(da-db));
            }
            if (!out) return;
            vertices=scratch; count=out;
        }
        nearest=vertices[0].z;
        for (int i=1;i<count;++i) nearest=std::min(nearest,vertices[i].z);
        if (nearest<.001f) {
            for (int y=0;y<rows;++y) reached[y]|=incoming[y];
            return;
        }
    }
    std::array<glm::vec2,12> p;
    glm::vec2 low(std::numeric_limits<float>::max()), high=-low;
    for (int i=0;i<count;++i) {
        p[i]=glm::vec2(vertices[i])/vertices[i].z;
        low=glm::min(low,p[i]); high=glm::max(high,p[i]);
    }
    const auto guard=pixelGuard+glm::vec2(.004f/nearest);
    low=glm::max(low-guard,glm::vec2(-1)); high=glm::min(high+guard,glm::vec2(1));
    if (low.x>high.x || low.y>high.y) return;
    const int x0=std::clamp(int((low.x+1)*columns/2),0,columns-1);
    const int x1=std::clamp(int((high.x+1)*columns/2),0,columns-1);
    const int y0=std::clamp(int((low.y+1)*rows/2),0,rows-1);
    const int y1=std::clamp(int((high.y+1)*rows/2),0,rows-1);
    float area=0;
    for (int i=0;i<count;++i) {
        const auto a=p[i]-p[0],b=p[(i+1)%count]-p[0]; area+=a.x*b.y-a.y*b.x;
    }
    const auto half=guard+glm::vec2(1.f/columns,1.f/rows);
    std::array<glm::vec2,12> normals;
    std::array<float,12> thresholds;
    for (int i=0;i<count;++i) {
        const auto edge=p[(i+1)%count]-p[i];
        normals[i]=(area<0?-1.f:1.f)*glm::vec2(-edge.y,edge.x);
        thresholds[i]=glm::dot(normals[i],p[i])-glm::dot(glm::abs(normals[i]),half);
    }
    const unsigned span=((2u<<x1)-1) & ~((1u<<x0)-1);
    for (int y=y0;y<=y1;++y) {
        unsigned mask=incoming[y] & ~reached[y] & span;
        for (int x=x0; x<=x1 && mask; ++x) {
            if (!(mask&(1u<<x))) continue;
            const glm::vec2 center{(2.f*x+1)/columns-1,(2.f*y+1)/rows-1};
            for (int edge=0;edge<count;++edge)
                if (glm::dot(normals[edge],center)<thresholds[edge]) { mask&=~(1u<<x); break; }
        }
        reached[y]|=mask;
    }
}
struct Aperture { std::array<glm::vec3,3> triangle; };
struct Face {
    std::vector<Aperture> openings;
    std::array<glm::vec3,4> corners;
    std::size_t next;
    int axis;
    float coordinate;
};
struct PortalGrid {
    glm::vec3 origin, u, v;
    std::array<std::vector<float>,3> cuts;
    std::vector<std::array<Face,6>> cells;
    std::vector<TileMask> incoming;
    glm::vec3 local(glm::vec3 p) const { p-=origin; return {glm::dot(p,u),p.y,glm::dot(p,v)}; }
    glm::vec3 world(glm::vec3 p) const { return origin+p.x*u+glm::vec3(0,p.y,0)+p.z*v; }
    std::size_t index(glm::ivec3 c) const {
        return (c.x*(cuts[1].size()-1)+c.y)*(cuts[2].size()-1)+c.z;
    }
    std::optional<OcclusionView> evaluate(glm::vec3 eye,const glm::mat4& view,const glm::mat4& projection,
                                         int width,int height) {
        const auto position=local(eye);
        glm::ivec3 start(0), dimensions(0);
        for (int axis=0;axis<3;++axis) {
            const auto& lines=cuts[axis];
            if (position[axis]<=lines.front()+.002f || position[axis]>=lines.back()-.002f) return {};
            start[axis]=int(std::upper_bound(lines.begin(),lines.end(),position[axis])-lines.begin())-1;
            dimensions[axis]=int(lines.size())-1;
        }
        const auto clip=projection*view;
        float farthest=0;
        for (int i=0;i<8;++i) {
            glm::vec3 p;
            for (int k=0;k<3;++k) p[k]=i&(1<<k)?cuts[k].back():cuts[k].front();
            farthest=std::max(farthest,(clip*glm::vec4(world(p),1)).w);
        }
        TileMask exits{};
        incoming.assign(cells.size(),{});
        incoming[index(start)].fill((1u<<columns)-1);
        const glm::vec2 pixelGuard(4.f/width,4.f/height);
        // Along a straight ray each grid coordinate is monotone. Increasing
        // Manhattan distance visits every outgoing path after all its parents.
        const float nearPlane=projection[3][2]/(projection[2][2]-1.f);
        for (int distance=0;distance<=dimensions.x+dimensions.y+dimensions.z-3;++distance)
            for (int x=0;x<dimensions.x;++x) for (int y=0;y<dimensions.y;++y) for (int z=0;z<dimensions.z;++z) {
                const glm::ivec3 cell{x,y,z}, delta=glm::abs(cell-start);
                if (delta.x+delta.y+delta.z!=distance) continue;
                const auto id=index(cell);
                const auto& beam=incoming[id];
                if (std::none_of(beam.begin(),beam.end(),[](auto row){ return row!=0; })) continue;
                for (int side=0;side<6;++side) {
                    const auto& face=cells[id][side];
                    const int axis=face.axis;
                    if ((side%2 && cell[axis]<start[axis]) || (!(side%2) && cell[axis]>start[axis])) continue;
                    auto& reached=face.next==cells.size()?exits:incoming[face.next];
                    const float normalDistance=std::abs(position[axis]-face.coordinate);
                    float longest=0;
                    for (auto p:face.corners) {
                        longest=std::max(longest,glm::distance(p,eye));
                    }
                    // The baker erodes opaque components with a 1:10 grazing
                    // bound. A face crossing the near plane cannot prove a hit.
                    if (normalDistance<longest*.10f+.005f || normalDistance<(nearPlane+.46f)*glm::length(glm::vec3(1/projection[0][0],1/projection[1][1],1))) {
                        passRays(face.corners,clip,beam,reached,pixelGuard);
                    } else {
                        for (const auto& portal:face.openings) passRays(portal.triangle,clip,beam,reached,pixelGuard);
                    }
                }
            }
        OcclusionTiles tiles(projection,width,height,farthest+1);
        return tiles.throughPortals(exits,farthest+.55f,projection,view);
    }
};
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
    PortalGrid grid;
    std::vector<StreetCell> streets;
};

VisibilityGraphTrial::VisibilityGraphTrial(const Model& scene,Kind kind,const std::filesystem::path& bake,
        const VisibilityIndex* items,const std::filesystem::path& mapPath) : CameraOcclusion(scene), data_(std::make_unique<Data>()),kind_(kind) {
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
    auto& g=data_->grid;
    const auto& grid=j.at("grid");
    g.origin=readPoint(grid.at("origin")); g.u=readPoint(grid.at("u")); g.v=readPoint(grid.at("v"));
    for (int k=0;k<3;++k) g.cuts[k]=grid.at("cuts").at(k).get<std::vector<float>>();
    g.cells.resize((g.cuts[0].size()-1)*(g.cuts[1].size()-1)*(g.cuts[2].size()-1));
    for (const auto& entry:grid.at("faces")) {
        std::array<glm::vec3,4> corners;
        for (int i=0;i<4;++i) corners[i]=g.world(readPoint(entry.at("corners")[i]));
        std::vector<Aperture> openings;
        for (const auto& t:entry.at("open")) {
            Aperture a;
            for (int i=0;i<3;++i) a.triangle[i]=g.world(readPoint(t[i]));
            openings.push_back(a);
        }
        for (const auto& link:entry.at("links")) {
            const auto id=link[0].get<std::size_t>();
            const int side=link[1], axis=side/2;
            g.cells.at(id).at(side)={openings,corners,link[2],axis,entry.at("corners")[0][axis]};
        }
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
        result_=data_->grid.evaluate(eye,view,projection,w,h);
        usedProof_=result_.has_value();
        if (result_) result_->portalVisibility=true;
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
