#include "terrain_horizon.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
TerrainHorizon::TerrainHorizon(const Model& model) {
    if (model.draws.empty()) return;
    const auto& draw = model.draws.front();
    if (draw.name != "terrain" || draw.detailDistance || draw.horizontalMotionRadius ||
        glm::determinant(glm::mat3(draw.transform)) <= 0) return;
    const auto& mesh = model.primitives.at(draw.primitive);
    if (mesh.material >= 0 && model.materials.at(mesh.material).alphaMode != "OPAQUE") return;
    const auto* patch = model.terrainPatch && model.terrainPatch->primitive == draw.primitive
        ? &*model.terrainPatch : nullptr;
    const auto size = patch ? patch->originalVertices : mesh.vertices.size();
    if (size < 4 || size > mesh.vertices.size() || size > std::size_t(std::numeric_limits<int>::max()) ||
        mesh.indices.size() < 6) return;
    const std::size_t width = patch ? patch->gridStride : mesh.indices[1];
    if (width < 2 || width >= size || size % width) return;
    const auto height = size / width, cells = (width-1)*(height-1);
    if (!patch && mesh.indices.size() != cells*6) return;
    const auto point = [&](std::size_t i) {
        return glm::dvec3(draw.transform * glm::vec4(mesh.vertices[i].position, 1));
    };
    const auto start = point(0), end = point(size-1);
    origin_ = {start.x, start.z};
    step_ = {(end.x-start.x)/(width-1), (end.z-start.z)/(height-1)};
    if (step_.x < 1 || step_.y < 1) return;
    std::vector<float> heights(size);
    for (std::size_t z=0; z<height; ++z) for (std::size_t x=0; x<width; ++x) {
        const auto i = z*width+x;
        const auto p = point(i);
        const auto offset = (glm::dvec2(p.x,p.z)-origin_)/step_ - glm::dvec2(x,z);
        if (!std::isfinite(p.y) || !(glm::length(offset) < .0005)) return;
        heights[i] = float(p.y);
    }
    // terrain.py emits NW-SW-SE then NW-SE-NE. Water preserves the order
    // of the surviving triangles and appends its own vertices and faces.
    // Credit only pairs still present in the actual index buffer.
    if (patch) cuts_.resize(size);
    std::size_t next = 0;
    for (int half=0; half<2; ++half) {
        for (std::size_t z=0; z+1<height; ++z) for (std::size_t x=0; x+1<width; ++x) {
            const auto i = z*width+x;
            if (next+2 < mesh.indices.size() && mesh.indices[next] == i &&
                mesh.indices[next+1] == (half ? i+width+1 : i+width) &&
                mesh.indices[next+2] == (half ? i+1 : i+width+1)) {
                next += 3;
            } else if (patch) {
                cuts_[i+width+1] = 1;
            } else return;
        }
    }
    if (patch) {
        for (std::size_t z=1; z<height; ++z) {
            int row = 0;
            for (std::size_t x=1; x<width; ++x) {
                const auto i = z*width+x;
                row += cuts_[i];
                cuts_[i] = row + cuts_[i-width];
            }
        }
        if (std::size_t(cuts_.back()) == cells) return;
    }
    heights_ = std::move(heights);
    columns_ = int(width);
    rows_ = int(height);
}

bool TerrainHorizon::intact(glm::ivec2 lo, glm::ivec2 hi) const {
    if (cuts_.empty()) return true;
    const auto* top = cuts_.data() + lo.y*columns_;
    const auto* bottom = cuts_.data() + hi.y*columns_;
    return bottom[hi.x]-top[hi.x] == bottom[lo.x]-top[lo.x];
}

bool TerrainHorizon::patch(glm::vec3 eye, float radius, glm::ivec2& lo, glm::ivec2& hi, int& stride) const {
    if (!supported()) return false;
    const auto offset=glm::dvec2(eye.x,eye.z)-origin_;
    const glm::dvec2 last(columns_-1,rows_-1);
    lo=glm::ivec2(glm::clamp(glm::floor((offset-double(radius))/step_),glm::dvec2(0),last));
    hi=glm::ivec2(glm::clamp(glm::ceil((offset+double(radius))/step_),glm::dvec2(0),last));
    stride=columns_;
    return lo.x<hi.x && lo.y<hi.y && intact(lo,hi);
}

