#include "crop_layer.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<CropStrip> rows(const CropCell& cell, glm::vec2 eye, Crop crop = Crop::Maize) {
    CropBlock block;
    block.crop = crop;
    std::vector<CropStrip> strips;
    auto planting = plantCropCell(cell,block,[](glm::dvec2 p){return float(p.x*.25+p.y*.125);});
    appendCropRows(planting,block,eye,false,strips);
    return strips;
}

void clippedRows() {
    CropCell field;
    field.grid = {0,0};
    field.footprint = {{{0,0},{8,0},{8,8},{0,8},{0,0}},
                       {{{2,2},{2,6},{6,6},{6,2},{2,2}}}};
    auto strips = rows(field,{4,4});
    bool split = false, longStrip = false;
    for (const auto& s : strips) {
        require(s.shape.z>0,"Interior cell has a backing wall");
        require(s.from.z<=0 && s.from.z>=-8,"North must map to negative Z");
        for (auto v : {s.from,s.to})
            require(std::abs(v.y+.07f-(v.x*.25f-v.z*.125f))<.001f,"Roots miss the slope");
        const auto length = s.to.x-s.from.x;
        longStrip |= length>=3;
        require(length>0 && length<=4.21f,"Broken strip length");
        if (s.from.z < -2 && s.from.z > -6) {
            require(s.to.x<=2 || s.from.x>=6,"Row bridges an excluded hole");
            split = true;
        }
    }
    require(split && longStrip,"Expected split and uninterrupted rows");
}

void interiorRows() {
    CropCell field;
    field.grid = {0,0};
    field.full = true;
    field.footprint.exterior = {{0,0},{8,0},{8,8},{0,8},{0,0}};
    for (auto crop : {Crop::Maize,Crop::Sunflower,Crop::Wheat}) {
        CropBlock block;
        block.crop = crop;
        const auto planting = plantCropCell(field,block,[](glm::dvec2 p){return float(p.y*.2);});
        std::vector<CropStrip> interior, edge, moved;
        appendCropRows(planting,block,{4,4},true,interior);
        appendCropRows(planting,block,{4,4},false,edge);
        appendCropRows(planting,block,{4,5},true,moved);
        if (crop==Crop::Wheat) {
            require(interior.size()==edge.size(),"Tall crop limit removed wheat seed heads");
            continue;
        }
        require(interior.size()<edge.size(),"Field edges should keep their extra cover");
        int north=0, south=0, unchanged=0;
        for (const auto& s : interior) {
            if (s.from.x!=0) continue;
            if (s.from.z < -4) ++north;
            else ++south;
            for (const auto& other : moved)
                if (s.from==other.from && s.to==other.to && s.shape==other.shape) ++unchanged;
        }
        require(north==3 && south==3,"Expected three rows each side of the aisle");
        require(unchanged==5,"Moving one row should retain the other planted strips");
    }
}

void reedClumps() {
    CropCell cell;
    cell.grid = {0,0};
    cell.footprint = {{{0,0},{8,0},{8,8},{0,8},{0,0}},
                      {{{2,2},{2,6},{6,6},{6,2},{2,2}}}};
    const auto strips = rows(cell,{4,4},Crop::Reedbed);
    bool diagonal = false, horizontal = false;
    for (const auto& s : strips) {
        require(s.shape.z>0,"Unexpected reed backing inside the opening");
        diagonal |= std::abs(s.from.z-s.to.z)>.1f;
        horizontal |= s.from.z==s.to.z;
        const auto mid = .5f*(s.from+s.to);
        require(forestContains(cell.footprint,{mid.x,-mid.z}),"Reeds bridge the pond");
    }
    require(diagonal && horizontal,"Reeds need crossing directions");
    require(rows(cell,{4,4},Crop::Hedge).empty(),"Hedge opened into rows");
    require(rows(cell,{4,4},Crop::Scrub).empty(),"Scrub opened into rows");
    require(cropCanopy(Crop::Hedge)<cropHeight(Crop::Hedge),"Hedge lost its leafy fringe");
}

void wheatTransition() {
    CropCell field;
    field.grid = {0,0};
    field.full = true;
    field.footprint.exterior = {{0,0},{8,0},{8,8},{0,8},{0,0}};
    const glm::vec2 eye{-16,4};
    require(cropRowsInRange(Crop::Wheat,field.grid,eye),"Wheat lost its outer strips");
    for (auto crop : {Crop::Maize,Crop::Sunflower,Crop::Reedbed,Crop::Hedge,Crop::Scrub})
        require(!cropRowsInRange(crop,field.grid,eye),"Wheat enlarged another crop's opening");
    const auto near = rows(field,{4,4},Crop::Wheat);
    const auto mid = rows(field,{-9,4},Crop::Wheat);
    const auto far = rows(field,eye,Crop::Wheat);
    require(near.size()>mid.size() && mid.size()>far.size() && !far.empty(),
            "Wheat rows should thin even when looking along the planting direction");
    for (const auto& s : far) {
        require(s.fadeEnd>16 && s.shape.z>0,"Outer wheat needs tapering ears without a wall");
        require(std::any_of(near.begin(),near.end(),[&](const auto& other) {
            return s.from==other.from && s.to==other.to && s.shape==other.shape && s.fadeEnd==other.fadeEnd;
        }),"Moving changed a retained row's height, phase or reach");
    }
    // The corner still intersects the fade even though the centre is out of range.
    require(cropRowsInRange(Crop::Wheat,field.grid,{-15,-15}) &&
            !cropRowsInRange(Crop::Wheat,field.grid,{-17,-17}),"Wrong diagonal reach");
    require(rows(field,{-23,4},Crop::Wheat).empty(),"Wholly faded wheat still submitted");
    for (const auto& s : rows(field,{4,4}))
        require(s.fadeEnd==0,"Tall crops must retain their full height");
}

void detailBoundary() {
    CropCell left;
    left.grid = {-1,0};
    left.full = true;
    left.footprint.exterior = {{-8,0},{0,0},{0,8},{-8,8},{-8,0}};
    CropCell right;
    right.grid = {0,0};
    right.full = true;
    right.footprint.exterior = {{0,0},{8,0},{8,8},{0,8},{0,0}};
    const glm::vec2 eye{0,4};
    const auto a = rows(left,eye), b = rows(right,eye);
    int joined = 0;
    for (const auto& s : a) if (s.shape.z>0 && s.to.x==0) {
        bool match = false;
        for (const auto& next : b) if (s.to == next.from && s.shape.y == next.shape.y) match = true;
        require(match,"Discontinuous UV, row height or thinning at cell boundary");
        ++joined;
    }
    require(joined>3,"Expected multiple joined rows");
    const glm::vec2 outside{-10,4};
    require(cropDetail(left.grid,outside) && !cropDetail(right.grid,outside),"Wrong local opening");
    int sealed = 0;
    for (const auto& s : rows(left,outside))
        sealed += s.shape.z<0 && s.from.x==0 && s.to.x==0;
    require(sealed==1,"Expected one backing where detailed rows meet the next column");
    for (const auto& s : rows(left,outside,Crop::Wheat))
        require(s.shape.z>0,"Short wheat already has an opaque base");
}
} // namespace

int main() try {
    clippedRows();
    interiorRows();
    reedClumps();
    wheatTransition();
    detailBoundary();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
