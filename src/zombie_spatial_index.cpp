#include "zombie_spatial_index.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
constexpr double cellSize = 20.0;
void removeCoordinate(std::map<double, std::size_t>& counts, double coordinate) {
    const auto found = counts.find(coordinate);
    if (--found->second == 0) counts.erase(found);
}
bool clipRayAxis(double origin, double direction, double low, double high, double& near, double& far) {
    if (direction == 0) return origin >= low && origin <= high;
    const double a = (low - origin) / direction, b = (high - origin) / direction;
    near = std::max(near, std::min(a, b));
    far = std::min(far, std::max(a, b));
    return near <= far;
}
// Include both cells at a touching boundary. Widen calculated projections for
// division/translation roundoff; the final slab test removes extra candidates.
std::pair<double, double> cellRange(double a, double b, double padding, double error) {
    return {std::ceil((std::min(a,b) - padding - error) / cellSize) - 1,
            std::floor((std::max(a,b) + padding + error) / cellSize)};
}
double projectionError(double origin, double direction, double near, double far, double padding) {
    return 16 * std::numeric_limits<double>::epsilon() *
        (std::abs(origin) + std::max(std::abs(near * direction), std::abs(far * direction)) + padding + cellSize);
}
}

std::size_t ZombieSpatialIndex::Hash::operator()(const Cell& cell) const {
    const auto x = std::hash<double>{}(cell.x), z = std::hash<double>{}(cell.z);
    return x ^ (z + 0x9e3779b9u + (x << 6) + (x >> 2));
}

void ZombieSpatialIndex::reset(std::size_t population) {
    activationRange_.reset();
    activationIds_.clear();
    neighborhoods_.clear();
    cells_.clear();
    columns_.clear(); rows_.clear();
    locations_.assign(population, {});
}

void ZombieSpatialIndex::growPopulation(std::size_t population) {
    if (population > locations_.size()) locations_.resize(population);
}

void ZombieSpatialIndex::erase(std::size_t id) {
    if (id >= locations_.size() || !locations_[id].present) return;
    changeLocation(locations_[id], {});
}

void ZombieSpatialIndex::changeLocation(Location& location, Location next) {
    // The sorted list changes only when an ID enters or leaves the rectangle.
    // A transfer between two occupied buckets can still cross its boundary.
    if (activationRange_) {
        const auto included = [&](Location p) { return p.present && activationRange_->contains(p.cell); };
        if (included(location) != included(next)) activationRange_.reset();
    }
    if (!location.present) {
        location = next;
        return;
    }
    auto found = cells_.find(location.cell);
    auto& bucket = found->second;
    const auto moved = bucket.back();
    bucket[location.slot] = moved;
    locations_[moved].slot = location.slot;
    bucket.pop_back();
    if (bucket.empty()) {
        occupancyChanged(location.cell);
        removeCoordinate(columns_, location.cell.x);
        removeCoordinate(rows_, location.cell.z);
        cells_.erase(found);
    }
    location = next;
}

void ZombieSpatialIndex::update(std::size_t id, glm::vec3 feet) {
    if (id >= locations_.size()) throw std::out_of_range("Zombie spatial ID exceeds population");
    if (!std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z)) {
        erase(id);
        return;
    }
    const Cell cell{std::floor(static_cast<double>(feet.x) / cellSize),
                    std::floor(static_cast<double>(feet.z) / cellSize)};
    auto& location = locations_[id];
    if (location.present && location.cell == cell) return;
    // Allocate the destination before removing the old membership.
    auto [destination, inserted] = cells_.try_emplace(cell);
    bool addedColumn = false, addedRow = false;
    try {
        if (inserted) {
            ++columns_[cell.x]; addedColumn = true;
            ++rows_[cell.z]; addedRow = true;
        }
        destination->second.push_back(id);
    } catch (...) {
        if (addedColumn) removeCoordinate(columns_, cell.x);
        if (addedRow) removeCoordinate(rows_, cell.z);
        if (inserted) cells_.erase(destination);
        throw;
    }
    if (inserted) occupancyChanged(cell);
    changeLocation(location, {cell, destination->second.size() - 1, true});
}

void ZombieSpatialIndex::query(glm::vec3 center, double radius, std::vector<std::size_t>& candidates) const {
    candidates.clear();
    visitQueryBuckets(center, radius, [&](const auto& bucket) {
        candidates.insert(candidates.end(), bucket.begin(), bucket.end());
    });
    std::sort(candidates.begin(), candidates.end());
}

std::optional<ZombieSpatialIndex::CellRange> ZombieSpatialIndex::queryRange(glm::vec3 center, double radius) {
    if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) ||
        std::isnan(radius) || radius < 0) return std::nullopt;
    const Cell low{std::floor((static_cast<double>(center.x) - radius) / cellSize),
                   std::floor((static_cast<double>(center.z) - radius) / cellSize)};
    const Cell high{std::floor((static_cast<double>(center.x) + radius) / cellSize),
                    std::floor((static_cast<double>(center.z) + radius) / cellSize)};
    return CellRange{low, high};
}