bool TerrainHorizon::prepare(glm::vec3 eye, glm::vec3 forward, double farStart) {
    ready_ = false;
    const glm::dvec2 direction(forward.x,forward.z);
    if (heights_.empty() || !(glm::length(direction) > 1e-6)) return false;
    const auto offset = glm::dvec2(eye.x, eye.z) - origin_;
    const auto grid = offset / step_;
    // A half-metre border also works in the outer grid cells.
    const auto margin = .5 / step_ + .001;
    if (grid.x < margin.x || grid.y < margin.y ||
        grid.x >= columns_-1-margin.x || grid.y >= rows_-1-margin.y) return false;
    const int x = int(grid.x), z = int(grid.y);
    const auto at = [&](int i, int j) { return heights_[j*columns_+i]; };
    const int xmin = std::max(0,x-1), zmin = std::max(0,z-1);
    const int xmax = std::min(x+2,columns_-1), zmax = std::min(z+2,rows_-1);
    if (intact({xmin,zmin}, {xmax,zmax})) {
        // Bound the slope around the eye, including the near clip plane.
        const auto u = grid.x-x, v = grid.y-z;
        const double ground = at(x,z)*(1-std::max(u,v)) + at(x+1,z+1)*std::min(u,v)
                            + (u>v ? at(x+1,z) : at(x,z+1))*std::abs(u-v);
        double gradient = 0;
        for (int j=zmin; j<=zmax; ++j) for (int i=xmin; i<=xmax; ++i) {
            if (i<xmax) gradient = std::max(gradient, std::abs(at(i+1,j)-at(i,j))/step_.x);
            if (j<zmax) gradient = std::max(gradient, std::abs(at(i,j+1)-at(i,j))/step_.y);
        }
        if (eye.y <= ground + .5 + gradient*(1 + .001*(step_.x+step_.y))) return false;
    } else if (farStart <= 0) {
        // Direct culling needs a verified starting height. A capture proves
        // both ends of the crossing beyond the split, independent of the eye.
        return false;
    }
    eye_ = eye;
    forward_ = glm::normalize(direction);
    right_ = {-forward_.y,forward_.x};
    capture_ = farStart > 0;
    distances_ = capture_ ? distant : direct;
    if (capture_) for (auto& d : distances_) d += farStart;
    const float infinity = std::numeric_limits<float>::infinity();
    for (int b=0; b<bins; ++b) {
        glm::ivec2 previousLo(x,z), previousHi(x+1,z+1);
        float valley = capture_ ? infinity : -infinity;
        for (std::size_t p=0; p<distances_.size(); ++p) {
            const double depth = distances_[p];
            // At this forward depth, enclose the entire angular interval.
            // Every point on a triangle is at least as high as its lowest vertex.
            const auto a = (offset + depth*(forward_ + right_*(4.*b/bins-2.))) / step_;
            const auto c = (offset + depth*(forward_ + right_*(4.*(b+1)/bins-2.))) / step_;
            const glm::ivec2 lo(glm::floor(glm::min(a,c)-.001)), hi(glm::ceil(glm::max(a,c)+.001));
            auto& slope = slopes_[p][b];
            slope = !capture_ && cuts_.empty() && p ? slopes_[p-1][b] : -infinity;
            priorUpper_[p][b] = infinity;
            if (lo.x<0 || lo.y<0 || hi.x>=columns_ || hi.y>=rows_) continue;
            if (!cuts_.empty()) {
                // Enclose the entire strip between samples. A cut anywhere
                // in it breaks the crossing proof, even with two dry ends.
                if (!intact(glm::min(previousLo,lo),glm::max(previousHi,hi))) valley = infinity;
                previousLo = lo;
                previousHi = hi;
                if (!intact(lo,hi)) continue;
            }
            float lower = std::numeric_limits<float>::max();
            float upper = std::numeric_limits<float>::lowest();
            for (int j=lo.y; j<=hi.y; ++j) for (int i=lo.x; i<=hi.x; ++i) {
                const auto h = at(i,j);
                lower = std::min(lower,h);
                upper = std::max(upper,h);
            }
            // After a cut, start a new proof with a valley on the far bank.
            // Never pair a ridge with a valley from a disconnected strip.
            priorUpper_[p][b] = valley;
            slope = std::max(slope,float((lower-eye.y-.2)/depth));
            valley = std::min(valley,float((upper-eye.y+.2)/depth));
        }
    }
    ready_ = true;
    return true;
}

bool TerrainHorizon::hides(const VisibilityBounds& box) const {
    if (!ready_) return false;
    double left=2, right=-2, nearest=std::numeric_limits<double>::max(), farthest=0;
    for (int i=0; i<4; ++i) {
        const glm::dvec2 delta((i&1 ? box.maximum.x : box.minimum.x)-eye_.x,
                               (i&2 ? box.maximum.z : box.minimum.z)-eye_.z);
        const double d = glm::dot(delta,forward_);
        if (d <= distances_.front()+.1) return false;
        const double x = glm::dot(delta,right_)/d;
        if (std::abs(x) >= 2.) return false;
        left=std::min(left,x); right=std::max(right,x);
        nearest=std::min(nearest,d); farthest=std::max(farthest,d);
    }
    const int first = int(std::floor((left+2-.002)*bins/4));
    const int last = int(std::floor((right+2+.002)*bins/4));
    if (first < 0 || last >= bins) return false;
    auto p = distances_.size()-1;
    while (p && distances_[p] >= nearest-.1) --p;
    const double top = box.maximum.y-eye_.y+.1;
    const double highest = top/(top>0 ? nearest : farthest);
    if (!capture_ && cuts_.empty()) {
        for (int b=first; b<=last; ++b) if (slopes_[p][b] <= highest) return false;
        return true;
    }
    // Rays can already be underground at the start of the capture or
    // after a cut. Prove a crossing within one continuous strip per bin.
    const double bottom = box.minimum.y-eye_.y-.1;
    const double lowest = bottom/(bottom<0 ? nearest : farthest);
    for (int b=first; b<=last; ++b) {
        auto i = p;
        while (slopes_[i][b] <= highest || priorUpper_[i][b] >= lowest) {
            if (!i) return false;
            --i;
        }
    }
    return true;
}
} // namespace viewer
