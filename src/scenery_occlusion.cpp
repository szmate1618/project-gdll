#include "scenery_occlusion.hpp"
#include "scenery_panels.hpp"
#include "terrain_horizon.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <unordered_map>

namespace viewer {
namespace {
using Point = glm::dvec3;
constexpr double eyeRadius=.25, guard=eyeRadius+.005;
constexpr float neighborhoodStep=8, searchRadius=96;
struct Source {
    std::vector<SceneryWall> walls, merged;
    std::vector<SceneryTriangle> roofs;
};

bool suffix(std::string_view name, std::string_view end) {
    return name.size()>=end.size() && name.substr(name.size()-end.size())==end;
}

Source extract(const Model& model, const DrawInstance& draw) {
    Source result;
    const auto& mesh=model.primitives[draw.primitive];
    if (mesh.material<0) return result;
    const auto& mat=model.materials[mesh.material];
    if (!mat.doubleSided || mat.alphaMode!="OPAQUE") return result;
    if (suffix(draw.name,"_walls")) {
        result.walls=sceneryWalls(mesh,draw.transform);
        result.merged=result.walls;
        mergeSceneryWalls(result.merged);
    } else {
        for (std::size_t i=0; i+2<mesh.indices.size(); i+=3) {
            SceneryTriangle triangle;
            for (int j=0; j<3; ++j)
                triangle[j]=glm::vec3(draw.transform*glm::vec4(mesh.vertices[mesh.indices[i+j]].position,1));
            result.roofs.push_back(triangle);
        }
    }
    return result;
}

// Clip a row of whole tiles against inward-facing half-planes. The minimum
// over the four corners occurs at the endpoint chosen by each coefficient.
struct Edge { double x,y,c; };
struct Coverage {
    int width, height;
    Point eye, origin, dx, dy;
    glm::dmat3 clip;
    double distance;
    unsigned char* tiles;

    Edge edge(Point normal, double offset) const {
        const double a=glm::dot(normal,dx), b=glm::dot(normal,dy);
        return {a,b,offset+glm::dot(normal,origin)+std::min(0.,a)+std::min(0.,b)-.04*(std::abs(a)+std::abs(b))};
    }

