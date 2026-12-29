#include "procedural_race_surface.hpp"
#include "procedural_race_geometry.hpp"

namespace viewer::procedural_race_detail {
namespace {
struct SurfacePoint { Point point; Integer height; };
struct Patch {
    std::array<SurfacePoint,3> corners;
    // Road weight is one on asphalt and zero at the outer shoulder boundary.
    std::array<Integer,3> weights;
    bool road;
};
Integer area(const Patch& patch) {
    return cross(patch.corners[1].point-patch.corners[0].point,patch.corners[2].point-patch.corners[0].point);
}
std::array<Integer,3> barycentric(const Patch& patch, Point point) {
    return {{cross(patch.corners[1].point-point,patch.corners[2].point-point),
             cross(patch.corners[2].point-point,patch.corners[0].point-point),
             cross(patch.corners[0].point-point,patch.corners[1].point-point)}};
}
Integer interpolate(const std::array<Integer,3>& weights, const std::array<Integer,3>& values, Integer denominator) {
    return divide(weights[0]*values[0]+weights[1]*values[1]+weights[2]*values[2],denominator);
}
Integer patchHeight(const Patch& patch, Point point, Integer originalHeight) {
    const auto weights=barycentric(patch,point);
    const auto denominator=area(patch);
    const auto height=interpolate(weights,{{patch.corners[0].height,patch.corners[1].height,patch.corners[2].height}},denominator);
    const auto blend=std::clamp(interpolate(weights,patch.weights,denominator),Integer(0),fixed);
    return originalHeight+divide((height-originalHeight)*blend,fixed);
}
void append(Primitive& mesh, const std::vector<SurfacePoint>& polygon) {
    if (polygon.size()<3) return;
    for (std::size_t i=1;i+1<polygon.size();++i) {
        const auto& a=polygon[0]; const auto& b=polygon[i+1]; const auto& c=polygon[i];
        if (cross(c.point-a.point,b.point-a.point)<=2) continue;
        const auto dx=b.point-a.point,dz=c.point-a.point;
        const auto dy=b.height-a.height,ey=c.height-a.height;
        const auto direction=normal(dy*dz.z-dx.z*ey,dx.z*dz.x-dx.x*dz.z,dx.x*ey-dy*dz.x);
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& p:{a,b,c}) mesh.vertices.push_back(vertex(p.point,p.height,direction));
        mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2});
    }
}
std::vector<Patch> roadPatches(const ProceduralRaceData& data, Integer margin) {
    struct Section { std::array<SurfacePoint,4> points; };
    std::vector<Section> sections;
    for (std::size_t i=0;i<data.course.size();++i) {
        const auto& p=data.course[i];
        const auto& before=data.course[(i+data.course.size()-1)%data.course.size()];
        const auto& after=data.course[(i+1)%data.course.size()];
        const Point tangent{Integer(after.x)-before.x,Integer(after.z)-before.z};
        const Point center{p.x,p.z}, side{-tangent.z,tangent.x};
        const auto inner=scale(side,data.roadWidth/2+margin,length(tangent));
        const auto outer=scale(side,data.roadWidth/2+raceRoadShoulderMeters*unit,length(tangent));
        sections.push_back({{{{center-outer,p.height},{center-inner,p.height},
                              {center+inner,p.height},{center+outer,p.height}}}});
    }
    std::vector<Patch> result;
    for (std::size_t i=0;i<sections.size();++i) {
        const auto& a=sections[i].points; const auto& b=sections[(i+1)%sections.size()].points;
        for (std::size_t strip=0;strip<3;++strip) {
            const std::array<Integer,4> weights{{strip==0?0:fixed,strip==0?0:fixed,strip==2?0:fixed,strip==2?0:fixed}};
            result.push_back({{{a[strip],b[strip],b[strip+1]}},{{weights[0],weights[1],weights[2]}},strip==1});
            result.push_back({{{a[strip],b[strip+1],a[strip+1]}},{{weights[0],weights[2],weights[3]}},strip==1});
        }
    }
    return result;
}
} // namespace

