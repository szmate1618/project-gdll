#include "crop_cover.hpp"
#include "crop_layer.hpp"
#include "collision_world.hpp"
#include "undergrowth.hpp"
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

// Restrict a swept segment to the part inside a set of half-spaces.
struct Interval {
    float first = 0, last = 1;
    float span() const { return last-first; }
    bool clip(float distance, float slope) {
        if (slope==0) return distance>=0;
        if (slope>0) first = std::max(first,-distance/slope);
        else last = std::min(last,-distance/slope);
        return first<=last;
    }

    bool between(float value, float slope, float low, float high) {
        return clip(value-low,slope) && clip(high-value,-slope);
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
bool crossesBase(const Triangle& top, float height, glm::vec3 origin, glm::vec3 delta,
                 Interval& interval, float radius = 0, float playerHeight = 0) {
    const glm::vec3 up(0,1,0);
    const auto normal = glm::cross(top[1]-top[0],top[2]-top[0]);
    if (normal.y<=0 || !interval.between(glm::dot(normal,origin-top[0]),glm::dot(normal,delta),
                                         -(height+playerHeight)*normal.y,0)) return false;
    for (int i=0; i<3; ++i) {
        const auto side = glm::cross(up,top[(i+1)%3]-top[i]);
        const float margin = radius>0 ? radius*glm::length(side) : 0;
        if (!interval.clip(glm::dot(side,origin-top[i])+margin,glm::dot(side,delta))) return false;
    }
    return true;
}

// Sweep the player against a strip in along-row, across-row and vertical
// coordinates. The base follows the slope between the two planted endpoints.
bool brushes(const Panel& panel, glm::vec3 feet, glm::vec3 delta, float radius,
             float height, Interval& interval) {
    const auto edge = glm::vec3(panel.b-panel.a);
    const float length = glm::length(glm::vec2(edge.x,edge.z));
    if (length==0) return false;
    const glm::vec3 along = glm::vec3(edge.x,0,edge.z)/length;
    const glm::vec3 across(-along.z,0,along.x);
    const auto offset = feet-glm::vec3(panel.a);
    const float start = glm::dot(offset,along), step = glm::dot(delta,along);
    return interval.between(glm::dot(offset,across),glm::dot(delta,across),-radius,radius)
        && interval.between(start,step,-radius,length+radius)
        && interval.between(offset.y-start*edge.y/length,delta.y-step*edge.y/length,-height,panel.height);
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
        for (const auto& triangle : base) {
            Interval hit;
            if (crossesBase(triangle,cropCanopy(crop)+forestWallDepth,origin,delta,hit)) return true;
        }
        for (const auto& panel : panels)
            if (panel.blocks(origin,delta,mask)) return true;
        return false;
    }

    void brush(glm::vec3 feet, glm::vec3 delta, float radius, float height, Crop crop,
               Interval& longest) const {
        if (feet.y+std::min(delta.y,0.f)>highest) return;
        for (const auto& triangle : base) {
            Interval hit;
            if (crossesBase(triangle,cropCanopy(crop)+forestWallDepth,feet,delta,hit,radius,height)
                && hit.span()>longest.span()) longest = hit;
        }
        for (const auto& panel : panels) {
            Interval hit;
            if (brushes(panel,feet,delta,radius,height,hit) && hit.span()>longest.span()) longest = hit;
        }
    }
};

TreeLayer scrubTrees(const CropLayout& layout, bool sight) {
    TreeLayer trees;
    const auto& atlas = layout.masks[std::size_t(Crop::Scrub)];
    if (std::none_of(layout.fields.begin(),layout.fields.end(),
                     [](const auto& field) { return !field.shrubs.empty(); })) return trees;
    auto& model = trees.assets.emplace_back().model;
    if (sight) model = forestShrubModel(loadVegetationTexture(atlas));
    else {
        model.boundsMin = forestShrubMin;
        model.boundsMax = forestShrubMax;
    }
    for (const auto& field : layout.fields) for (const auto& plant : field.shrubs) {
        auto& shrub = trees.instances.emplace_back();
        shrub.undergrowth = UndergrowthKind::leafy;
        const auto rotation = plant.rotation();
        shrub.transform = {{rotation[0]*plant.scale,0},{0,plant.height,0,0},
                           {rotation[2]*plant.scale,0},{plant.root,1}};
    }
    return trees;
}

using Masks = std::array<Mask,cropCount>;
class MappedPlants final : public CropContacts {
    CropLayout layout_;
    UndergrowthIndex scrub_;
    std::vector<CropEdges> hedgeEdges_;
    struct Cell { std::size_t field, cell; };
    std::vector<Cell> cells_;
    VisibilityIndex index_;

