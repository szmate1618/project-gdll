#include "occlusion_tiles.hpp"
#include "visibility.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
using Polygon = std::array<glm::dvec3, 8>;

// Clip in view space before dividing by depth. A surface between the camera
// and its near plane cannot occlude anything in the rendered image.
int clipDepth(const Polygon& in, int n, Polygon& out, double plane, bool keepGreater) {
    int used = 0;
    for (int i = 0; i < n; ++i) {
        const auto a = in[(i+n-1)%n], b = in[i];
        const bool aIn = keepGreater ? a.z >= plane : a.z <= plane;
        const bool bIn = keepGreater ? b.z >= plane : b.z <= plane;
        if (aIn != bIn) out[used++] = a + (b-a)*((plane-a.z)/(b.z-a.z));
        if (bIn) out[used++] = b;
    }
    return used;
}
double cross(glm::dvec2 a, glm::dvec2 b) { return a.x*b.y-a.y*b.x; }
}

bool OcclusionView::hides(const VisibilityBounds& b) const {
    const auto center=(b.minimum+b.maximum)*.5f, half=(b.maximum-b.minimum)*.5f;
    for (int i=0;i<coneCount;++i) {
        const auto& cone=cones[i];
        int j=0;
        for (;j<cone.count;++j) {
            const auto& p=cone.planes[j];
            if (glm::dot(glm::vec3(p),center)+p.w-glm::dot(cone.magnitudes[j],half)<=.025f) break;
        }
        if (j==cone.count) return true;
    }
    return false;
}

OcclusionTiles::OcclusionTiles(const glm::mat4& projection, int width, int height, float limit, bool fullViewOnly)
    : scale_(projection[0][0], projection[1][1]), pixelGuard_(4.f/width,4.f/height),
      near_(projection[3][2]/(projection[2][2]-1.f)+.015f), limit_(limit),
      fullViewOnly_(fullViewOnly) {}

void OcclusionTiles::add(const glm::vec3* points, int count, bool doubleSided, const glm::mat4& view) {
    if (fullViewOnly_) coverFace<1,1>(points, count, doubleSided, view);
    else coverFace<maxColumns,maxRows>(points, count, doubleSided, view);
}

template<int columns, int rows>
void OcclusionTiles::coverFace(const glm::vec3* points, int count, bool doubleSided, const glm::mat4& view) {
    Polygon a, b;
    bool allNear = true, allFar = true;
    for (int i=0; i<count; ++i) {
        const auto p = view * glm::vec4(points[i],1);
        a[i] = {p.x,p.y,-p.z};
        allNear &= a[i].z < near_;
        allFar &= a[i].z > limit_;
    }
    if (allNear || allFar) return;
    count = clipDepth(a,count,b,near_,true);
    count = clipDepth(b,count,a,limit_,false);
    if (count < 3) return;
    std::array<glm::dvec2,8> pts;
    glm::dvec2 lo(1), hi(-1);
    double nearest = limit_, farthest = near_, area = 0;
    for (int i=0; i<count; ++i) {
        pts[i] = glm::dvec2(scale_)*glm::dvec2(a[i])/a[i].z;
        lo = glm::min(lo,pts[i]); hi = glm::max(hi,pts[i]);
        nearest = std::min(nearest,a[i].z); farthest = std::max(farthest,a[i].z);
    }
    lo=glm::max(lo,glm::dvec2(-1)); hi=glm::min(hi,glm::dvec2(1));
    if (hi.x-lo.x < 2./columns || hi.y-lo.y < 2./rows) return;
    for (int i=0; i<count; ++i) area += cross(pts[i],pts[(i+1)%count]);
    if (std::abs(area)<1e-10 || (!doubleSided && area <= 0)) return;
    const glm::dvec2 guard = glm::dvec2(pixelGuard_) + .008*glm::dvec2(scale_)/nearest;
    const glm::dvec2 halfTile(1./columns,1./rows);
    const int x0=std::max(0,int(std::floor((lo.x+1)*columns/2)));
    const int x1=std::min(columns-1,int(std::floor((hi.x+1)*columns/2)));
    const int y0=std::max(0,int(std::floor((lo.y+1)*rows/2)));
    const int y1=std::min(rows-1,int(std::floor((hi.y+1)*rows/2)));
    for (int y=y0; y<=y1; ++y) {
        unsigned mask = 0;
        for (int x=x0; x<=x1; ++x) mask |= 1u<<x;
        for (int i=0; i<count && mask; ++i) {
            const auto edge = pts[(i+1)%count]-pts[i];
            if (glm::dot(edge,edge)<1e-20) continue;
            const auto normal = (area>0 ? 1. : -1.) * glm::dvec2(-edge.y,edge.x);
            const double minDot = glm::dot(normal,pts[i])+glm::dot(glm::abs(normal),halfTile+guard);
            const double atRow = normal.y*((2.*y+1)/rows-1);
            for (int x=x0; x<=x1; ++x)
                if (normal.x*((2.*x+1)/columns-1)+atRow <= minDot) mask &= ~(1u<<x);
        }
        for (int x=x0; x<=x1; ++x) if (mask & (1u<<x)) {
            auto& z=depths_[y*columns+x];
            if (z==0 || z>farthest) z=static_cast<float>(farthest);
        }
    }
}

