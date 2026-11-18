#include "occlusion_tiles.hpp"
#include "visibility.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
const auto projection=glm::perspective(glm::radians(90.f),1.f,.1f,1000.f);
const glm::mat4 view(1);

bool rejected(const OcclusionView& result,glm::vec3 p) {
    const VisibilityBounds bounds{p-glm::vec3(.001f),p+glm::vec3(.001f)};
    return !Frustum(result.query).intersects(bounds.minimum,bounds.maximum) || result.hides(bounds);
}
void require(bool condition,const char* reason) { if(!condition) throw std::runtime_error(reason); }
void run() {
    const auto sheet=[](float left,float right,float depth) {
        return std::array<glm::vec3,4>{{{left,-5,-depth},{right,-5,-depth},{right,5,-depth},{left,5,-depth}}};
    };
    auto wall=sheet(-5,5,3);
    OcclusionTiles solid(projection,800,800,12);
    solid.add(wall.data(),4,false,view);
    const auto full=solid.result(projection,view);
    require(full && full->full && rejected(*full,{0,0,-50}) && !rejected(*full,{0,0,-2}),
            "A complete opaque wall must limit only the geometry behind it");
    std::reverse(wall.begin(),wall.end());
    OcclusionTiles back(projection,800,800,12);
    back.add(wall.data(),4,false,view);
    const auto tooNear=sheet(-5,5,.05f);
    back.add(tooNear.data(),4,true,view);
    require(!back.result(projection,view),"Back faces and geometry before the near plane cannot block the camera");

    // This narrow aperture lies between sample centres. Its real boundary
    // must keep the tile open even though no centre ray passes through it.
    OcclusionSurface ring;
    const auto outer=sheet(-5,5,3);
    ring.points.assign(outer.begin(),outer.end());
    ring.points.insert(ring.points.end(),{{-.01f,-2,-3},{.01f,-2,-3},{.01f,2,-3},{-.01f,2,-3}});
    ring.boundary={{{0,1}},{{1,2}},{{2,3}},{{3,0}},{{4,5}},{{5,6}},{{6,7}},{{7,4}}};
    OcclusionTiles tiles(projection,800,800,12);
    tiles.add(ring,view);
    const auto open=tiles.result(projection,view);
    require(open && !open->full && !rejected(*open,{0,0,-30}) && rejected(*open,{20,0,-30}),
            "A partial wall must hide distant scenery beside the aperture and preserve the opening");
    require(!rejected(*open,{1.8f,0,-2}),"The expanded query must keep the near foreground outside the aperture");
    const VisibilityBounds crossing{{0,-.5f,-30},{20,.5f,-29}};
    require(!open->hides(crossing),"A cell that crosses the aperture must survive as a whole");
    OcclusionTiles wholeView(projection,800,800,12,true);
    wholeView.add(ring,view);
    require(!wholeView.result(projection,view),"A narrow opening must disable full-view culling");
    auto offsetRing = ring;
    for (std::size_t i = 4; i < offsetRing.points.size(); ++i) offsetRing.points[i].x += 1.7f;
    wholeView.add(offsetRing,view);
    require(!wholeView.result(projection,view),"An opening away from the central ray must keep the view open");
    wholeView.add(outer.data(),4,true,view);
    const auto closed=wholeView.result(projection,view);
    require(wholeView.fullViewCovered() && closed && closed->full && rejected(*closed,{0,0,-30}),
            "One opaque wall covering the viewport must activate full-view culling");

    OcclusionTiles apertures(projection,800,800,20);
    OcclusionTiles::TileMask reachable{};
    reachable[2]=1u<<3; reachable[5]=1u<<8;
    const auto twoDoors=apertures.throughPortals(reachable,12,projection,view);
    require(twoDoors && !twoDoors->full && rejected(*twoDoors,{0,0,-80}),
            "Separated room exits should hide distant geometry between the openings");
    for (const float depth:{2.f,10.f,50.f,200.f}) {
        for (const auto tile:{glm::ivec2(3,2),glm::ivec2(8,5)}) {
            const auto ndc=glm::vec2((2.f*tile.x+1)/OcclusionTiles::columns-1,
                                     (2.f*tile.y+1)/OcclusionTiles::rows-1);
            require(!rejected(*twoDoors,{ndc.x*depth,ndc.y*depth,-depth}),"Keep sight through either doorway");
        }
    }
    require(!rejected(*twoDoors,{4,0,-6}),"Keep foreground through the depth of the building");
    reachable.fill((1u<<OcclusionTiles::columns)-1);
    require(!apertures.throughPortals(reachable,12,projection,view),"Every direction open must retain normal rendering");

    // The reference ray crosses the plane z = -3 - 0.5*x. Only its finite
    // rectangle can block a point. Exercise an off-centre aperture at several
    // depths, including foreground points inside the wall's depth range.
    const std::array<glm::vec3,4> sloped{{{-5,-5,-.5f},{1,-5,-3.5f},{1,5,-3.5f},{-5,5,-.5f}}};
    OcclusionTiles oblique(projection,800,800,12);
    oblique.add(sloped.data(),4,true,view);
    const auto clipped=oblique.result(projection,view);
    require(clipped && clipped->cropped,"An off-centre wall must produce a partial view");
    for (float depth : {.2f, 1.f, 2.f, 3.f, 5.f, 30.f, 300.f}) {
        for (int y=-9; y<=9; ++y) for (int x=-9; x<=9; ++x) {
            const glm::vec3 point{depth*x/10.f, depth*y/10.f, -depth};
            const float hit=3.f/(depth-.5f*point.x);
            const bool visible=hit>=1 || hit*point.x>1 || hit*point.x< -5 || std::abs(hit*point.y)>5;
            if (visible) require(!rejected(*clipped,point),"The off-centre query discarded a visible point");
        }
    }
}
}
int main() {
    try { run(); } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
