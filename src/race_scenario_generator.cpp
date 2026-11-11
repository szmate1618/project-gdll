#include "race_scenario_generator.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "model.hpp"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace viewer {
namespace {
constexpr float cellSize = 2.f;
constexpr std::size_t maximumCells = 2000000, maximumRasterSamples = 40000000;
struct Cell { int x, z; };
std::uint64_t key(Cell cell) { return (std::uint64_t(std::uint32_t(cell.x)) << 32) | std::uint32_t(cell.z); }
Cell cell(std::uint64_t value) { return {static_cast<std::int32_t>(value >> 32), static_cast<std::int32_t>(value)}; }
glm::vec2 position(Cell value) { return {(float(value.x) + .5f) * cellSize, (float(value.z) + .5f) * cellSize}; }
float cross(glm::vec2 a, glm::vec2 b) { return a.x*b.y - a.y*b.x; }
bool inside(glm::vec2 p, const std::array<glm::vec2, 3>& triangle) {
    const auto a = cross(triangle[1]-triangle[0], p-triangle[0]);
    const auto b = cross(triangle[2]-triangle[1], p-triangle[1]);
    const auto c = cross(triangle[0]-triangle[2], p-triangle[2]);
    return (a >= -.001f && b >= -.001f && c >= -.001f) || (a <= .001f && b <= .001f && c <= .001f);
}
std::unordered_set<std::uint64_t> roadCells(const Model& model) {
    std::unordered_set<std::uint64_t> result;
    std::size_t samples = 0;
    for (const auto& draw : model.draws) {
        if (draw.name.rfind("roads_", 0) != 0) continue;
        const auto& primitive = model.primitives.at(draw.primitive);
        if (primitive.indices.size() % 3) throw std::runtime_error("Racing requires triangle road geometry");
        for (std::size_t index = 0; index < primitive.indices.size(); index += 3) {
            std::array<glm::vec2, 3> triangle;
            glm::vec2 minimum(std::numeric_limits<float>::max()), maximum(std::numeric_limits<float>::lowest());
            for (std::size_t corner = 0; corner < 3; ++corner) {
                const auto p = draw.transform * glm::vec4(primitive.vertices.at(primitive.indices[index+corner]).position, 1);
                if (!std::isfinite(p.x) || !std::isfinite(p.z) || std::abs(p.x) > 1e7 || std::abs(p.z) > 1e7)
                    throw std::runtime_error("Racing road geometry has invalid world coordinates");
                triangle[corner] = {p.x, p.z}; minimum = glm::min(minimum, triangle[corner]); maximum = glm::max(maximum, triangle[corner]);
            }
            if (std::abs(cross(triangle[1]-triangle[0], triangle[2]-triangle[0])) < .0001f) continue;
            const int x0 = int(std::ceil(minimum.x / cellSize - .5f)), x1 = int(std::floor(maximum.x / cellSize - .5f));
            const int z0 = int(std::ceil(minimum.y / cellSize - .5f)), z1 = int(std::floor(maximum.y / cellSize - .5f));
            const auto count = std::uint64_t(std::max(0, x1-x0+1)) * std::uint64_t(std::max(0, z1-z0+1));
            if (count > maximumRasterSamples-samples) throw std::runtime_error("Road geometry exceeds the bounded race generator budget");
            samples += static_cast<std::size_t>(count);
            for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z)
                if (inside(position({x,z}), triangle)) result.insert(key({x,z}));
            if (result.size() > maximumCells) throw std::runtime_error("Map roads exceed the bounded race generator budget");
        }
    }
    return result;
}
class RoadCourse {
public:
    RoadCourse(const Model& model, const CollisionWorld& collision, const VehicleConfig& vehicle) :
        roads_(roadCells(model)), collision_(collision), vehicle_(vehicle), minY_(model.boundsMin.y-5), maxY_(model.boundsMax.y+5) {
        std::vector<std::uint64_t> ordered(roads_.begin(), roads_.end());
        std::sort(ordered.begin(), ordered.end());
        const int radius = std::max(1, int(std::ceil((vehicle.dimensions.x*.5f+.1f)/cellSize)));
        for (const auto value : ordered) {
            const auto center = cell(value);
            bool clear = true;
            for (int x = -radius; x <= radius && clear; ++x) for (int z = -radius; z <= radius; ++z)
                if (x*x+z*z <= radius*radius && !roads_.count(key({center.x+x,center.z+z}))) { clear = false; break; }
            if (clear) { ids_.emplace(value, nodes_.size()); nodes_.push_back(center); }
        }
        valid_.resize(nodes_.size(), -1);
    }
    std::vector<glm::vec2> cycle(std::uint32_t seed) {
        if (nodes_.empty()) return {};
        std::mt19937 random(seed);
        std::vector<int> state(nodes_.size()), depth(nodes_.size(), -1);
        struct Frame { std::size_t id; std::array<int,4> order{{0,1,2,3}}; std::size_t next = 0; };
        std::vector<Frame> stack;
        const std::array<Cell,4> directions{{{1,0},{0,1},{-1,0},{0,-1}}};
        const auto push = [&](std::size_t id) {
            Frame frame{id};
            for (std::size_t i = 3; i; --i) std::swap(frame.order[i], frame.order[random() % (i+1)]);
            depth[id] = static_cast<int>(stack.size()); state[id] = 1; stack.push_back(frame);
        };
        const auto offset = random() % nodes_.size();
        std::size_t candidates = 0;
        for (std::size_t root = 0; root < nodes_.size(); ++root) {
            const auto id = (root+offset) % nodes_.size();
            if (state[id] || !valid(id)) continue;
            push(id);
            while (!stack.empty()) {
                auto& frame = stack.back();
                if (frame.next == 4) { state[frame.id] = 2; depth[frame.id] = -1; stack.pop_back(); continue; }
                const auto direction = directions[std::size_t(frame.order[frame.next++])];
                const auto current = nodes_[frame.id];
                const auto found = ids_.find(key({current.x+direction.x,current.z+direction.z}));
                if (found == ids_.end() || !valid(found->second)) continue;
                const auto next = found->second;
                if (!state[next]) { push(next); continue; }
                if (state[next] != 1 || depth[next] + 125 > int(stack.size())) continue;
                const auto count = stack.size()-std::size_t(depth[next]);
                if (count > 10000) continue;
                std::vector<glm::vec2> candidate;
                glm::vec2 minimum(std::numeric_limits<float>::max()), maximum(std::numeric_limits<float>::lowest());
                for (std::size_t i = std::size_t(depth[next]); i < stack.size(); ++i) {
                    const auto p = position(nodes_[stack[i].id]); candidate.push_back(p); minimum = glm::min(minimum,p); maximum = glm::max(maximum,p);
                }
                const auto extent = maximum-minimum;
                if (std::max(extent.x,extent.y) < 100 || extent.x*extent.y < 2500) continue;
                candidate.push_back(candidate.front());
                if (++candidates > 256) return {};
                auto simplified = simplify(candidate);
                if (simplified.size() >= 5 && clearCourse(simplified)) return simplified;
            }
        }
        return {};
    }
private:
    bool valid(std::size_t id) {
        auto& result = valid_[id];
        if (result >= 0) return result != 0;
        const auto p = position(nodes_[id]);
        const auto ground = collision_.groundAt(p.x,p.y,minY_,maxY_,true);
        if (!ground || ground->normal.y < .94f) { result = 0; return false; }
        const float radius = vehicle_.dimensions.x*.5f+.1f;
        const auto contacts = collision_.contacts({p.x,ground->height+.1f,p.y}, radius, std::max(vehicle_.dimensions.y,2*radius+.1f));
        result = std::none_of(contacts.begin(),contacts.end(),[](const auto& contact) { return !contact.terrain || contact.normal.y < .5f; });
        return result != 0;
    }
    bool clearSegment(glm::vec2 a, glm::vec2 b, bool body) const {
        const auto delta = b-a;
        const float length = glm::length(delta);
        if (length < .01f) return false;
        const auto tangent = delta/length;
        const glm::vec2 side{-tangent.y,tangent.x};
        const int samples = std::max(1,int(std::ceil(length)));
        float previousY = 0;
        for (int i = 0; i <= samples; ++i) {
            const auto p = a+delta*(float(i)/float(samples));
            for (const float offset : {-vehicle_.dimensions.x*.5f,0.f,vehicle_.dimensions.x*.5f}) {
                const auto edge = p+side*offset;
                if (!roads_.count(key({int(std::floor(edge.x/cellSize)),int(std::floor(edge.y/cellSize))}))) return false;
            }
            const auto ground = collision_.groundAt(p.x,p.y,minY_,maxY_,true);
            if (!ground || ground->normal.y < .94f || (i && std::abs(ground->height-previousY) > .4f)) return false;
            previousY = ground->height;
            if (!body) continue;
            const auto rotation = glm::angleAxis(std::atan2(-tangent.x,-tangent.y),glm::vec3(0,1,0));
            const CollisionBox box{{p.x,ground->height+vehicle_.dimensions.y*.5f+.2f,p.y},
                {vehicle_.dimensions.x*.5f+.1f,vehicle_.dimensions.y*.5f,vehicle_.dimensions.z*.5f+.15f},rotation};
            const auto contacts = collision_.contacts(box);
            if (std::any_of(contacts.begin(),contacts.end(),[](const auto& contact) { return !contact.terrain || contact.normal.y < .5f; })) return false;
        }
        return true;
    }
    std::vector<glm::vec2> simplify(const std::vector<glm::vec2>& points) const {
        std::vector<glm::vec2> result{points.front()};
        std::size_t current = 0;
        while (current+1 < points.size()) {
            std::size_t chosen = current+1;
            for (std::size_t next = current+2; next < points.size() && next <= current+32; ++next) {
                if (!clearSegment(points[current],points[next],false)) break;
                chosen = next;
            }
            result.push_back(points[chosen]); current = chosen;
        }
        return result;
    }
    bool clearCourse(const std::vector<glm::vec2>& points) const {
        for (std::size_t i = 1; i < points.size(); ++i) if (!clearSegment(points[i-1],points[i],true)) return false;
        return true;
    }
    std::unordered_set<std::uint64_t> roads_;
    std::unordered_map<std::uint64_t,std::size_t> ids_;
    std::vector<Cell> nodes_;
    std::vector<signed char> valid_;
    const CollisionWorld& collision_;
    const VehicleConfig& vehicle_;
    float minY_,maxY_;
};
struct Sample { glm::vec2 point, tangent; };
Sample sample(const std::vector<glm::vec2>& points, float distance) {
    for (std::size_t i = 1; i < points.size(); ++i) {
        const auto delta = points[i]-points[i-1]; const float length = glm::length(delta);
        if (distance <= length || i+1 == points.size()) return {points[i-1]+delta*(std::min(distance,length)/length),delta/length};
        distance -= length;
    }
    throw std::runtime_error("Race course is empty");
}
RaceGate gate(Sample value, float halfWidth) {
    const glm::vec2 side{value.tangent.y,-value.tangent.x};
    return {value.point-side*halfWidth,value.point+side*halfWidth};
}
}