const std::vector<std::size_t>& ZombieSpatialIndex::activationCandidates(glm::vec3 center, double radius) {
    const auto range = queryRange(center, radius);
    if (range && range == activationRange_) return activationIds_;
    activationRange_.reset();
    query(center, radius, activationIds_);
    activationRange_ = range;
    return activationIds_;
}

void ZombieSpatialIndex::visitQueryBuckets(glm::vec3 center, double radius,
                                          const std::function<void(const std::vector<std::size_t>&)>& visit) const {
    const auto range = queryRange(center, radius);
    if (!range) return;
    const auto& [low, high] = *range;
    const double width = high.x - low.x + 1, depth = high.z - low.z + 1;
    // Huge/loud queries inspect occupied cells rather than walking an enormous
    // empty rectangle. Infinity means all candidates, without overflowing loops.
    if (std::isfinite(width * depth) && width * depth <= static_cast<double>(cells_.size())) {
        for (std::size_t x = 0; x < static_cast<std::size_t>(width); ++x)
            for (std::size_t z = 0; z < static_cast<std::size_t>(depth); ++z) {
                const auto found = cells_.find({low.x + static_cast<double>(x), low.z + static_cast<double>(z)});
                if (found != cells_.end()) visit(found->second);
            }
    } else {
        for (const auto& entry : cells_)
            if (range->contains(entry.first)) visit(entry.second);
    }
}

double ZombieSpatialIndex::distanceSquared(glm::vec2 center, Cell cell) {
    const double x = std::clamp(double(center.x), cell.x * cellSize, (cell.x + 1) * cellSize);
    const double z = std::clamp(double(center.y), cell.z * cellSize, (cell.z + 1) * cellSize);
    const double dx = double(center.x) - x, dz = double(center.y) - z;
    return dx * dx + dz * dz;
}

bool ZombieSpatialIndex::nearer(const Candidate& a, const Candidate& b) {
    if (a.distance != b.distance) return a.distance < b.distance;
    return a.cell.x != b.cell.x ? a.cell.x < b.cell.x : a.cell.z < b.cell.z;
}

void ZombieSpatialIndex::occupancyChanged(Cell cell) {
    // Movement between two still occupied buckets preserves both keys.
    if (neighborhoods_.empty()) return;
    neighborhoods_.erase(std::remove_if(neighborhoods_.begin(), neighborhoods_.end(), [&](const Neighborhood& n) {
        return distanceSquared(n.center, cell) <= n.radius * n.radius;
    }), neighborhoods_.end());
}

const ZombieSpatialIndex::Neighborhood& ZombieSpatialIndex::neighborhood(glm::vec2 center, double radius) const {
    // One extra ring allows nearby players and subsequent frames to use the
    // same search. Avoid walking a huge scoped view for a short-range query.
    for (const auto& n : neighborhoods_) {
        if (radius > n.radius || n.radius > 2 * radius + cellSize) continue;
        if (center == n.center) return n;
        const double offset = std::hypot(double(center.x) - n.center.x, double(center.y) - n.center.y);
        if (offset < n.radius - radius) return n;
    }
    Neighborhood area{center, radius + cellSize, {}};
    const auto append = [&](const Cell& cell) {
        const double distance = distanceSquared(center, cell);
        if (distance <= area.radius * area.radius) area.cells.push_back({cell, distance});
    };
    // Include touching cells on both sides, as in the occupied-cell scan.
    const Cell low{std::ceil((center.x - area.radius) / cellSize) - 1, std::ceil((center.y - area.radius) / cellSize) - 1};
    const Cell high{std::floor((center.x + area.radius) / cellSize), std::floor((center.y + area.radius) / cellSize)};
    const double width = high.x - low.x + 1, depth = high.z - low.z + 1;
    if (std::isfinite(width * depth) && width * depth <= double(cells_.size())) {
        for (std::size_t x = 0; x < static_cast<std::size_t>(width); ++x)
            for (std::size_t z = 0; z < static_cast<std::size_t>(depth); ++z) {
                const Cell cell{low.x + double(x), low.z + double(z)};
                if (cells_.count(cell)) append(cell);
            }
    } else {
        for (const auto& entry : cells_) append(entry.first);
    }
    std::sort(area.cells.begin(), area.cells.end(), nearer);
    constexpr std::size_t maxNeighborhoods = 8;
    if (neighborhoods_.size() == maxNeighborhoods) neighborhoods_.erase(neighborhoods_.begin());
    neighborhoods_.push_back(std::move(area));
    return neighborhoods_.back();
}

void ZombieSpatialIndex::visitBucketsNear(glm::vec3 center, double radius,
        const std::function<bool(const std::vector<std::size_t>&)>& visitor) const {
    if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) ||
        std::isnan(radius) || radius < 0 || cells_.empty()) return;
    const glm::vec2 point{center.x, center.z};
    const auto& area = neighborhood(point, radius);
    std::vector<Candidate> reordered;
    if (point != area.center) {
        // Each peer needs its own exact order for the 10k cap and update rates.
        reordered.reserve(area.cells.size());
        for (const auto& entry : area.cells) {
            const double distance = distanceSquared(point, entry.cell);
            if (distance <= radius * radius) reordered.push_back({entry.cell, distance});
        }
        std::sort(reordered.begin(), reordered.end(), nearer);
    }
    for (const auto& entry : point == area.center ? area.cells : reordered) {
        if (entry.distance > radius * radius) break;
        if (!visitor(cells_.at(entry.cell))) break;
    }
}

