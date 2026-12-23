#include "crop_cover.hpp"
#include "crop_layer.hpp"
#include "forest_shrub.hpp"
#include "prepared_vegetation.hpp"
#include "shrub_cover.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <mutex>
#include <unordered_map>

namespace viewer {
namespace {
// Keep just the source cutout at the same resolution as the first crop mip.
// Rendering can use compressed textures, wind, row thinning and distant walls.
struct Mask {
    int width = 0, height = 0;
    std::vector<std::uint8_t> alpha;

    void load(const std::filesystem::path& path) {
        const auto image = loadVegetationTexture(path,VegetationTexture::CropSide);
        width = image.width;
        height = image.height;
        alpha.reserve(image.rgba.size()/4);
        for (std::size_t i=3; i<image.rgba.size(); i+=4) alpha.push_back(image.rgba[i]);
    }

    bool opaque(float u, float v) const {
        const int x = std::min(int((u-std::floor(u))*width),width-1);
        const int y = std::min(int(v*height),height-1);
        return alpha[y*width+x] >= 90; // 0.35 alpha cutoff
    }
};

// One upright panel per half of a bowed strip. W is the continuous row U.
struct Panel {
    glm::vec4 a,b;
    float height;

    bool blocks(glm::vec3 origin, glm::vec3 delta, const Mask& mask) const {
        const auto edge = b-a;
        const double determinant = double(delta.x)*edge.z-double(delta.z)*edge.x;
        if (determinant==0) return false;
        const auto offset = glm::vec3(a)-origin;
        const double time = (double(offset.x)*edge.z-double(offset.z)*edge.x)/determinant;
        if (time<0 || time>1) return false;
        const double along = (double(offset.x)*delta.z-double(offset.z)*delta.x)/determinant;
        if (along<0 || along>1) return false;
        const double high = (time*delta.y-offset.y-along*edge.y)/height;
        return high>=0 && high<=1 && mask.opaque(a.w+float(along)*edge.w,float(1-high));
    }
};

// Restrict a sight segment to the part inside a set of half-spaces.
struct Interval {
    float first = 0, last = 1;
    bool clip(float distance, float slope) {
        if (slope==0) return distance>=0;
        if (slope>0) first = std::max(first,-distance/slope);
        else last = std::min(last,-distance/slope);
        return first<=last;
    }

    bool crosses(const VisibilityBounds& box, glm::vec3 origin, glm::vec3 delta) {
        for (int axis : {0,2})
            if (!clip(origin[axis]-box.minimum[axis],delta[axis]) ||
                !clip(box.maximum[axis]-origin[axis],-delta[axis])) return false;
        return true;
    }
};

// Low wheat and hedges keep a solid base even at close range. Clip the
// segment against each terrain-following triangular prism of the canopy.
// This handles rays starting inside, vertical rays and holes in the field.
using Triangle = std::array<glm::vec3,3>;
bool crossesBase(const Triangle& top, float height, glm::vec3 origin, glm::vec3 delta) {
    Interval interval;
    const auto clip = [&](glm::vec3 normal, glm::vec3 point) {
        return interval.clip(glm::dot(normal,origin-point),glm::dot(normal,delta));
    };
    const glm::vec3 up(0,1,0);
    const auto normal = glm::cross(top[1]-top[0],top[2]-top[0]);
    if (normal.y<=0 || !clip(-normal,top[0]) || !clip(normal,top[0]-height*up)) return false;
    for (int i=0; i<3; ++i)
        if (!clip(glm::cross(up,top[(i+1)%3]-top[i]),top[i])) return false;
    return true;
}

struct CellCover {
    std::vector<Panel> panels;
    std::vector<Triangle> base;
    float highest = std::numeric_limits<float>::lowest();

    void add(glm::vec4 a, glm::vec4 b, float height) {
        panels.push_back({a,b,height});
        highest = std::max(highest,std::max(a.y,b.y)+height);
    }

    CellCover(const CropField& field, const CropCell& cell, const ForestGround& ground,
              const CropEdges& edges) {
        const auto crop = field.crop;
        for (const auto& row : plantCropRows(cell,crop,field.axis,ground).plants) {
            const auto& s = row.strip;
            const auto tangent = glm::normalize(glm::vec2(s.to.x-s.from.x,s.to.z-s.from.z));
            auto mid = .5f*(s.from+s.to);
            mid.x += tangent.y*s.shape.w;
            mid.z -= tangent.x*s.shape.w;
            mid.y = s.shape.x;
            add(s.from,mid,s.shape.y);
            add(mid,s.to,s.shape.y);
        }
        if (crop!=Crop::Wheat && crop!=Crop::Hedge) return;
        const auto [walls,roof] = forestVolume(cell.footprint,ground,cropCanopy(crop),4.f);
        for (std::size_t i=0; i<roof.indices.size(); i+=3) {
            auto& triangle = base.emplace_back();
            for (int j=0; j<3; ++j) {
                triangle[j] = roof.vertices[roof.indices[i+j]].position;
                highest = std::max(highest,triangle[j].y);
            }
        }
        if (crop!=Crop::Hedge) return;
        for (std::size_t i=0; i<walls.vertices.size(); i+=4) {
            const auto a = walls.vertices[i].position, b = walls.vertices[i+1].position;
            if (edges.count({b.x,b.z,a.x,a.z})) continue;
            add({a,hedgeU(a,b,a)},{b,hedgeU(a,b,b)},cropHeight(crop)+forestWallDepth);
        }
    }