void smoothRaceRoadProfile(ProceduralRaceData& data) {
    const auto count=data.course.size();
    std::vector<double> arc(count+1,0), heights;
    for (std::size_t i=0;i<count;++i) {
        const auto& a=data.course[i]; const auto& b=data.course[(i+1)%count];
        arc[i+1]=arc[i]+std::hypot(double(b.x)-a.x,double(b.z)-a.z)/unit;
        heights.push_back(double(a.height)/unit);
    }
    const auto sample=[&](double distance) {
        distance=std::fmod(distance,arc.back()); if (distance<0) distance+=arc.back();
        const auto i=std::min(count-1,std::size_t(std::upper_bound(arc.begin(),arc.end(),distance)-arc.begin()-1));
        return heights[i]+(heights[(i+1)%count]-heights[i])*(distance-arc[i])/(arc[i+1]-arc[i]);
    };
    std::vector<double> smooth(count);
    // A 20 m Gaussian softens bumps without erasing the course's hills. Sampling
    // by meters avoids over-weighting the dense points around tight bends.
    for (std::size_t i=0;i<count;++i) {
        double total=0;
        for (int offset=-60;offset<=60;offset+=2) {
            const auto weight=std::exp(-double(offset*offset)/(2*20*20));
            smooth[i]+=sample(arc[i]+offset)*weight; total+=weight;
        }
        smooth[i]/=total;
    }
    // Limit climbs and descents to 8%, including the loop seam. Two complete
    // sweeps in each direction propagate the bound around the entire circuit.
    for (int pass=0;pass<2;++pass) {
        for (std::size_t i=0;i<count;++i) {
            const auto next=(i+1)%count;
            smooth[next]=std::min(smooth[next],smooth[i]+.08*(arc[i+1]-arc[i]));
        }
        for (std::size_t i=count;i-->0;) {
            const auto next=(i+1)%count;
            smooth[i]=std::min(smooth[i],smooth[next]+.08*(arc[i+1]-arc[i]));
        }
    }
    for (std::size_t i=0;i<count;++i) data.course[i].height=static_cast<std::int32_t>(std::llround(smooth[i]*unit));
}