void ZombieSpatialIndex::visitCellsNear(glm::vec3 center, double radius,
        const std::function<bool(std::size_t)>& visitor) const {
    visitBucketsNear(center, radius, [&](const auto& bucket) {
        for (const auto id : bucket) if (!visitor(id)) return false;
        return true;
    });
}

void ZombieSpatialIndex::queryRay(glm::vec3 origin, glm::vec3 direction, double padding,
                                 std::vector<std::size_t>& candidates) const {
    candidates.clear();
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
        !std::isfinite(direction.x) || !std::isfinite(direction.y) || !std::isfinite(direction.z) ||
        std::isnan(padding) || padding < 0 || glm::dot(direction, direction) == 0) return;
    if (cells_.empty()) return;
    const auto intersects = [&](const Cell& cell) {
        double near = 0, far = std::numeric_limits<double>::infinity();
        return clipRayAxis(origin.x, direction.x, cell.x * cellSize - padding,
                           (cell.x + 1) * cellSize + padding, near, far) &&
               clipRayAxis(origin.z, direction.z, cell.z * cellSize - padding,
                           (cell.z + 1) * cellSize + padding, near, far);
    };
    const auto scan = [&] {
        for (const auto& entry : cells_)
            if (intersects(entry.first))
                candidates.insert(candidates.end(), entry.second.begin(), entry.second.end());
    };
    // Walk along the dominant horizontal axis. Each strip contributes only the
    // other-axis cells reached while the ray crosses its padded bounds. This
    // visits each cell once, including corner/boundary touches and vertical rays.
    const bool xMajor = std::abs(direction.x) >= std::abs(direction.z);
    const auto& majorCounts = xMajor ? columns_ : rows_;
    const auto& minorCounts = xMajor ? rows_ : columns_;
    const double o = xMajor ? origin.x : origin.z, d = xMajor ? direction.x : direction.z;
    const double otherO = xMajor ? origin.z : origin.x, otherD = xMajor ? direction.z : direction.x;
    const double majorLow = majorCounts.begin()->first, majorHigh = majorCounts.rbegin()->first;
    const double minorLow = minorCounts.begin()->first, minorHigh = minorCounts.rbegin()->first;
    // At huge coordinates adjacent integer cell keys cease to be representable.
    // Retain the occupied-cell slab path there, and for infinite padding.
    constexpr double walkLimit = 0x1p50;
    if (!std::isfinite(padding) || std::max({std::abs(majorLow),std::abs(majorHigh),
        std::abs(minorLow),std::abs(minorHigh),std::abs(o/cellSize),std::abs(otherO/cellSize)}) > walkLimit) {
        scan();
    } else {
        double near = 0, far = std::numeric_limits<double>::infinity();
        if (!clipRayAxis(o,d,majorLow*cellSize-padding,(majorHigh+1)*cellSize+padding,near,far) ||
            !clipRayAxis(otherO,otherD,minorLow*cellSize-padding,(minorHigh+1)*cellSize+padding,near,far)) return;
        // A vertical ray is a point in X/Z; avoid 0 * infinite ray parameters.
        if (d == 0) near = far = 0;
        auto [first,last] = cellRange(std::fma(near,d,o),std::fma(far,d,o),padding,
                                     projectionError(o,d,near,far,padding));
        first = std::max(first,majorLow); last = std::min(last,majorHigh);
        if (first > last) return;
        const double strips = last-first+1;
        // Sparse worlds, very wide padding and rays along long thin populations
        // are cheaper to scan than to walk. This also bounds every integer loop.
        const double work = strips * (4 + std::ceil(4*padding/cellSize));
        if (!std::isfinite(work) || work > static_cast<double>(cells_.size())) {
            scan();
        } else {
            for (std::size_t i=0; i<static_cast<std::size_t>(strips); ++i) {
                const double major = first+static_cast<double>(i);
                double enter = near, exit = far;
                if (!clipRayAxis(o,d,major*cellSize-padding,(major+1)*cellSize+padding,enter,exit)) continue;
                auto [low,high] = cellRange(std::fma(enter,otherD,otherO),std::fma(exit,otherD,otherO),padding,
                                           projectionError(otherO,otherD,enter,exit,padding));
                low = std::max(low,minorLow); high = std::min(high,minorHigh);
                for (std::size_t j=0; j<static_cast<std::size_t>(std::max(0.0,high-low+1)); ++j) {
                    const double minor = low+static_cast<double>(j);
                    const Cell cell = xMajor ? Cell{major,minor} : Cell{minor,major};
                    const auto found = cells_.find(cell);
                    if (found != cells_.end() && intersects(cell))
                        candidates.insert(candidates.end(), found->second.begin(), found->second.end());
                }
            }
        }
    }
    std::sort(candidates.begin(), candidates.end()); // Preserve original equal-hit tie order.
}
} // namespace viewer
