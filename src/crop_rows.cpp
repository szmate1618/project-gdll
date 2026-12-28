#include "crop_layer.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
float cropHeight(Crop crop) {
    switch (crop) {
    case Crop::Maize: return 2.30f;
    case Crop::Sunflower: return 1.86f;
    case Crop::Wheat: return .92f;
    case Crop::Reedbed: return 2.12f;
    case Crop::Hedge: return 1.72f;
    default: throw std::invalid_argument("Unknown crop");
    }
}

float cropCanopy(Crop crop) {
    if (crop == Crop::Reedbed) return cropHeight(crop)*.6f;
    return cropHeight(crop)*(crop==Crop::Wheat ? .68f : .84f);
}

bool cropDetail(glm::ivec2 grid, glm::vec2 eye) {
    const auto offset = (glm::vec2(grid)+.5f)*float(cropCellMeters)-eye;
    return glm::dot(offset,offset) <= cropRowRadius*cropRowRadius;
}

bool cropRowsInRange(Crop crop, glm::ivec2 grid, glm::vec2 eye) {
    if (crop!=Crop::Wheat) return hasCropRows(crop) && cropDetail(grid,eye);
    // Wheat retains the solid canopy. A strip can taper out anywhere in
    // the cell, so include even a corner that reaches the outermost rows.
    const glm::vec2 lo = glm::vec2(grid)*float(cropCellMeters);
    const auto offset = eye-glm::clamp(eye,lo,lo+float(cropCellMeters));
    constexpr float radius = wheatRowRadius+wheatRowPadding;
    return glm::dot(offset,offset) <= radius*radius;
}

namespace {
constexpr double tallRowSpacing = .80;

float randomUnit(int row) {
    std::uint32_t x = static_cast<std::uint32_t>(row) * 0x9e3779b9u;
    x = (x^(x>>16))*0x7feb352du;
    return float((x^(x>>15)) & 65535u) / 65536.f;
}

glm::vec4 endpoint(glm::dvec2 p, float u, const ForestGround& ground) {
    const auto y = ground(p);
    if (!y) throw std::runtime_error("Crop strip has no terrain support");
    return {float(p.x), *y-.07f, float(-p.y), u};
}

// An opaque strip seals the cut between the local rows and the next column.
// The same grid test on both sides of a block keeps internal walls hidden.
void backing(const CropCell& cell, Crop crop, const ForestGround& ground, CropPlanting& planting) {
    const auto& ring = cell.footprint.exterior;
    const auto lo = glm::dvec2(cell.grid)*cropCellMeters;
    for (std::size_t i=1;i<ring.size();++i) {
        const auto a=ring[i-1], b=ring[i];
        glm::ivec2 neighbour = cell.grid;
        for (int d=0; d<2; ++d) {
            if (a[d]!=b[d]) continue;
            if (a[d]==lo[d]) --neighbour[d];
            if (a[d]==lo[d]+cropCellMeters) ++neighbour[d];
        }
        if (neighbour==cell.grid) continue;
        const auto start = endpoint(a,0,ground);
        const auto end = endpoint(b,float(glm::length(b-a)/(crop==Crop::Reedbed ? 5.9 : 4.)),ground);
        // Same texture as rows. Fill the gaps below the roof, leaving
        // a cutout fringe above it to break the straight silhouette.
        const float mask = crop==Crop::Reedbed ? 0.f : -1.f;
        planting.edges.push_back({{start,end,{(start.y+end.y)*.5f,cropHeight(crop)+.07f,mask,0}},neighbour});
    }
}
void plantStrips(CropPlanting& planting, const CropCell& cell, Crop crop, glm::dvec2 axis,
                 double spacing, const ForestGround& ground) {
    const float h = cropHeight(crop);
    const bool reeds = crop == Crop::Reedbed;
    const glm::dvec2 across(-axis.y,axis.x);
    const auto center = (glm::dvec2(cell.grid)+.5)*cropCellMeters;
    const double offset = glm::dot(center,across);
    const int first = int(std::floor((offset-6)/spacing)), last = int(std::ceil((offset+6)/spacing));
    std::vector<double> cuts;
    for (int row=first;row<=last;++row) {
        const float variant = randomUnit(row);
        const double line = (row+.5+(reeds ? .76 : .24)*(variant-.5))*spacing;
        cuts.clear();
        // Half-open scanline crossings pair up across holes and concave edges.
        const auto intersect = [&](const auto& ring) {
            for (std::size_t i=1;i<ring.size();++i) {
                const auto a=ring[i-1], b=ring[i];
                const double da=glm::dot(a,across), db=glm::dot(b,across);
                if ((da>line)==(db>line)) continue;
                cuts.push_back(glm::dot(glm::mix(a,b,(line-da)/(db-da)),axis));
            }
        };
        intersect(cell.footprint.exterior);
        for (const auto& hole : cell.footprint.holes) intersect(hole);
        std::sort(cuts.begin(), cuts.end());
        const float scale = (variant<.5f ? -1.f : 1.f) / (crop==Crop::Wheat ? 2.9f : reeds ? 5.9f : 4.2f);
        const auto position = [&](double u) { return axis*u + across*line; };
        for (std::size_t i=1;i<cuts.size();i+=2) {
            const double start=cuts[i-1], end=cuts[i];
            const int count=std::max(1,int(std::ceil((end-start)/4.2)));
            for (int j=0;j<count;++j) {
                const double u=glm::mix(start,end,double(j)/count), v=glm::mix(start,end,double(j+1)/count);
                if (v-u<.025) continue;
                const auto mid=position((u+v)*.5);
                // Keep the bases and UV phase fixed as the camera moves. One
                // strip covers many plants, with a gentle kink in the middle.
                // Keep roots on the clipped line at field edges and holes.
                const float bow = (randomUnit(row+37)-.5f)*(reeds ? 1.f : .4f);
                const float bend = cell.full && forestContains(cell.footprint,mid+across*double(bow)) ? bow : 0.f;
                const auto middle = endpoint(mid+across*double(bend),0,ground);
                const auto a = endpoint(position(u),float(u)*scale+variant,ground);
                const auto b = endpoint(position(v),float(v)*scale+variant,ground);
                const float height = h*(reeds ? .84f+.29f*variant : .93f+.13f*variant);
                planting.plants.push_back({{a,b,{middle.y,height+.07f,
                                               .76f+.24f*randomUnit(row+7),bend}},row,line});
            }
        }
    }
}
} // namespace