void OcclusionTiles::add(const OcclusionSurface& surface, const glm::mat4& view) {
    if (fullViewOnly_) coverSurface<1,1>(surface, view);
    else coverSurface<maxColumns,maxRows>(surface, view);
}

template<int columns, int rows>
void OcclusionTiles::coverSurface(const OcclusionSurface& surface, const glm::mat4& view) {
    // Shared triangle edges cancel in pairs. Odd crossing parity certifies
    // coverage; every tile touched by a surviving boundary remains open.
    projected_.clear();
    double farthest=near_, nearest=limit_;
    for (const auto p:surface.points) {
        const auto q=view*glm::vec4(p,1);
        const double z=-q.z;
        if (z<=near_ || z>=limit_) return;
        projected_.push_back(glm::dvec2(q)*glm::dvec2(scale_)/z);
        farthest=std::max(farthest,z); nearest=std::min(nearest,z);
    }
    const auto guard=glm::dvec2(pixelGuard_)+.008*glm::dvec2(scale_)/nearest;
    for (int y=0;y<rows;++y) {
        const double cy=(2.*y+1)/rows-1, bottom=cy-1./rows-guard.y, top=cy+1./rows+guard.y;
        unsigned inside=0, touched=0;
        for (const auto edge:surface.boundary) {
            auto a=projected_[edge[0]], b=projected_[edge[1]];
            if(a.y>b.y) std::swap(a,b);
            if(a.y>top || b.y<bottom) continue;
            const double dy=b.y-a.y;
            if(a.y<=cy && b.y>cy) {
                const double cut=a.x+(b.x-a.x)*((cy-a.y)/dy);
                for (int x=0;x<columns;++x) if ((2.*x+1)/columns-1<cut) inside^=1u<<x;
            }
            const double t0=dy>0 ? std::clamp((bottom-a.y)/dy,0.,1.) : 0.;
            const double t1=dy>0 ? std::clamp((top-a.y)/dy,0.,1.) : 1.;
            const double x0=a.x+(b.x-a.x)*t0, x1=a.x+(b.x-a.x)*t1;
            for(int x=0;x<columns;++x) {
                const double cx=(2.*x+1)/columns-1;
                if(cx+1./columns+guard.x>=std::min(x0,x1) && cx-1./columns-guard.x<=std::max(x0,x1))
                    touched|=1u<<x;
            }
        }
        for(int x=0;x<columns;++x) if((inside&~touched)&(1u<<x)) {
            auto& z=depths_[y*columns+x];
            if(z==0 || z>farthest) z=static_cast<float>(farthest);
        }
    }
}

std::optional<OcclusionView> OcclusionTiles::throughPortals(const TileMask& openings,
        float farthest, const glm::mat4& projection, const glm::mat4& view) {
    for (int y=0; y<rows; ++y)
        for (int x=0; x<columns; ++x) depths_[y*columns+x]=(openings[y] & (1u<<x)) ? 0.f : farthest;
    return visibleRegion<maxColumns,maxRows>(projection,view);
}