void gradeRaceRoadSurface(Model& model, const ProceduralRaceData& data) {
    Terrain raw; raw.heights.assign(data.heights.begin(),data.heights.end());
    // The collision ribbon extends 4/1024 m beyond the visible asphalt, covering
    // horizontal intersection rounding where very steep cuts meet the road.
    const auto patches=roadPatches(data,4);
    // Retain six fractional bits while cutting terrain. Rounding after every
    // half-plane subtraction can otherwise leave thin strips of the original
    // hillside across a shared road cross-section.
    constexpr Integer clipPrecision=64;
    std::vector<std::array<Point,3>> footprints;
    for (const auto& patch:patches) {
        std::array<Point,3> footprint;
        for (std::size_t i=0;i<3;++i) footprint[i]=scale(patch.corners[i].point,clipPrecision,1);
        footprints.push_back(footprint);
    }
    static constexpr int cells=gridSide-1;
    std::vector<std::vector<std::size_t>> buckets(cells*cells);
    const auto cell=[](Integer value) { return std::clamp(int((value+halfExtent)/gridStep),0,cells-1); };
    for (std::size_t i=0;i<patches.size();++i) {
        const auto& corners=patches[i].corners;
        Integer x0=corners[0].point.x,x1=x0,z0=corners[0].point.z,z1=z0;
        for (const auto& p:corners) { x0=std::min(x0,p.point.x); x1=std::max(x1,p.point.x); z0=std::min(z0,p.point.z); z1=std::max(z1,p.point.z); }
        for (int z=cell(z0);z<=cell(z1);++z) for (int x=cell(x0);x<=cell(x1);++x)
            buckets[std::size_t(z*cells+x)].push_back(i);
    }
    Primitive terrain; terrain.material=model.primitives[0].material;
    // Keep original vertices and lighting for every untouched landscape face.
    terrain.vertices=std::move(model.primitives[0].vertices);
    Primitive road; road.material=1;
    // Emit the ribbon directly, sharing exact cross-section endpoints. Clipping
    // asphalt to grid cells would introduce rounding cracks at those crossings.
    for (const auto& patch:patches) if (patch.road) {
        std::vector<SurfacePoint> polygon(patch.corners.begin(),patch.corners.end());
        append(terrain,polygon);
    }
    for (const auto& patch:roadPatches(data,0)) if (patch.road) {
        std::vector<SurfacePoint> polygon(patch.corners.begin(),patch.corners.end());
        for (auto& p:polygon) p.height+=roadLift;
        append(road,polygon);
    }
    for (int z=0;z<cells;++z) for (int x=0;x<cells;++x) for (int triangle=0;triangle<2;++triangle) {
        const auto a=std::uint32_t(z*gridSide+x),b=a+gridSide,c=b+1,d=a+1;
        const std::array<std::uint32_t,3> face=triangle==0?std::array<std::uint32_t,3>{{a,c,b}}:std::array<std::uint32_t,3>{{a,d,c}};
        std::vector<Point> original;
        for (const auto i:face) original.push_back(scale(raw.point(int(i%gridSide),int(i/gridSide)),clipPrecision,1));
        std::vector<std::vector<Point>> remaining{original};
        bool changed=false;
        for (const auto index:buckets[std::size_t(z*cells+x)]) {
            const auto& patch=patches[index];
            if (area(patch)<=2) continue;
            std::vector<std::vector<Point>> outside;
            for (auto polygon:remaining) {
                auto inside=polygon;
                for (std::size_t edge=0;edge<3;++edge)
                    inside=clip(std::move(inside),footprints[index][edge],footprints[index][(edge+1)%3]);
                if (inside.size()<3) { outside.push_back(std::move(polygon)); continue; }
                changed=true;
                std::vector<SurfacePoint> surface;
                for (const auto precise:inside) {
                    const auto p=scale(precise,1,clipPrecision);
                    surface.push_back({p,patchHeight(patch,p,raw.height(p,x,z,triangle))});
                }
                if (!patch.road) append(terrain,surface);
                // Subtract this patch as disjoint convex pieces, preserving all
                // of the original terrain outside the narrow grading corridor.
                for (std::size_t edge=0;edge<3 && polygon.size()>=3;++edge) {
                    const auto p=footprints[index][edge],q=footprints[index][(edge+1)%3];
                    auto piece=clip(polygon,q,p);
                    if (piece.size()>=3) outside.push_back(std::move(piece));
                    polygon=clip(std::move(polygon),p,q);
                }
            }
            remaining=std::move(outside);
        }
        if (!changed) terrain.indices.insert(terrain.indices.end(),{face[0],face[2],face[1]});
        else for (const auto& polygon:remaining) {
            Integer twiceArea=0,longestEdge=0;
            for (std::size_t i=0;i<polygon.size();++i) {
                const auto next=(i+1)%polygon.size();
                twiceArea+=cross(polygon[i]-polygon[0],polygon[next]-polygon[0]);
                longestEdge=std::max(longestEdge,length(polygon[next]-polygon[i]));
            }
            // Subtraction remnants thinner than two clipping units (1/32768 m)
            // have no representable width in the published 1/1024 m mesh.
            if (twiceArea<=2*longestEdge) continue;
            std::vector<SurfacePoint> surface;
            for (const auto precise:polygon) {
                const auto p=scale(precise,1,clipPrecision);
                surface.push_back({p,raw.height(p,x,z,triangle)});
            }
            append(terrain,surface);
        }
    }
    model.primitives[0]=std::move(terrain);
    model.primitives.push_back(std::move(road));
    DrawInstance draw{1,glm::mat4(1),"roads_procedural_asphalt"}; draw.terrainOverlay=true; model.draws.push_back(draw);
    for (const auto& mesh:model.primitives) for (const auto& value:mesh.vertices) {
        model.boundsMin=glm::min(model.boundsMin,value.position); model.boundsMax=glm::max(model.boundsMax,value.position);
    }
}
} // namespace viewer::procedural_race_detail