    // Keep a bounded working set across observations instead of planting
    // millions of strips at startup or sampling terrain for every body ray.
    mutable std::mutex cacheMutex_;
    mutable std::unordered_map<std::size_t,CellCover> cache_;
    mutable std::deque<std::size_t> order_;

    const CellCover& cover(std::size_t id) const {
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
        return it->second;
    }

public:
    MappedPlants(CropLayout layout, const TreeLayer& scrub) : layout_(std::move(layout)), scrub_(scrub) {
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

    std::size_t size() const override { return cells_.size()+scrub_.size(); }

    UndergrowthContact contact(const UndergrowthMotion& before, const UndergrowthMotion& after,
                               std::vector<std::size_t>& scratch) const override {
        auto result = scrub_.contact(before,after,scratch);
        const float radius = std::max(before.radius,after.radius);
        const float height = std::max(before.height,after.height);
        auto lo = glm::min(before.feet,after.feet)-radius, hi = glm::max(before.feet,after.feet)+radius;
        lo.y = hi.y = 0;
        UndergrowthContact rows;
        rows.stats = index_.query({lo,hi},scratch);
        const auto delta = after.feet-before.feet;
        Interval longest{1,0};
        if (!scratch.empty()) {
            std::lock_guard lock(cacheMutex_);
            for (auto id : scratch) {
                const auto crop = layout_.fields[cells_[id].field].crop;
                cover(id).brush(before.feet,delta,radius,height,crop,longest);
            }
        }
        if (longest.span()>=0) {
            rows.touched = true;
            rows.distance = glm::length(glm::vec2(delta.x,delta.z))*longest.span();
            rows.position = before.feet+delta*((longest.first+longest.last)*.5f)
                          + glm::vec3(0,std::min(height*.5f,.8f),0);
        }
        result.include(rows);
        return result;
    }

    bool blocksSight(glm::vec3 origin, glm::vec3 target, const Masks& masks) const {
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
            const auto crop = layout_.fields[cells_[id].field].crop;
            if (cover(id).blocks(origin,delta,interval,crop,masks[std::size_t(crop)])) return true;
        }
        return false;
    }
};

class MappedCover final : public CropCover {
    std::shared_ptr<const MappedPlants> plants_;
    std::unique_ptr<ShrubCover> scrub_;
    Masks masks_;
public:
    explicit MappedCover(CropLayout layout) {
        const auto trees = scrubTrees(layout,true);
        if (!trees.instances.empty()) scrub_ = std::make_unique<ShrubCover>(trees);
        for (std::size_t i=0; i<cropCount; ++i)
            if (i!=std::size_t(Crop::Scrub) && !layout.masks[i].empty()) masks_[i].load(layout.masks[i]);
        plants_ = std::make_shared<MappedPlants>(std::move(layout),trees);
    }

    std::shared_ptr<const CropContacts> contacts() const { return plants_; }

    bool blocksSight(glm::vec3 origin, glm::vec3 target) const override {
        return (scrub_ && scrub_->blocksSight(origin,target)) || plants_->blocksSight(origin,target,masks_);
    }
};
} // namespace

std::unique_ptr<CropCover> makeCropCover(CropLayout layout) {
    return std::make_unique<MappedCover>(std::move(layout));
}

void setCropGameplay(CropLayout layout, UndergrowthIndex& undergrowth, CollisionWorld* sight) {
    if (sight) {
        auto cover = std::make_unique<MappedCover>(std::move(layout));
        undergrowth.setCrops(cover->contacts());
        sight->setCropCover(std::move(cover));
    } else {
        const auto trees = scrubTrees(layout,false);
        undergrowth.setCrops(std::make_shared<MappedPlants>(std::move(layout),trees));
    }
}
} // namespace viewer