    // Only the interior of a single convex face can certify a tile. Combining
    // masks from different eyes first could seal a real window between them.
    template<std::size_t N>
    bool add(const std::array<glm::vec3,N>& points, bool twoSided) const {
        Point v[N];
        double l=1,r=-1,b=1,t=-1;
        for (std::size_t i=0; i<N; ++i) {
            v[i]=Point(points[i])-eye;
            const auto p=clip*v[i];
            if (!(p.z>2 && p.z<distance-1 && glm::dot(v[i],v[i])<(distance-1)*(distance-1))) return false;
            l=std::min(l,p.x/p.z); r=std::max(r,p.x/p.z);
            b=std::min(b,p.y/p.z); t=std::max(t,p.y/p.z);
        }
        // Faces crossing the viewport border may extend far beyond the
        // image. Clip before converting any extent to a tile index.
        l=std::max(l,-1.); r=std::min(r,1.);
        b=std::max(b,-1.); t=std::min(t,1.);
        if (!(l<r && b<t)) return false;
        const int x0=int(std::ceil((l+1)*(.5*width))), x1=int(std::floor((r+1)*(.5*width)));
        const int y0=int(std::ceil((b+1)*(.5*height))), y1=int(std::floor((t+1)*(.5*height)));
        if ((x1-x0)*(y1-y0)<24) return false;

        const auto winding=glm::cross(v[1]-v[0],v[2]-v[0]);
        const auto n=twoSided && glm::dot(winding,v[0])>0 ? -winding : winding;
        const double d=-glm::dot(n,v[0]);
        const auto absN=glm::abs(n);
        if (!(d>guard*(absN.x+absN.y+absN.z)+1e-8)) return false;
        Point corners[8];
        double inverse[8];
        for (int i=0; i<8; ++i) {
            corners[i]=Point(i&1 ? guard : -guard,i&2 ? guard : -guard,i&4 ? guard : -guard);
            inverse[i]=1./(d+glm::dot(n,corners[i]));
        }

        // For each edge, s measures inward distance and h measures distance
        // above the face. For a proxy point behind it (h<=0), require
        // s >= h * min(s_eye/h_eye). The positive denominator makes the
        // extremum occur at a corner of the eye box, even on a sloped roof.
        Edge edges[N+1];
        for (std::size_t i=0; i<N; ++i) {
            const auto inward=glm::cross(winding,v[(i+1)%N]-v[i]);
            const double s=-glm::dot(inward,v[i]);
            double slope=std::numeric_limits<double>::infinity();
            for (int j=0; j<8; ++j)
                slope=std::min(slope,(s+glm::dot(inward,corners[j]))*inverse[j]);
            edges[i]=edge(inward-slope*n,s-slope*d);
        }
        edges[N]=edge(-n,-d);
        bool covered=false;
        for (int y=y0; y<y1; ++y) {
            int left=x0,right=x1;
            for (const auto& e:edges) {
                const double c=e.y*y+e.c;
                const bool first=e.x*left+c>=0,last=e.x*(right-1)+c>=0;
                if (first && last) continue;
                if (!first && !last) { left=right; break; }
                if (!first) left=int(std::ceil(-c/e.x));
                else right=int(std::floor(-c/e.x))+1;
                if (left>=right) break;
            }
            if (left>=right) continue;
            std::fill(tiles+y*width+left,tiles+y*width+right,1);
            covered=true;
        }
        return covered;
    }
};
} // namespace

struct SceneryOcclusion::Neighborhood {
    const Model& model;
    glm::vec3 anchor{};
    bool ready=false, weak=false;
    glm::vec3 weakDirection{};
    std::unordered_map<std::size_t,Source> sources;
    std::vector<SceneryTriangle> ground;

