#include "building_visibility.hpp"
#include "building_geometry.hpp"
#include "scenery_occlusion.hpp"
#include "scenery_panels.hpp"
#include "terrain_horizon.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>

namespace {
using namespace viewer;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Model field() {
    Model model;
    auto& mesh=model.primitives.emplace_back();
    model.draws.push_back({0,glm::mat4(1),"terrain"});
    constexpr unsigned size=17;
    for (unsigned z=0; z<size; ++z) for (unsigned x=0; x<size; ++x)
        mesh.vertices.push_back({{float(x)*10-80,-3,float(z)*10-80}});
    for (int half=0; half<2; ++half) for (unsigned z=0; z+1<size; ++z) for (unsigned x=0; x+1<size; ++x) {
        const auto i=z*size+x;
        if (!half) mesh.indices.insert(mesh.indices.end(),{i,i+size,i+size+1});
        else mesh.indices.insert(mesh.indices.end(),{i,i+size+1,i+1});
    }
    model.materials.emplace_back().doubleSided=true;
    return model;
}
void wall(Model& model, float left, float right, float bottom=-3, float top=6) {
    auto& mesh=model.primitives.emplace_back();
    mesh.material=0;
    for (const auto p:{glm::vec3(left,bottom,-10),glm::vec3(right,bottom,-10),
                       glm::vec3(right,top,-10),glm::vec3(left,top,-10)}) mesh.vertices.push_back({p});
    mesh.indices={0,1,2,2,3,0};
    model.draws.push_back({model.primitives.size()-1,glm::mat4(1),"building_house_detailed_walls",100});
}
const glm::mat4 projection=glm::perspective(glm::radians(60.f),16.f/9,.1f,2000.f);
const VisibilityBounds center{{-1,-1,-301},{1,1,-300}};
const VisibilityBounds behind{{-126,-1,-301},{-124,1,-300}};

void rectangles() {
    auto model=field();
    wall(model,-4,4);
    auto& mesh=model.primitives.back();
    auto transform=glm::translate(glm::mat4(1),{3,5,0});
    const auto faces=sceneryWalls(mesh,transform);
    require(faces.size()==1 && faces[0].a.x==-1 && faces[0].top==11,"Lost a transformed wall");
    mesh.indices={0,1,2,0,1,3};
    require(sceneryWalls(mesh,transform).empty(),"Two triangles sharing a side cannot close the opposite half");
    std::vector<SceneryWall> panels={{{0,0},{1,1},2,3},{{0,0},{1,1},1,2},{{1,1},{2,2},1,3},
                                      {{2,2},{3,2},1,3},{{3,2},{4,2},1,2}};
    mergeSceneryWalls(panels);
    require(panels.size()==3 && std::any_of(panels.begin(),panels.end(),[](auto p) {
        return p.a==glm::vec2(0) && p.b==glm::vec2(2) && p.bottom==1 && p.top==3;
    }),"Only entire shared coplanar sides can merge");
}

void tileSpans() {
    SceneryCoverage mask;
    constexpr int width = SceneryCoverage::columns, height = SceneryCoverage::rows;
    std::array<unsigned char, width * height> reference{};
    mask.clear();
    const auto span = [&](int y, int left, int right) {
        mask.cover(y, left, right);
        std::fill(reference.begin() + y * width + left, reference.begin() + y * width + right, 1);
    };
    for (int y = 0; y < height; ++y) {
        span(y, 0, 64);
        span(y, 63, 193);
        span(y, 195, width);
        if (y != 67) span(y, 192, 196);
    }
    require(mask.finish() == width * height - 2, "Overlapping spans filled an opening or lost a tile");
    for (const int left : {0, 7, 63, 64, 128, 191, 192, 193, 194, 195, 239})
        for (const int right : {8, 64, 65, 128, 192, 193, 194, 195, width}) {
            if (left >= right) continue;
            for (const int bottom : {0, 66, 67, 68})
                for (const int top : {67, 68, 69, height}) {
                    if (bottom >= top) continue;
                    bool solid = true;
                    for (int y = bottom; y < top; ++y)
                        for (int x = left; x < right; ++x) solid = solid && reference[y * width + x];
                    require(mask.contains(left, bottom, right, top) == solid, "Incorrect coverage at a span boundary");
                }
        }
    mask.clear();
    span(height - 1, width - 1, width);
    require(mask.finish() == 1 && mask.contains(width-1, height-1, width, height) &&
            !mask.contains(0, 0, 1, 1), "Coverage survived a new capture");
}

void visibility() {
    auto model=field();
    // Deliberately cover all four screen boundaries and leave an open slot.
    wall(model,-70,-1,-30,30);
    wall(model,1,70,-30,30);
    const ModelVisibility visibility(model);
    const TerrainHorizon terrain(model);
    SceneryOcclusion scalar(model,true), automatic(model);
    compactBuildingGeometry(model);
    require(!scalar.avx2(),"Forced scalar path ignored");
    for (auto* mask:{&scalar,&automatic}) {
        require(mask->prepare(visibility,terrain,{},glm::mat4(1),projection,250,960,540,SceneryStage::Merged),
                "No coverage from opaque walls");
        require(!mask->hides(center) && mask->hides(behind),"Lost a window or failed to hide a covered batch");
        require(!mask->hides({{-2,-1,-301},{-1,1,1}}),"Near-plane crossing must remain visible");
        require(!mask->hides({{-120,-1,-301},{-30,1,-300}}),"A partial overlap must survive");
        require(mask->reusable({.25f,0,0},projection) && !mask->reusable({.251f,0,0},projection) &&
                !mask->reusable({},glm::mat4(1)),"Reuse escaped the camera box or changed projection");
    }
    for (int y=-190; y<190; y+=7) for (int x=-340; x<340; x+=3) {
        const VisibilityBounds box{{x-.5f,y-.5f,-310},{x+.5f,y+.5f,-300}};
        require(scalar.hides(box)==automatic.hides(box),"SIMD and scalar projections disagree");
    }
    require(!automatic.prepare(visibility,terrain,{},glm::mat4(1),projection,250,960,540,SceneryStage::Off)
            && !automatic.hides(behind),"Disabled mode kept a stale mask");
}

void surfaces() {
    auto model=field();
    auto& mesh=model.primitives.emplace_back();
    mesh.material=0;
    mesh.vertices={{{-6,-3,-12}},{{6,-3,-12}},{{0,6,-18}}};
    mesh.indices={0,1,2};
    model.draws.push_back({1,glm::mat4(1),"building_house_roof"});
    const ModelVisibility visibility(model);
    const TerrainHorizon terrain(model);
    SceneryOcclusion mask(model);
    require(!mask.prepare(visibility,terrain,{},glm::mat4(1),projection,250,960,540,SceneryStage::Merged),
            "Wall pass included a roof");
    require(mask.prepare(visibility,terrain,{},glm::mat4(1),projection,250,960,540,SceneryStage::Surfaces)
            && mask.stats.roofs==1 && mask.stats.terrain>0 && mask.hides(center),
            "Missing sloped roof or opaque foreground terrain");
    require(!mask.prepare(visibility,terrain,{500,0,0},glm::mat4(1),projection,250,960,540,SceneryStage::Adaptive)
            && mask.stats.bypass && !mask.hides(center),"Open country must discard previous neighborhood coverage");
}

void excluded() {
    for (int test=0; test<5; ++test) {
        auto model=field();
        wall(model,-5,5);
        if (test==0) model.materials.front().alphaMode="MASK";
        if (test==1) model.draws.back().horizontalMotionRadius=1;
        if (test==2) model.draws.back().detailDistance=11;
        if (test==3) model.draws.back().lowDetail=true;
        if (test==4) model.materials.front().doubleSided=false;
        SceneryOcclusion mask(model);
        require(!mask.prepare(ModelVisibility(model),TerrainHorizon(model),{},glm::mat4(1),projection,
                              250,960,540,SceneryStage::Walls),"Unstable occluder passed eligibility");
    }
}

void prune() {
    auto model=field();
    wall(model,-7,7);
    for (int i=0; i<128; ++i) {
        auto draw=model.draws.back();
        draw.transform=glm::translate(glm::mat4(1),{0,0,-300.f-i});
        draw.name="additional_source";
        draw.detailDistance=0;
        model.draws.push_back(draw);
    }
    model.draws.back().horizontalMotionRadius=1;
    const ModelVisibility visibility(model);
    const TerrainHorizon terrain(model);
    SceneryOcclusion mask(model);
    require(mask.prepare(visibility,terrain,{},glm::mat4(1),projection,250,960,540,SceneryStage::Bvh),
            "Missing BVH fixture coverage");
    const BuildingVisibility buildings(model,visibility,buildFixedExteriorBatches(model),buildWallBatches(model,visibility));
    BuildingVisibilityView view;
    view.projection=view.projectionView=projection;
    view.cacheDistance=250;
    view.scenery=&mask;
    BuildingVisibilityState state;
    std::vector<std::size_t> visible;
    buildings.query(view,visible,state);
    require(mask.stats.nodes>0 && visible.size()<100,"Hidden BVH subtree was traversed");
    require(std::find(visible.begin(),visible.end(),model.draws.size()-1)!=visible.end() &&
            std::find(visible.begin(),visible.end(),1)!=visible.end(),"Pruned a moving or live source");
}
} // namespace

int main() {
    try { rectangles(); tileSpans(); visibility(); surfaces(); excluded(); prune(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    std::cout << "Scenery occlusion tests passed\n";
}