RaceScenarioConfig generateRaceScenario(const Model& model, const CollisionWorld& collision, const RaceGenerationOptions& options) {
    validateVehicleConfig(options.vehicle);
    if (!options.playerCount || options.playerCount > raceMaximumPlayers) throw std::invalid_argument("Race player count must be between 1 and 8");
    RaceScenarioConfig result;
    result.level = options.level; result.vehicle = options.vehicle.id; result.laps = options.laps;
    // Validate menu/file-independent settings before spending time on map geometry.
    result.startFinish = {{0,0},{0,1}}; result.checkpoints = {{{1,0},{1,1}}}; result.starts = {{{0,0},0}};
    validateRaceScenarioConfig(result);
    auto course = RoadCourse(model,collision,options.vehicle).cycle(options.seed);
    if (course.empty()) throw std::runtime_error("No sufficiently wide, clear road circuit was found on this level. Try another seed or level.");
    // Place the finish inside a straight segment. At a corner, a gate normal
    // derived from the outgoing segment can be parallel to the approach and
    // never receive a forward crossing, even after completing the whole lap.
    std::size_t longest = 0;
    for (std::size_t i = 1; i+1 < course.size(); ++i)
        if (glm::length(course[i+1]-course[i]) > glm::length(course[longest+1]-course[longest])) longest = i;
    const auto finish = (course[longest]+course[longest+1])*.5f;
    std::vector<glm::vec2> rotated{finish};
    const auto vertices = course.size()-1;
    for (std::size_t i = 1; i <= vertices; ++i) rotated.push_back(course[(longest+i)%vertices]);
    rotated.push_back(finish); course = std::move(rotated);
    float length = 0;
    for (std::size_t i = 1; i < course.size(); ++i) length += glm::length(course[i]-course[i-1]);
    const float spacing = options.vehicle.dimensions.z+2.f;
    const float gridLength = spacing*float(options.playerCount)+spacing;
    if (length < gridLength+100) throw std::runtime_error("Road circuit is too short for the selected starting grid");
    const float halfWidth = std::max(2.5f,options.vehicle.dimensions.x);
    result.startFinish = gate(sample(course,0),halfWidth);
    result.checkpoints.clear(); result.starts.clear();
    const int count = std::max(3,int(std::ceil((length-gridLength)/60.f)));
    for (int i = 1; i <= count; ++i) result.checkpoints.push_back(gate(sample(course,(length-gridLength)*float(i)/float(count)),halfWidth));
    for (std::size_t i = 0; i < options.playerCount; ++i) {
        const auto start = sample(course,length-spacing*float(i+1));
        result.starts.push_back({start.point,std::atan2(start.tangent.y,start.tangent.x)*180.f/3.14159265358979323846f});
    }
    validateRaceScenarioConfig(result);
    return result;
}
} // namespace viewer