    explicit Neighborhood(const Model& scene) : model(scene) {}
    void update(const ModelVisibility& visibility, const TerrainHorizon& terrain, glm::vec3 eye) {
        if (ready && glm::distance(eye,anchor)<=neighborhoodStep) return;
        ready=true;
        weak=false;
        anchor=eye;
        std::vector<std::size_t> ids;
        visibility.query({eye-glm::vec3(searchRadius),eye+glm::vec3(searchRadius)},ids);
        auto previous=std::move(sources);
        sources.clear();
        for (auto id:ids) {
            const auto& draw=model.draws[id];
            if (draw.horizontalMotionRadius!=0 || draw.fence || draw.lowDetail || draw.name.rfind("building_",0)!=0 ||
                !(suffix(draw.name,"_walls") || suffix(draw.name,"_roof"))) continue;
            const auto& bounds=visibility.detailBounds(id);
            const float nearest=glm::distance(eye,glm::clamp(eye,bounds.minimum,bounds.maximum));
            // Keep the entire neighborhood, including the reuse box, on the
            // detailed side of the LoD switch at the minimum magnification.
            if (nearest>searchRadius || (draw.detailDistance>0 &&
                nearest+neighborhoodStep+1>=draw.detailDistance)) continue;
            const auto old=previous.find(id);
            auto source=old==previous.end() ? extract(model,draw) : std::move(old->second);
            if (!source.walls.empty() || !source.roofs.empty()) sources.emplace(id,std::move(source));
        }
        ground.clear();
        glm::ivec2 lo,hi;
        int stride;
        if (!terrain.patch(eye,72,lo,hi,stride)) return;
        const auto& draw=model.draws.front();
        const auto& mesh=model.primitives[draw.primitive];
        const auto vertex=[&](int i) {
            return glm::vec3(draw.transform*glm::vec4(mesh.vertices[i].position,1));
        };
        // Same diagonal and winding as the topology checked by TerrainHorizon.
        for (int z=lo.y; z<hi.y; ++z) for (int x=lo.x; x<hi.x; ++x) {
            const int i=z*stride+x;
            const auto a=vertex(i), b=vertex(i+stride), c=vertex(i+stride+1), d=vertex(i+1);
            ground.push_back({a,b,c});
            ground.push_back({a,c,d});
        }
    }
};

SceneryOcclusion::SceneryOcclusion(const Model& model, bool scalar)
    : nearby_(std::make_unique<Neighborhood>(model)), project_(selectProjection(scalar)) {}
SceneryOcclusion::~SceneryOcclusion() = default;

bool SceneryOcclusion::reusable(glm::vec3 eye, const glm::mat4& projection) const {
    return stage_!=SceneryStage::Off && projection==projection_ &&
           glm::all(glm::lessThanEqual(glm::abs(eye-eye_),glm::vec3(eyeRadius)));
}

bool SceneryOcclusion::prepare(const ModelVisibility& visibility, const TerrainHorizon& terrain,
        glm::vec3 eye, const glm::mat4& view, const glm::mat4& projection,
        float distance, int width, int height, SceneryStage stage) {
    stats={};
    stage_=SceneryStage::Off;
    if (stage==SceneryStage::Off || distance<100 || width<=0 || height<=0 ||
        !terrain.supported() || !(projection[0][0]>.25f && projection[1][1]>1.f)) return false;
    nearby_->update(visibility,terrain,eye);
    const auto forward=-glm::vec3(view[0][2],view[1][2],view[2][2]);
    if (stage==SceneryStage::Adaptive && (nearby_->sources.empty() ||
        (nearby_->weak && glm::dot(nearby_->weakDirection,forward)>.985f))) {
        stats.bypass=true;
        return false;
    }
    matrix_=projection*view;
    projection_=projection;
    eye_=eye;
    pad_={2.f*columns/width,2.f*rows/height};
    const auto clip=glm::dmat3(glm::dvec3(projection[0][0],0,0),glm::dvec3(0,projection[1][1],0),
                              glm::dvec3(0,0,-1))*glm::dmat3(view);
    const auto rays=glm::inverse(clip)*double(distance);
    std::array<unsigned char,columns*rows> tiles{};
    const Coverage coverage{columns,rows,eye,rays*Point(-1,-1,1),rays[0]*(2./columns),
                            rays[1]*(2./rows),clip,distance,tiles.data()};
    for (const auto& entry:nearby_->sources) {
        const auto& source=entry.second;
        for (auto w:stage==SceneryStage::Walls ? source.walls : source.merged) {
            const std::array<glm::vec3,4> quad{{{w.a.x,w.bottom,w.a.y},{w.b.x,w.bottom,w.b.y},
                                               {w.b.x,w.top,w.b.y},{w.a.x,w.top,w.a.y}}};
            stats.walls+=coverage.add(quad,true);
        }
        if (stage>=SceneryStage::Surfaces)
            for (const auto& triangle:source.roofs) stats.roofs+=coverage.add(triangle,true);
    }
    if (stage==SceneryStage::Adaptive) {
        nearby_->weak=stats.walls+stats.roofs<3;
        nearby_->weakDirection=forward;
        if (nearby_->weak) { stats.bypass=true; return false; }
    }
    if (stage>=SceneryStage::Surfaces)
        for (const auto& triangle:nearby_->ground) stats.terrain+=coverage.add(triangle,false);
    if (!stats.walls && !stats.roofs && !stats.terrain) return false;
    for (int y=0; y<rows; ++y) {
        int sum=0;
        for (int x=0; x<columns; ++x) {
            sum+=!tiles[y*columns+x];
            open_[(y+1)*(columns+1)+x+1]=open_[y*(columns+1)+x+1]+sum;
        }
    }
    stats.covered=columns*rows-open_.back();
    stage_=stage;
    return true;
}
} // namespace viewer
