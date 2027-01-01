#include "zombie_update_profile.hpp"
#include "zombie_crowd.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace viewer {
ZombieDoorwayGuidance::ZombieDoorwayGuidance()
    : DoorwayGuidance(ZombieCrowd::bodyRadius, ZombieCrowd::bodyHeight, true) {}

std::optional<glm::vec3> ZombieCrowd::doorwayDestination(std::size_t id, glm::vec3 target,
                                                       const CollisionWorld& world) {
    if (id >= bodies_.size() || !bodies_[id].present) return std::nullopt;
    return doorways_.destination(id, bodies_[id].feet, target, world);
}

namespace {
constexpr double diameter = ZombieCrowd::bodyRadius * 2.0;
constexpr double skin = 0.001; // Numerical clearance, not extra arm spacing.
bool finite(glm::vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
}

std::size_t ZombieCrowd::Hash::operator()(const Cell& cell) const {
    const auto x = std::hash<double>{}(cell.x), z = std::hash<double>{}(cell.z);
    return x ^ (z + 0x9e3779b9u + (x << 6) + (x >> 2));
}

ZombieCrowd::ZombieCrowd(const ZombieCrowd& other)
    : cells_(other.cells_), bodies_(other.bodies_), pushes_(other.pushes_), stats_(other.stats_), doorways_(other.doorways_) {
    // Rebuild ownership and leave the copied grid's candidate tables cold.
    sectors_.reserve(other.sectors_.size());
    for (auto& body : bodies_) if (body.present) {
        body.owner = &sectors_[body.sector];
        ++body.owner->population;
    }
}

ZombieCrowd& ZombieCrowd::operator=(const ZombieCrowd& other) {
    if (this!=&other) *this=ZombieCrowd(other);
    return *this;
}

void ZombieCrowd::reset(std::size_t population) {
    doorways_.reset();
    cells_.clear();
    sectors_.clear();
    bodies_.assign(population, {});
    beginStep();
}

void ZombieCrowd::erase(std::size_t id) {
    doorways_.erase(id);
    if (id < bodies_.size()) bodies_[id].pushIndex = SIZE_MAX;
    eraseBody(id);
}

const ZombieCrowd::Push* ZombieCrowd::push(std::size_t id) const {
    if (id >= bodies_.size() || !bodies_[id].present) return nullptr;
    const auto index = bodies_[id].pushIndex;
    // Old indices are harmless when the vector is reused in a new step.
    if (index >= pushes_.size() || pushes_[index].from != id) return nullptr;
    const auto& push = pushes_[index];
    return bodies_[push.against].present ? &push : nullptr;
}

void ZombieCrowd::visitContacts(std::size_t id, const std::function<void(std::size_t)>& visit) const {
    if (id >= bodies_.size() || !bodies_[id].present) return;
    const auto& body = bodies_[id];
    constexpr float reach = 2 * bodyRadius + .05f;
    static_assert(reach < cellSize);
    std::size_t checks = 0;
    for (int x = -1; x <= 1; ++x) {
        for (int z = -1; z <= 1; ++z) {
            const auto cell = cells_.find({body.cell.x + x, body.cell.z + z});
            if (cell == cells_.end()) continue;
            for (const auto other : cell->second) {
                if (other == id) continue;
                if (++checks > neighborBudget) return;
                const auto delta = bodies_[other].feet - body.feet;
                if (glm::dot(delta, delta) <= reach * reach) visit(other);
            }
        }
    }
}

void ZombieCrowd::recordPush(std::size_t id, std::size_t contact, glm::vec2 effort) {
    auto& index = bodies_[id].pushIndex;
    const auto* previous = push(id);
    if (!previous) {
        index = pushes_.size();
        pushes_.push_back({id, contact, effort});
        return;
    }
    const auto old = glm::dot(previous->effort, previous->effort);
    const auto next = glm::dot(effort, effort);
    if (next > old || (next == old && contact < previous->against))
        pushes_[index] = {id, contact, effort};
}

void ZombieCrowd::Sector::setBucket(Cell sector, Cell cell, const Bucket* bucket) {
    if (!candidates) return;
    const auto x = static_cast<std::size_t>(cell.x - sector.x * sectorCells);
    const auto z = static_cast<std::size_t>(cell.z - sector.z * sectorCells);
    const auto slot = x * sectorCells + z;
    candidates->buckets[slot] = bucket;
    candidates->known |= std::uint64_t{1} << slot;
}

void ZombieCrowd::eraseBody(std::size_t id) {
    if (id >= bodies_.size() || !bodies_[id].present) return;
    auto& body = bodies_[id];
    auto found = cells_.find(body.cell);
    auto& bucket = found->second;
    bucket[body.slot] = bucket.back();
    bodies_[bucket.back()].slot = body.slot;
    bucket.pop_back();
    if (bucket.empty()) {
        body.owner->setBucket(body.sector, body.cell, nullptr);
        cells_.erase(found);
    }
    if (--body.owner->population == 0) sectors_.erase(body.sector);
    body.owner = nullptr;
    body.present = false;
}

void ZombieCrowd::update(std::size_t id, glm::vec3 feet) {
    if (id >= bodies_.size()) throw std::out_of_range("Zombie crowd ID exceeds population");
    if (!finite(feet)) { erase(id); return; }
    const Cell cell{std::floor(double(feet.x) / cellSize), std::floor(double(feet.z) / cellSize)};
    auto& body = bodies_[id];
    if (!body.present || !(body.cell == cell)) {
        const Cell sector{std::floor(cell.x/sectorCells),std::floor(cell.z/sectorCells)};
        auto& owner = body.present && body.sector == sector ? *body.owner : sectors_[sector];
        auto& destination = cells_[cell];
        destination.push_back(id);
        if (destination.size() == 1) owner.setBucket(sector, cell, &destination);
        // Increment first: moving between fine cells in the same sector must
        // keep that sector node alive while erase removes the old membership.
        ++owner.population;
        eraseBody(id);
        body.sector = sector;
        body.owner = &owner;
        body.cell = cell;
        body.slot = destination.size() - 1;
        body.present = true;
    }
    body.feet = feet;
}

bool ZombieCrowd::isolated(const Body& body, Cell low, Cell high) const {
    if (body.owner->population != 1) return false;
    if (low.x >= body.sector.x * sectorCells && high.x < (body.sector.x + 1) * sectorCells &&
        low.z >= body.sector.z * sectorCells && high.z < (body.sector.z + 1) * sectorCells)
        return true;

    // A short sweep or steering query touches at most four sectors, even
    // across a corner. Longer sweeps still use the full fine-grid search.
    const Cell first{std::floor(low.x / sectorCells), std::floor(low.z / sectorCells)};
    const Cell last{std::floor(high.x / sectorCells), std::floor(high.z / sectorCells)};
    if (last.x - first.x > 1 || last.z - first.z > 1) return false;
    for (int x = 0; x <= last.x - first.x; ++x) {
        for (int z = 0; z <= last.z - first.z; ++z) {
            const Cell sector{first.x + x, first.z + z};
            if (!(sector == body.sector) && sectors_.find(sector) != sectors_.end()) return false;
        }
    }
    return true;
}

const ZombieCrowd::Bucket* ZombieCrowd::candidateBucket(Cell cell, Candidates* table, std::size_t slot) {
    if (table && (table->known & (std::uint64_t{1} << slot))) {
        ++stats_.reusedCells;
        return table->buckets[slot];
    }
    ++stats_.uncachedCells;
    const auto found = cells_.find(cell);
    const auto* bucket = found == cells_.end() ? nullptr : &found->second;
    if (table) {
        table->buckets[slot] = bucket;
        table->known |= std::uint64_t{1} << slot;
    }
    return bucket;
}

glm::vec3 ZombieCrowd::constrain(std::size_t id, glm::vec3 desired) {
    if (id >= bodies_.size() || !bodies_[id].present || !finite(desired)) return desired;
    std::size_t checks = 0;
    return constrainFrom(id, bodies_[id].feet, desired, checks);
}

glm::vec3 ZombieCrowd::constrainFrom(std::size_t id, glm::vec3 start, glm::vec3 desired,
                                     std::size_t& checks) {
    zombie_profile::Timer timer(zombie_profile::Stage::crowdSweep);
    if (id >= bodies_.size() || !bodies_[id].present || !finite(start) || !finite(desired)) return start;
    glm::dvec2 position(start.x, start.z);
    const glm::dvec2 requested = glm::dvec2(desired.x, desired.z) - position;
    auto remaining = requested;
    if (glm::dot(remaining, remaining) < 1e-16) return desired;
    ++stats_.moves;
    // Three contacts suffice for a slide, then a corner/packed crowd stops.
    for (int slide = 0; slide < 3 && glm::dot(remaining, remaining) > 1e-16; ++slide) {
        double fraction = 1;
        glm::dvec2 normal(0);
        std::size_t contact = bodies_.size();
        bool exhausted = false;
        const auto end = position + remaining;
        const Cell low{std::floor((std::min(position.x, end.x) - diameter - skin) / cellSize),
                       std::floor((std::min(position.y, end.y) - diameter - skin) / cellSize)};
        const Cell high{std::floor((std::max(position.x, end.x) + diameter + skin) / cellSize),
                        std::floor((std::max(position.y, end.y) + diameter + skin) / cellSize)};
        if (isolated(bodies_[id], low, high)) {
            ++stats_.emptySectorSkips;
            return {float(end.x),desired.y,float(end.y)};
        }
        const auto visit = [&](const Bucket& bucket) {
            for (const auto other : bucket) {
                if (other == id) continue;
                if (checks >= neighborBudget) { exhausted = true; return; }
                ++checks;
                ++stats_.neighborChecks;
                const auto feet = bodies_[other].feet;
                // Conservative vertical sweep allows separate floors while
                // retaining contacts on slopes and across terrain height changes.
                if (feet.y >= std::max(start.y, desired.y) + bodyHeight ||
                    feet.y + bodyHeight <= std::min(start.y, desired.y)) continue;
                const auto offset = position - glm::dvec2(feet.x, feet.z);
                const double along = glm::dot(offset, remaining);
                if (along >= 0) continue; // Tangent/outward motion can escape an old overlap.
                const double a = glm::dot(remaining, remaining);
                const double c = glm::dot(offset, offset) - (diameter + skin) * (diameter + skin);
                const double discriminant = along * along - a * c;
                if (discriminant <= 0) continue;
                const double hit = std::max(0.0, (-along - std::sqrt(discriminant)) / a);
                if (hit < fraction || (hit == fraction && other < contact)) {
                    fraction = hit;
                    contact = other;
                    const auto separation = offset + remaining * hit;
                    const auto length = glm::length(separation);
                    if (length > 0) normal = separation / length;
                }
            }
        };
        const double width = high.x - low.x + 1, depth = high.z - low.z + 1;
        if (width * depth <= double(cells_.size())) {
            const auto& body = bodies_[id];
            const double x0 = low.x - body.sector.x * sectorCells;
            const double z0 = low.z - body.sector.z * sectorCells;
            // Recheck the padded rectangle on every slide. Outside the home
            // sector keep the original grid search and its visitation order.
            Candidates* table = nullptr;
            std::size_t first = 0;
            if (x0 >= 0 && z0 >= 0 && x0 + width <= sectorCells && z0 + depth <= sectorCells) {
                auto& candidates = body.owner->candidates;
                if (!candidates) candidates = std::make_unique<Candidates>();
                table = candidates.get();
                first = std::size_t(x0) * sectorCells + std::size_t(z0);
            }
            for (std::size_t x = 0; x < static_cast<std::size_t>(width) && !exhausted; ++x)
                for (std::size_t z = 0; z < static_cast<std::size_t>(depth) && !exhausted; ++z) {
                    const Cell cell{low.x + double(x), low.z + double(z)};
                    if (const auto* bucket = candidateBucket(cell, table, first + x * sectorCells + z))
                        visit(*bucket);
                }
        } else {
            // Long synthetic steps/sparse fixtures avoid traversing empty space.
            // Contact ties use IDs, so unordered-map iteration cannot affect motion.
            for (const auto& entry : cells_) {
                if (entry.first.x >= low.x && entry.first.x <= high.x &&
                    entry.first.z >= low.z && entry.first.z <= high.z) visit(entry.second);
                if (exhausted) break;
            }
        }
        if (exhausted) {
            ++stats_.budgetStops;
            break; // Keep the last verified position; never ignore unchecked bodies.
        }
        position += remaining * fraction;
        if (contact == bodies_.size()) break;
        remaining *= 1 - fraction;
        const double lost = std::max(0.0, -glm::dot(remaining, normal));
        if (lost > .0001)
            recordPush(id, contact, glm::vec2(requested * (lost / glm::dot(requested, requested))));
        remaining += normal * lost;
    }
    return {float(position.x), desired.y, float(position.y)};
}

} // namespace viewer