CropPlanting plantCropRows(const CropCell& cell, Crop crop, glm::dvec2 axis, const ForestGround& ground) {
    CropPlanting planting;
    planting.crop = crop;
    if (!hasCropRows(crop)) return planting;
    if (crop==Crop::Reedbed) {
        // Two irregular families break the sight lines down planted aisles.
        // Both directions use field coordinates so strips meet at cell seams.
        const glm::dvec2 other(-axis.y, axis.x);
        plantStrips(planting,cell,crop,axis,1.08,ground);
        plantStrips(planting,cell,crop,.6*axis+.8*other,2.4,ground);
    } else {
        plantStrips(planting,cell,crop,axis,crop==Crop::Wheat ? wheatRowSpacing : tallRowSpacing,ground);
    }
    return planting;
}

CropPlanting plantCropCell(const CropCell& cell, const CropBlock& block, const ForestGround& ground) {
    auto planting = plantCropRows(cell,block.crop,block.axis,ground);
    if (hasCropRows(block.crop) && block.crop!=Crop::Wheat) backing(cell,block.crop,ground,planting);
    return planting;
}

void appendCropRows(const CropPlanting& planting, const CropBlock& block, glm::vec2 eye,
                    bool interior, std::vector<CropStrip>& strips) {
    for (const auto& edge : planting.edges)
        if (!cropDetail(edge.neighbour,eye)) strips.push_back(edge.strip);
    const double offset = glm::dot(glm::dvec2(eye),glm::dvec2(-block.axis.y,block.axis.x));
    const int split = int(std::round(offset/tallRowSpacing));
    for (const auto& plant : planting.plants) {
        if (block.crop==Crop::Reedbed || block.crop==Crop::Wheat) {
            const auto& s = plant.strip;
            const glm::vec2 a(s.from.x,-s.from.z), b(s.to.x,-s.to.z);
            const auto d = b-a;
            const auto closest = a+d*glm::clamp(glm::dot(eye-a,d)/glm::dot(d,d),0.f,1.f);
            const float distance = glm::length(eye-closest);
            if (block.crop==Crop::Wheat) {
                // Every segment of one row gets the same reach. Only cull
                // once the continuous fade has finished at both ends.
                const float end = plant.row%2 ? 7.f : plant.row%4 ? 11.f :
                                  plant.row%8 ? 15.f : wheatRowRadius;
                if (distance <= end+wheatRowPadding) {
                    strips.push_back(s);
                    strips.back().fadeEnd = end;
                }
                continue;
            }
            // Thin both reed directions, keeping all plumes at the camera.
            if ((interior && distance>3.7f) || (distance>4 && plant.row%2) || (distance>7 && plant.row%4))
                continue;
        } else if (interior) {
            // Three rows either side leave the aisle open at eye height.
            if (plant.row < split-3 || plant.row >= split+3) continue;
        } else {
            const double distance = std::abs(plant.offset-offset);
            if ((distance>3.5 && plant.row%2) || (distance>7 && plant.row%4)) continue;
        }
        strips.push_back(plant.strip);
    }
}
} // namespace viewer
