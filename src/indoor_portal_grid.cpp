#include "indoor_portal_grid.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace viewer {
namespace {
using TileMask = OcclusionTiles::TileMask;
constexpr int columns=OcclusionTiles::columns, rows=OcclusionTiles::rows;

// Project a convex aperture and keep every tile it could touch. Clipping in
// homogeneous coordinates also handles portals between the eye and near plane.
void passRays(const IndoorPortalGrid::Aperture& points,const glm::mat4& clip,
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
} // namespace

IndoorPortalGrid::IndoorPortalGrid(glm::vec3 origin, glm::vec3 along, Cuts cuts)
    : origin_(origin), along_(along), across_(-along.z, 0, along.x), cuts_(std::move(cuts)) {
    for (int k=0; k<3; ++k) dimensions_[k]=int(cuts_[k].size())-1;
    cells_.resize(std::size_t(dimensions_.x)*dimensions_.y*dimensions_.z);
    incoming_.resize(cells_.size());
    for (int axis=0; axis<3; ++axis) {
        const int a=(axis+1)%3, b=(axis+2)%3;
        glm::ivec3 c(0);
        for (int level=0; level<=dimensions_[axis]; ++level) {
            for (c[a]=0; c[a]<dimensions_[a]; ++c[a]) for (c[b]=0; c[b]<dimensions_[b]; ++c[b]) {
                Face face;
                face.coordinate=cuts_[axis][level];
                for (int n=0; n<4; ++n) {
                    glm::vec3 p;
                    p[axis]=face.coordinate;
                    p[a]=cuts_[a][c[a]+(n==1 || n==2)];
                    p[b]=cuts_[b][c[b]+(n>=2)];
                    face.corners[n]=world(p);
                }
                for (int side=0; side<2; ++side) {
                    c[axis]=level-side;
                    if (c[axis]<0 || c[axis]>=dimensions_[axis]) continue;
                    auto next=c;
                    next[axis]+=side ? 1 : -1;
                    const bool outside=next[axis]<0 || next[axis]>=dimensions_[axis];
                    cells_[index(c)][axis*2+side]={faces_.size(),outside ? cells_.size() : index(next)};
                }
                // The builder must supply geometry before a face can block anything.
                face.openings.push_back(face.corners);
                faces_.push_back(std::move(face));
            }
        }
    }
}

glm::vec3 IndoorPortalGrid::world(glm::vec3 p) const {
    return origin_+p.x*along_+glm::vec3(0,p.y,0)+p.z*across_;
}
std::size_t IndoorPortalGrid::index(glm::ivec3 c) const {
    return (std::size_t(c.x)*dimensions_.y+c.y)*dimensions_.z+c.z;
}
void IndoorPortalGrid::setOpenings(std::size_t cell, int side, std::vector<Aperture> openings) {
    faces_.at(cells_.at(cell).at(side).face).openings=std::move(openings);
}

std::optional<OcclusionView> IndoorPortalGrid::evaluate(glm::vec3 eye, const glm::mat4& view,
        const glm::mat4& projection, int width, int height) {
    const auto offset=eye-origin_;
    const glm::vec3 position{glm::dot(offset,along_),offset.y,glm::dot(offset,across_)};
    glm::ivec3 start;
    for (int axis=0; axis<3; ++axis) {
        const auto& lines=cuts_[axis];
        if (position[axis]<=lines.front()+.002f || position[axis]>=lines.back()-.002f) return {};
        start[axis]=int(std::upper_bound(lines.begin(),lines.end(),position[axis])-lines.begin())-1;
    }
    const auto clip=projection*view;
    float farthest=0;
    for (int i=0; i<8; ++i) {
        glm::vec3 p;
        for (int k=0; k<3; ++k) p[k]=(i & (1<<k)) ? cuts_[k].back() : cuts_[k].front();
        farthest=std::max(farthest,(clip*glm::vec4(world(p),1)).w);
    }
    TileMask exits{};
    std::fill(incoming_.begin(),incoming_.end(),TileMask{});
    incoming_[index(start)].fill((1u<<columns)-1);
    const glm::vec2 pixelGuard(4.f/width,4.f/height);
    const float nearPlane=projection[3][2]/(projection[2][2]-1.f);
    constexpr double maximumRayError=planeTolerance/minimumCosine;
    const float nearLimit=(nearPlane+float(maximumRayError+.01))*glm::length(glm::vec3(1/projection[0][0],1/projection[1][1],1));
    // From the eye cell, visit nearer cells on either side before farther
    // ones in each dimension. Every incoming straight path is then present.
    const auto ordered=[](int i,int first) { return i<=first ? first-i : i; };
    for (int x=0; x<dimensions_.x; ++x) for (int y=0; y<dimensions_.y; ++y) for (int z=0; z<dimensions_.z; ++z) {
        const glm::ivec3 cell{ordered(x,start.x),ordered(y,start.y),ordered(z,start.z)};
        const auto id=index(cell);
        const auto& beam=incoming_[id];
        if (std::none_of(beam.begin(),beam.end(),[](auto row){ return row!=0; })) continue;
        for (int side=0; side<6; ++side) {
            const int axis=side/2;
            if ((side%2 && cell[axis]<start[axis]) || (!(side%2) && cell[axis]>start[axis])) continue;
            const auto link=cells_[id][side];
            const auto& face=faces_[link.face];
            auto& reached=link.next==cells_.size() ? exits : incoming_[link.next];
            const float distance=std::abs(position[axis]-face.coordinate);
            // At grazing incidence or near the camera, the projected sheet
            // might not lie inside the baker's inset. Open the entire face.
            bool open=distance<nearLimit;
            if (!open) {
                const float limit=std::max(0.f,(distance-.005f)*float(1./minimumCosine));
                for (auto corner:face.corners) {
                    const auto d=corner-eye;
                    if (glm::dot(d,d)>=limit*limit) { open=true; break; }
                }
            }
            if (open) passRays(face.corners,clip,beam,reached,pixelGuard);
            else for (const auto& aperture:face.openings) passRays(aperture,clip,beam,reached,pixelGuard);
        }
    }
    OcclusionTiles tiles(projection,width,height,farthest+1);
    auto result=tiles.throughPortals(exits,farthest+float(maximumRayError+.10),projection,view);
    if (result) result->portalVisibility=true;
    return result;
}
} // namespace viewer