    bool blocks(glm::vec3 origin, glm::vec3 delta, Interval interval, Crop crop, const Mask& mask) const {
        // A ray to the feet can still pass well above wheat in earlier cells.
        if (origin.y+delta.y*(delta.y<0 ? interval.last : interval.first)>highest) return false;
        for (const auto& triangle : base)
            if (crossesBase(triangle,cropCanopy(crop)+forestWallDepth,origin,delta)) return true;
        for (const auto& panel : panels)
            if (panel.blocks(origin,delta,mask)) return true;
        return false;
    }
};

std::unique_ptr<ShrubCover> scrubCover(const CropLayout& layout) {
    const auto& atlas = layout.masks[std::size_t(Crop::Scrub)];
    if (atlas.empty()) return {};
    TreeLayer trees;
    trees.assets.emplace_back().model = forestShrubModel(loadVegetationTexture(atlas));
    for (const auto& field : layout.fields) for (const auto& plant : field.shrubs) {
        auto& shrub = trees.instances.emplace_back();
        shrub.undergrowth = UndergrowthKind::leafy;
        const auto rotation = plant.rotation();
        shrub.transform = {{rotation[0]*plant.scale,0},{0,plant.height,0,0},
                           {rotation[2]*plant.scale,0},{plant.root,1}};
    }
    return std::make_unique<ShrubCover>(trees);
}

class MappedCover final : public CropCover {
    CropLayout layout_;
    std::unique_ptr<ShrubCover> scrub_;
    std::array<Mask,cropCount> masks_;
    std::vector<CropEdges> hedgeEdges_;
    struct Cell { std::size_t field, cell; };
    std::vector<Cell> cells_;
    VisibilityIndex index_;

    // Keep a bounded working set across observations instead of planting
    // millions of strips at startup or sampling terrain for every body ray.
    mutable std::mutex cacheMutex_;
    mutable std::unordered_map<std::size_t,CellCover> cache_;
    mutable std::deque<std::size_t> order_;

public:
    explicit MappedCover(CropLayout layout) : layout_(std::move(layout)), scrub_(scrubCover(layout_)) {
        for (std::size_t i=0; i<cropCount; ++i)
            if (i!=std::size_t(Crop::Scrub) && !layout_.masks[i].empty()) masks_[i].load(layout_.masks[i]);
        std::vector<VisibilityBounds> bounds;
        hedgeEdges_.resize(layout_.fields.size());
        for (std::size_t i=0; i<layout_.fields.size(); ++i) {
            const auto& field = layout_.fields[i];
            if (field.crop==Crop::Hedge) hedgeEdges_[i] = cropEdges(field);
            for (std::size_t j=0; j<field.cells.size(); ++j) {
                const auto& ring = field.cells[j].footprint.exterior;
                glm::dvec2 lo = ring.front(), hi = lo;
                for (auto p : ring) { lo = glm::min(lo,p); hi = glm::max(hi,p); }
                bounds.push_back({{lo.x,0,-hi.y},{hi.x,0,-lo.y}});
                cells_.push_back({i,j});
            }
        }
        index_ = VisibilityIndex(bounds);
    }

    bool blocksSight(glm::vec3 origin, glm::vec3 target) const override {
        if (scrub_ && scrub_->blocksSight(origin,target)) return true;
        auto delta = target-origin;
        const float length = glm::length(delta);
        if (!std::isfinite(length) || length<=.002f) return false;
        const auto inset = delta*(.001f/length);
        origin += inset;
        target -= inset;
        delta = target-origin;
        std::vector<std::size_t> candidates;
        auto lo = glm::min(origin,target), hi = glm::max(origin,target);
        lo.y = hi.y = 0;
        index_.query({lo,hi},candidates);
        if (candidates.empty()) return false;
        std::lock_guard lock(cacheMutex_);
        for (auto id : candidates) {
            Interval interval;
            if (!interval.crosses(index_.bounds(id),origin,delta)) continue;
            const auto [i,j] = cells_[id];
            const auto& field = layout_.fields[i];
            const auto [it,inserted] = cache_.try_emplace(id,field,field.cells[j],layout_.ground,hedgeEdges_[i]);
            if (inserted) {
                order_.push_back(id);
                if (order_.size()>1024) {
                    cache_.erase(order_.front());
                    order_.pop_front();
                }
            }
            if (it->second.blocks(origin,delta,interval,field.crop,masks_[std::size_t(field.crop)])) return true;
        }
        return false;
    }
};
} // namespace

std::unique_ptr<CropCover> makeCropCover(CropLayout layout) {
    return std::make_unique<MappedCover>(std::move(layout));
}
} // namespace viewer