std::optional<OcclusionView> OcclusionTiles::result(const glm::mat4& projection, const glm::mat4& view) const {
    return fullViewOnly_ ? visibleRegion<1,1>(projection, view) : visibleRegion<maxColumns,maxRows>(projection, view);
}

template<int columns, int rows>
std::optional<OcclusionView> OcclusionTiles::visibleRegion(const glm::mat4& projection, const glm::mat4& view) const {
    int x0=columns, x1=-1, y0=rows, y1=-1, covered=0;
    float far=0;
    for (int y=0; y<rows; ++y) for (int x=0; x<columns; ++x) {
        const float z=depths_[y*columns+x];
        if (z>0) { ++covered; far=std::max(far,z); }
        else { x0=std::min(x0,x); x1=std::max(x1,x); y0=std::min(y0,y); y1=std::max(y1,y); }
    }
    if (covered == 0 || (x1 >= 0 && covered < 4)) return {};
    OcclusionView result{};
    result.coveredTiles=covered;
    result.query=projection*view;
    far += .1f;
    auto m=projection;
    if (x1<0) {
        const float near=projection[3][2]/(projection[2][2]-1.f);
        m[2][2]=-(far+near)/(far-near); m[3][2]=-2*far*near/(far-near);
        result.query=m*view; result.full=result.cropped=true;
        result.coveredTiles=maxColumns*maxRows;
        return result;
    }
    // At the last blocker depth the widened aperture contains the full view.
    // Beyond that depth it contains every ray through every uncovered tile.
    // Before that depth it contains the original frustum including the eye.
    const glm::vec2 half(float(x1-x0+1)/columns,float(y1-y0+1)/rows);
    const glm::vec2 center(float(x0+x1+1)/columns-1,float(y0+y1+1)/rows-1);
    const float shift = far*std::max(1.f/half.x-1.f,1.f/half.y-1.f);
    for (int axis=0; axis<2; ++axis) {
        m[axis][axis] /= half[axis];
        m[2][axis]=center[axis]/half[axis];
        m[3][axis]=center[axis]*far/half[axis];
    }
    m[3][3]=shift;
    result.cropped=x0>0 || x1<columns-1 || y0>0 || y1<rows-1;
    if (result.cropped) result.query=m*view;
    // A facade can occupy the centre of the screen with sky on every side.
    // Find disjoint solid tile rectangles, keeping their own depth bounds.
    auto unused=depths_;
    const auto clip=glm::transpose(projection*view);
    for (auto& cone:result.cones) {
        int best=0,left=0,right=0,bottom=0,top=0;
        for (int low=0;low<rows;++low) {
            unsigned mask=(1u<<columns)-1;
            for (int high=low;high<rows && mask;++high) {
                for(int x=0;x<columns;++x) if (!unused[high*columns+x]) mask&=~(1u<<x);
                int start=0;
                for(int x=0;x<=columns;++x) if (x==columns || !(mask&(1u<<x))) {
                    const int area=(x-start)*(high-low+1);
                    if (area>best) { best=area; left=start; right=x; bottom=low; top=high+1; }
                    start=x+1;
                }
            }
        }
        if (best<4) break;
        float depth=0;
        for (int y=bottom;y<top;++y) for(int x=left;x<right;++x) {
            auto& z=unused[y*columns+x]; depth=std::max(depth,z); z=0;
        }
        const auto plane=[&](glm::vec4 p) {
            p/=glm::length(glm::vec3(p)); cone.planes[cone.count]=p;
            cone.magnitudes[cone.count++]=glm::abs(glm::vec3(p));
        };
        plane(clip[3]-glm::vec4(0,0,0,depth+.1f));
        if(left) plane(clip[0]-(2.f*left/columns-1)*clip[3]);
        if(right<columns) plane((2.f*right/columns-1)*clip[3]-clip[0]);
        if(bottom) plane(clip[1]-(2.f*bottom/rows-1)*clip[3]);
        if(top<rows) plane((2.f*top/rows-1)*clip[3]-clip[1]);
        ++result.coneCount;
    }
    return result.cropped || result.coneCount ? std::optional<OcclusionView>(result) : std::nullopt;
}
} // namespace viewer
