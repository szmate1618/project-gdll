#include "house_navigation.hpp"
#include "house_floorplan.hpp"
#include "house_polygon.hpp"
#include "door_layer.hpp"
#include "character_step.hpp"
#include "doorway_guidance.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace viewer {
namespace {
glm::vec2 xz(glm::vec3 p) { return {p.x, p.z}; }
float floorAt(const HouseFloorplan& plan, std::size_t storey) {
    return plan.floorHeight(storey);
}
std::size_t storeyAt(const HouseFloorplan& plan, float height) {
    std::size_t selected = 0; float best = std::numeric_limits<float>::max();
    for (const auto& room : plan.rooms) {
        const auto level = room.storey;
        const float distance = std::abs(plan.roomFloor(room) - height);
        if (distance < best) { best = distance; selected = level; }
    }
    return selected;
}
void append(std::vector<glm::vec3>& points, glm::vec3 point) {
    if (points.empty() || glm::distance(points.back(), point) > .0001f) points.push_back(point);
}
}

std::size_t HouseNavigationGraph::addNode(Node node) {
    nodes_.push_back(node); edges_.emplace_back(); return nodes_.size() - 1;
}
void HouseNavigationGraph::connect(std::size_t from, std::size_t to, std::vector<glm::vec3> points) {
    if (from == to || points.empty()) return;
    float length = 0;
    for (std::size_t i = 1; i < points.size(); ++i) length += glm::distance(points[i - 1], points[i]);
    for (const auto& edge : edges_[from]) if (edge.to == to && edge.length <= length) return;
    const auto install = [&](std::size_t a, std::size_t b, const auto& path) {
        auto& list = edges_[a];
        const auto found = std::find_if(list.begin(), list.end(), [&](const auto& edge) { return edge.to == b; });
        Edge edge{b, length, path};
        if (found == list.end()) list.push_back(std::move(edge)); else *found = std::move(edge);
    };
    install(from, to, points); std::reverse(points.begin(), points.end()); install(to, from, points);
}

HouseNavigationGraph::HouseNavigationGraph(const HouseFloorplan& plan, const DoorLayer& doors,
        const CollisionWorld& world, std::uint64_t generation)
    : HouseNavigationGraph(plan, doors, world, generation, prepareHouseNavigationSpaces(plan)) {}

HouseNavigationGraph::HouseNavigationGraph(const HouseFloorplan& plan, const DoorLayer& doors,
        const CollisionWorld& world, std::uint64_t generation, const HouseNavigationSpaces& spaces)
    : generation_(generation) {
    build(plan, world, spaces, [&](std::size_t id) { return doors.present(id) ? &doors.panel(id) : nullptr; });
}

HouseNavigationGraph::HouseNavigationGraph(const HouseFloorplan& plan, const std::vector<DoorPanel>& exterior,
        const CollisionWorld& support) : generation_(0) {
    build(plan, support, prepareHouseNavigationSpaces(plan),
          [&](std::size_t id) { return id < exterior.size() ? &exterior[id] : nullptr; });
}

template<class Exterior>
void HouseNavigationGraph::build(const HouseFloorplan& plan, const CollisionWorld& world,
        const HouseNavigationSpaces& spaces, Exterior exterior) {
    rooms_.resize(plan.rooms.size());
    for (std::size_t room = 0; room < rooms_.size(); ++room) {
        auto& geometry = rooms_[room].geometry;
        geometry.polygon = plan.rooms[room].polygon; geometry.floor = plan.roomFloor(plan.rooms[room]);
        for (const auto& fixture : plan.rooms[room].fixtures) fixtures_.emplace_back(geometry.floor, fixture);
        geometry.space = spaces.at(room);
        if (geometry.space) continue;
        geometry.blocked = plan.rooms[room].fixtures;
        for (const auto& stair : plan.stairs) {
            if (std::abs(stair.bottom.y - geometry.floor) < .08f) geometry.blocked.push_back(stair.ramp);
            if (std::abs(stair.top.y - geometry.floor) < .08f) geometry.blocked.push_back(stair.opening);
        }
    }
    const auto attach = [&](std::size_t node, glm::vec3 normal, std::optional<glm::vec3> landing) {
        for (std::size_t room = 0; room < rooms_.size(); ++room) {
            if (plan.rooms[room].storey != nodes_[node].storey) continue;
            if (std::abs(rooms_[room].geometry.floor-nodes_[node].point.y)>.08f) continue;
            std::optional<glm::vec3> anchor;
            if (landing) {
                if (house_polygon::contains(rooms_[room].geometry.polygon, xz(*landing))) anchor = *landing;
            } else for (const float sign : {-1.f, 1.f}) {
                const auto point = nodes_[node].point + normal * (.45f * sign);
                if (house_polygon::contains(rooms_[room].geometry.polygon, xz(point))) anchor = point;
            }
            if (!anchor) continue;
            anchor->y = rooms_[room].geometry.floor + .004f;
            rooms_[room].members.push_back({node, *anchor});
        }
    };
    std::map<std::size_t, std::size_t> doorNodes;
    const auto addDoor = [&](std::size_t id, const DoorPanel& panel, std::size_t storey, float floor, bool street) {
        if (doorNodes.count(id)) return;
        // A lower leaf can sit higher than another doorway in the same wing.
        // Its drawn threshold must be reachable from the retained floor; a
        // projected graph node must not conceal a step beyond character reach.
        if (storey==HouseFloorplan::basementStorey &&
                std::abs(panel.center.y-panel.halfExtents.y-.01f-floor)>CharacterStepConfig{}.maxRise+.002f) return;
        auto point = panel.center; point.y = floor + .004f;
        const auto node = addNode({Kind::Door, point, storey, id});
        doorNodes.emplace(id, node); attach(node, panel.outward, std::nullopt);
        // Validation graphs only have the candidate's interior collision.
        // Resolve street access once the actual terrain and shell are present.
        if (street && generation_) {
            Entrance entrance{node, panel.outward, {}};
            const float bottom = panel.center.y - panel.halfExtents.y;
            if (streetDoorwayApproach(world, panel.center, panel.outward, bottom, &entrance.approach)
                    != DoorwayApproach::blocked) entrances_.push_back(std::move(entrance));
        }
    };
    for (const auto& door : plan.doors) addDoor(door.id, door.panel, door.storey, floorAt(plan, door.storey), false);
    for (const auto& room : plan.rooms)
        for (const auto id : room.entrances) if (const auto* panel = exterior(id))
            addDoor(id, *panel, room.storey, plan.roomFloor(room), true);
    for (const auto& stair : plan.stairs) {
        const auto bottom = addNode({Kind::RampBottom, stair.bottom, storeyAt(plan, stair.bottom.y), std::nullopt});
        const auto top = addNode({Kind::RampTop, stair.top, storeyAt(plan, stair.top.y), std::nullopt});
        const auto axis = glm::normalize(glm::vec3(stair.top.x - stair.bottom.x, 0, stair.top.z - stair.bottom.z));
        attach(bottom, {}, stair.bottom - axis * .45f); attach(top, {}, stair.top + axis * .45f);
        connect(bottom, top, {stair.bottom, stair.top}); ramps_.push_back({bottom, top, stair.ramp});
    }
    const auto passage = [&](std::size_t first,std::size_t second,glm::vec2 start,glm::vec2 end) {
        if (first>=rooms_.size() || second>=rooms_.size() || plan.rooms[first].storey!=plan.rooms[second].storey) return;
        if (std::abs(rooms_[first].geometry.floor-rooms_[second].geometry.floor)>.005f) return;
        if (rooms_[first].geometry.space && rooms_[first].geometry.space==rooms_[second].geometry.space) return;
        const auto edge=end-start;
        if (glm::length(edge)<.75f) return;
        const auto axis=glm::normalize(edge); const glm::vec2 normal(-axis.y,axis.x);
        for (const float fraction : {.5f,.4f,.6f,.3f,.7f,.2f,.8f,.1f,.9f}) {
            const auto point=start+edge*fraction;
            auto left=point-normal*.45f,right=point+normal*.45f;
            if (!(rooms_[first].geometry.walkable(left) && rooms_[second].geometry.walkable(right))) std::swap(left,right);
            if (!rooms_[first].geometry.walkable(left) || !rooms_[second].geometry.walkable(right)) continue;
            const float floor=rooms_[first].geometry.floor+.004f;
            const auto node=addNode({Kind::Door,{point.x,floor,point.y},plan.rooms[first].storey,std::nullopt});
            rooms_[first].members.push_back({node,{left.x,floor,left.y}});
            rooms_[second].members.push_back({node,{right.x,floor,right.y}});
            break;
        }
    };
    for (const auto& seam:plan.passages) passage(seam.firstRoom,seam.secondRoom,seam.a,seam.b);
    // Layouts without explicit common passages still use a panel-free
    // door node for each walkable opening.
    if (plan.kind == HouseFloorplan::Kind::BasicBuilding || plan.kind == HouseFloorplan::Kind::AuthoredPalace ||
        plan.kind == HouseFloorplan::Kind::AuthoredBuilding || plan.kind == HouseFloorplan::Kind::LowRiseBuilding) {
        for (const auto& seam : commonRoomPassages(plan))
            passage(seam.firstRoom, seam.secondRoom, seam.a, seam.b);
    }
    std::vector<std::vector<std::size_t>> sharedGroups;
    for (std::size_t room = 0; room < rooms_.size(); ++room) {
        auto& data = rooms_[room];
        std::vector<glm::vec2> anchors;
        for (const auto& member : data.members) anchors.push_back(xz(member.anchor));
        auto center = data.geometry.center(anchors, world);
        const bool supported=bool(center);
        if (!center) {
            glm::vec2 middle(0); for (const auto p : data.geometry.polygon) middle += p / float(data.geometry.polygon.size());
            center = glm::vec3(middle.x, data.geometry.floor + .004f, middle.y);
        }
        data.center = addNode({Kind::RoomCenter, *center, plan.rooms[room].storey, std::nullopt});
        if (!supported) continue;
        if (data.geometry.space) {
            auto group=std::find_if(sharedGroups.begin(),sharedGroups.end(),[&](const auto& entry) {
                return rooms_[entry.front()].geometry.space==data.geometry.space;
            });
            if (group==sharedGroups.end()) sharedGroups.push_back({room}); else group->push_back(room);
            continue;
        }
        data.members.push_back({data.center, *center});
        for (std::size_t a = 0; a < data.members.size(); ++a) for (std::size_t b = a + 1; b < data.members.size(); ++b) {
            const auto& first = data.members[a]; const auto& second = data.members[b];
            const auto kindA = nodes_[first.node].kind, kindB = nodes_[second.node].kind;
            if (kindA == Kind::Door && kindB == Kind::Door) continue;
            auto path = data.geometry.path(xz(first.anchor), xz(second.anchor));
            if (path.empty()) continue;
            std::vector<glm::vec3> points{nodes_[first.node].point};
            for (const auto point : path) append(points, point);
            append(points, nodes_[second.node].point); connect(first.node, second.node, std::move(points));
        }
    }
    for (const auto& group:sharedGroups) {
        const auto& geometry=rooms_[group.front()].geometry;
        std::vector<std::size_t> hubs;
        for (const auto room:group) {
            const auto center=rooms_[room].center;
            bool joined=false;
            for (const auto hub:hubs) {
                auto path=geometry.path(xz(nodes_[center].point),xz(nodes_[hub].point));
                if (path.empty()) continue;
                connect(center,hub,std::move(path)); joined=true; break;
            }
            if (!joined) hubs.push_back(center);
        }
        // Each actual walking component gets a room-center hub. Thin section
        // fringes no longer require fictional doors at construction cuts.
        // Separate clearance components still need their own real entrances.
        for (const auto room:group) for (const auto& member:rooms_[room].members) for (const auto hub:hubs) {
            auto path=geometry.path(xz(member.anchor),xz(nodes_[hub].point));
            if (path.empty()) continue;
            std::vector<glm::vec3> points{nodes_[member.node].point};
            for (const auto point:path) append(points,point);
            append(points,nodes_[hub].point); connect(member.node,hub,std::move(points));
        }
    }
}

bool HouseNavigationGraph::reachesAllRooms(const std::vector<std::size_t>& exteriorDoors) const {
    if (rooms_.empty() || exteriorDoors.empty()) return false;
    std::vector<bool> visited(nodes_.size());
    std::vector<std::size_t> pending;
    for (const auto id:exteriorDoors) {
        const auto node=std::find_if(nodes_.begin(),nodes_.end(),[&](const auto& entry) { return entry.kind==Kind::Door && entry.door==id; });
        if (node==nodes_.end()) return false;
        const auto index=static_cast<std::size_t>(node-nodes_.begin());
        if (edges_[index].empty()) return false;
        if (!visited[index]) { visited[index]=true; pending.push_back(index); }
    }
    for (std::size_t i=0;i<pending.size();++i) for (const auto& edge:edges_[pending[i]])
        if (!visited[edge.to]) { visited[edge.to]=true; pending.push_back(edge.to); }
    for (const auto& room:rooms_) if (!visited[room.center]) return false;
    return true;
}

std::optional<std::size_t> HouseNavigationGraph::roomAt(glm::vec3 point) const {
    std::optional<std::size_t> selected;
    float selectedFloor = -std::numeric_limits<float>::infinity(), nearest = std::numeric_limits<float>::max();
    for (std::size_t room = 0; room < rooms_.size(); ++room) {
        const auto& geometry = rooms_[room].geometry;
        if (!house_polygon::contains(geometry.polygon, xz(point))) continue;
        if (geometry.floor <= point.y + .02f) {
            if (geometry.floor > selectedFloor) { selected = room; selectedFloor = geometry.floor; }
        } else if (!std::isfinite(selectedFloor) && geometry.floor - point.y < nearest) {
            selected = room; nearest = geometry.floor - point.y;
        }
    }
    return selected;
}

bool HouseNavigationGraph::clearFloorSegment(glm::vec3 from, glm::vec3 to) const {
    const auto room = roomAt(from);
    if (!room) return false;
    const auto& geometry = rooms_[*room].geometry;
    return std::abs(geometry.floor - from.y) < .25f && std::abs(geometry.floor - to.y) < .25f &&
           geometry.clearSegment(xz(from), xz(to));
}

// Outdoor travel is only an estimate. Prefer a street-facing entrance
// over a shorter graph path that leaves the building in the way.
float HouseNavigationGraph::Entrance::cost(glm::vec3 sill, glm::vec3 outside) const {
    float distance = 0;
    auto previous = sill;
    for (const auto point : approach) {
        distance += glm::distance(previous, point);
        previous = point;
    }
    const float behind = std::max(0.f, -glm::dot(outside - sill, outward));
    return distance + 2.f * (glm::distance(previous, outside) + behind);
}

// A refreshed sighting can arrive halfway up a ramp, with the rest of the
// crowd close behind. Join the supported approach at the current depth.
// Check height too, since an actor beside a raised ramp can be under it.
std::size_t HouseNavigationGraph::Entrance::approachPointCount(glm::vec3 sill, glm::vec3 outside) const {
    auto start = sill;
    for (std::size_t i = 0; i < approach.size(); ++i) {
        const auto leg = approach[i] - start;
        const float t = glm::clamp(glm::dot(outside - start, leg) / glm::dot(leg, leg), 0.f, 1.f);
        if (glm::distance(outside, start + t * leg) < .3f) return i;
        start = approach[i];
    }
    return approach.size();
}

HouseNavigationGraph::Starts HouseNavigationGraph::indoorStarts(glm::vec3 from) const {
    Starts starts;
    for (const auto& ramp : ramps_) {
        if (!house_polygon::contains(ramp.polygon, xz(from))) continue;
        const auto bottom = nodes_[ramp.bottom].point, top = nodes_[ramp.top].point;
        const auto axis = xz(top - bottom);
        const float t = glm::clamp(glm::dot(xz(from - bottom), axis) / glm::dot(axis, axis), 0.f, 1.f);
        const auto projection = glm::mix(bottom, top, t);
        if (std::abs(projection.y - from.y) > .4f) continue;
        for (const auto node : {ramp.bottom, ramp.top}) starts[node] = {projection, nodes_[node].point};
    }
    if (starts.empty()) if (const auto room = roomAt(from)) {
        const auto center = rooms_[*room].center;
        auto path = rooms_[*room].geometry.path(xz(from), xz(nodes_[center].point));
        // A body already in an aperture has no wall clearance at the room's
        // polygon boundary. First use that doorway's known inward anchor.
        if (path.empty()) for (std::size_t candidate=0;candidate<rooms_.size() && path.empty();++candidate) {
            if (candidate!=*room && (!rooms_[*room].geometry.space || rooms_[*room].geometry.space!=rooms_[candidate].geometry.space)) continue;
            for (const auto& member:rooms_[candidate].members) {
                if (nodes_[member.node].kind!=Kind::Door || glm::distance(xz(from),xz(nodes_[member.node].point))>.2f) continue;
                auto inward=rooms_[*room].geometry.path(xz(member.anchor),xz(nodes_[center].point));
                if (!inward.empty()) {path={from};path.insert(path.end(),inward.begin(),inward.end());break;}
            }
        }
        if (!path.empty()) starts.emplace(center, std::move(path));
    }
    return starts;
}

HouseNavigationPath HouseNavigationGraph::route(glm::vec3 from, glm::vec3 sound,
        const HouseNavigationWaypoint* congested, HouseNavigationPath::Travel travel) const {
    using Travel = HouseNavigationPath::Travel;
    HouseNavigationPath result;
    result.travel = travel;
    if (travel != Travel::inside && entrances_.empty()) return result;
    if (travel != Travel::leaving) {
        result.room = roomAt(sound);
        if (!result.room) return result;
    }
    const auto none = nodes_.size();
    auto goal = result.room ? rooms_[*result.room].center : none;
    std::vector<float> distance(nodes_.size(), std::numeric_limits<float>::infinity());
    std::vector<std::size_t> previous(nodes_.size(), none), previousEdge(nodes_.size());
    Starts starts;
    if (travel == Travel::entering) {
        for (const auto& entrance : entrances_) {
            auto& points = starts[entrance.node];
            const auto sill = nodes_[entrance.node].point;
            const auto count = entrance.approachPointCount(sill, from);
            for (auto i = count; i > 0; --i) points.push_back(entrance.approach[i - 1]);
            points.push_back(sill);
            distance[entrance.node] = entrance.cost(sill, from);
            if (congested && congested->door && congested->door == nodes_[entrance.node].door)
                distance[entrance.node] += 12.f;
        }
    } else starts = indoorStarts(from);
    if (starts.empty()) return result;
    using Entry = std::pair<float, std::size_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> pending;
    for (const auto& [node, path] : starts) {
        if (travel != Travel::entering) {
            distance[node] = glm::distance(from, path.front());
            for (std::size_t i = 1; i < path.size(); ++i) distance[node] += glm::distance(path[i - 1], path[i]);
        }
        pending.emplace(distance[node], node);
    }
    while (!pending.empty()) {
        const auto [cost, node] = pending.top(); pending.pop();
        if (cost != distance[node]) continue;
        if (node == goal) break;
        for (std::size_t i = 0; i < edges_[node].size(); ++i) {
            const auto& edge = edges_[node][i];
            // A flight is keyed by its bottom node in both directions. Charge
            // once on entry, allowing a modest detour around a stalled crowd.
            const bool busy = congested && (congested->stair == edge.to ||
                (congested->door && congested->door == nodes_[edge.to].door));
            const float candidate = cost + edge.length + (busy ? 12.f : 0.f);
            if (candidate < distance[edge.to]) {
                distance[edge.to] = candidate; previous[edge.to] = node;
                previousEdge[edge.to] = i; pending.emplace(distance[edge.to], edge.to);
            }
        }
    }
    const Entrance* exit = nullptr;
    if (travel == Travel::leaving) {
        float best = std::numeric_limits<float>::infinity();
        for (const auto& entrance : entrances_) {
            const float cost = distance[entrance.node] + entrance.cost(nodes_[entrance.node].point, sound);
            if (cost < best) {
                best = cost;
                goal = entrance.node;
                exit = &entrance;
            }
        }
        if (!exit) return result;
    }
    if (!std::isfinite(distance[goal])) return result;
    std::vector<std::size_t> sequence;
    for (auto node = goal; node != none; node = previous[node]) sequence.push_back(node);
    std::reverse(sequence.begin(), sequence.end());
    const auto add = [&](glm::vec3 point, std::optional<std::size_t> door = std::nullopt) {
        if (!result.points.empty() && glm::distance(result.points.back().point, point) < .0001f) {
            if (door) result.points.back().door = door;
        } else result.points.push_back({point, door});
    };
    for (const auto point : starts.at(sequence.front())) add(point);
    if (travel == Travel::entering) result.points.back().door = nodes_[sequence.front()].door;
    // A route may start partway up a flight. Its two directions share the
    // bottom node as the reservation key.
    for (const auto& ramp : ramps_)
        if (sequence.front() == ramp.bottom || sequence.front() == ramp.top)
            result.points.back().stair = ramp.bottom;
    for (std::size_t i = 1; i < sequence.size(); ++i) {
        const auto& edge = edges_[sequence[i - 1]][previousEdge[sequence[i]]];
        for (std::size_t p = 0; p < edge.points.size(); ++p)
            add(edge.points[p], p + 1 == edge.points.size() ? nodes_[sequence[i]].door : std::nullopt);
        const auto a = sequence[i - 1], b = sequence[i];
        // A flat landing can also connect the top of one flight to the
        // bottom of another. Only reserve an actual centerline traversal.
        if (nodes_[a].kind == Kind::RampBottom || nodes_[a].kind == Kind::RampTop) {
            for (const auto& ramp : ramps_)
                if ((a == ramp.bottom && b == ramp.top) || (a == ramp.top && b == ramp.bottom))
                    result.points.back().stair = ramp.bottom;
        }
    }
    if (exit) {
        const auto count = exit->approachPointCount(nodes_[goal].point, sound);
        // Even a target on the doorstep needs a waypoint beyond the panel.
        for (std::size_t i = 0; i < std::max<std::size_t>(1, count); ++i) add(exit->approach[i]);
    }
    return result;
}

bool HouseNavigationGraph::fixtureBlocksApproach(glm::vec3 from, glm::vec3 observed) const {
    return std::any_of(fixtures_.begin(), fixtures_.end(),
                       [&](const auto& fixture) { return fixture.blocks(from, observed); });
}

HouseNavigationPath HouseNavigationGraph::pursuit(glm::vec3 from, glm::vec3 observed, glm::vec2 velocity,
        const HouseNavigationWaypoint* congested, HouseNavigationPath::Travel travel) const {
    using Travel = HouseNavigationPath::Travel;
    if (travel == Travel::leaving) {
        auto result = route(from, observed, congested, travel);
        shortenApproach(result, from);
        return result;
    }
    const auto sighting = observed;
    // A position in the stair opening would otherwise select the room below.
    // Follow the observed travel direction at most as far as the next landing.
    for (const auto& ramp : ramps_) {
        if (!house_polygon::contains(ramp.polygon, xz(observed))) continue;
        const auto bottom = nodes_[ramp.bottom].point, top = nodes_[ramp.top].point;
        const auto axis = xz(top - bottom);
        const float t = glm::clamp(glm::dot(xz(observed - bottom), axis) / glm::dot(axis, axis), 0.f, 1.f);
        if (std::abs(glm::mix(bottom.y, top.y, t) - observed.y) > .4f) continue;
        const auto direction = glm::normalize(axis);
        const float along = glm::dot(velocity, direction);
        const bool ascending = std::abs(along) > .1f ? along > 0 : from.y <= observed.y;
        const auto offset = glm::vec3(direction.x, 0, direction.y) * .45f;
        observed = ascending ? top + offset : bottom - offset;
        break;
    }
    auto goal = roomAt(observed);
    // Finish an observed door crossing even if the last sighting was on
    // the near side of the panel. Either room can own the boundary point.
    if (observed == sighting && glm::dot(velocity, velocity) > .01f &&
        (!goal || !rooms_[*goal].geometry.walkable(xz(observed)))) {
        for (const auto& room : rooms_) for (const auto& member : room.members) {
            const auto& node = nodes_[member.node];
            if (node.kind == Kind::Door && glm::distance(node.point, sighting) < .6f &&
                glm::dot(xz(member.anchor - node.point), velocity) > .05f) {
                observed = member.anchor;
                goal = roomAt(observed);
            }
        }
    }
    if (!goal) return {};
    const auto& geometry = rooms_[*goal].geometry;
    if (std::abs(geometry.floor - observed.y) > .4f) return {};
    const bool sameFloor = travel == Travel::inside && observed == sighting && std::abs(from.y - observed.y) < .25f;
    if (std::abs(from.y - geometry.floor) < .25f && geometry.walkable(xz(from))) {
        if (observed == sighting && geometry.clearSegment(xz(from), xz(observed)))
            return {goal, {}, sameFloor && !fixtures_.empty()};
        const auto local = geometry.path(xz(from), xz(observed));
        if (!local.empty()) {
            HouseNavigationPath result{goal, {}, sameFloor && fixtureBlocksApproach(from, observed)};
            for (const auto point : local) result.points.push_back({point, {}});
            return result;
        }
    }
    // Keep doorway and stair guidance for ordinary crossings. Only a fixed
    // fixture across the approach warrants a new same-floor graph route.
    if (sameFloor) {
        if (fixtures_.empty()) return {};
        if (!fixtureBlocksApproach(from, observed)) return {goal, {}, true};
        const auto start = roomAt(from);
        if (!start || start == goal) return {};
    }
    auto result = route(from, observed, congested, travel);
    if (result.points.empty()) return {};
    shortenApproach(result, from);
    finishInRoom(result, from, observed);
    result.checkFixtures = sameFloor;
    return result;
}

void HouseNavigationGraph::clearDoorTurn(HouseNavigationPath& path, std::size_t anchor, const DoorLayer& doors) const {
    auto& points = path.points;
    if (!anchor || anchor + 1 >= points.size() || points[anchor + 1].stair || points[anchor + 1].door) return;
    const auto id = points[anchor - 1].door;
    if (!id || !doors.present(*id) || std::abs(doors.angle(*id)) < glm::radians(40.f)) return;
    const auto from = points[anchor].point, to = points[anchor + 1].point;
    const auto& panel = doors.panel(*id);
    const auto hinge = xz(panel.hinge);
    // The draw transform includes the map node. The physics body's local
    // origin gives the panel center directly in world space.
    const auto center = xz(doors.pointState(*id, glm::vec3(0)).point);
    const auto end = center * 2.f - hinge;
    const auto normal = glm::normalize(glm::vec2(end.y - hinge.y, hinge.x - end.x)) * panel.halfExtents.z;
    const std::vector<glm::vec2> leaf{hinge - normal, end - normal, end + normal, hinge + normal};
    if (!HouseNavigationObstacle(from.y, leaf).blocks(from, to)) return;
    const auto room = roomAt(from);
    if (!room) return;
    // Local to this crossing. The next actor may find the panel elsewhere.
    auto space = rooms_[*room].geometry;
    space.blocked.push_back(leaf);
    auto start = xz(from);
    if (!space.walkable(start)) {
        // The moving panel can graze the anchor's clearance margin. Sample
        // away from its face within the existing 7 cm arrival tolerance.
        const auto away = glm::dot(start - center, normal) > 0 ? normal : -normal;
        const auto offset = start + glm::normalize(away) * .06f;
        if (!rooms_[*room].geometry.clearSegment(start, offset)) return;
        start = offset;
    }
    const auto detour = space.path(start, xz(to));
    if (detour.size() <= 2) return;
    points.insert(points.begin() + anchor + 1, detour.size() - 2, HouseNavigationWaypoint{});
    for (std::size_t i = 1; i + 1 < detour.size(); ++i) points[anchor + i].point = detour[i];
}

void HouseNavigationGraph::shortenApproach(HouseNavigationPath& path, glm::vec3 from) const {
    auto& points = path.points;
    const auto first = std::find_if(points.begin(), points.end(), [](const auto& p) { return p.door || p.stair; });
    if (first != points.end()) {
        const auto anchors = first->stair ? 2 : 1;
        const auto room = roomAt(from);
        if (room && first - points.begin() >= anchors) {
            const auto entry = first - anchors;
            const auto lead = rooms_[*room].geometry.path(xz(from), xz(entry->point));
            if (!lead.empty() && std::abs(lead.front().y - from.y) < .25f) {
                points.erase(points.begin(), entry);
                points.insert(points.begin(), lead.size() - 1, HouseNavigationWaypoint{});
                for (std::size_t i = 0; i + 1 < lead.size(); ++i) points[i].point = lead[i];
            }
        }
    }
}

bool HouseNavigationGraph::finishInRoom(HouseNavigationPath& path, glm::vec3 from, glm::vec3 destination) const {
    auto& points = path.points;
    if (!path.room || points.empty()) return false;
    const auto& geometry = rooms_[*path.room].geometry;
    const auto last = std::find_if(points.rbegin(), points.rend(), [](const auto& p) { return p.door || p.stair; });
    auto exit = last.base();
    if (exit == points.end()) return false;
    // Keep the exit anchor. A route through unmarked open passages may
    // still require the whole path to join the destination's walking space.
    const bool local = exit == points.begin() && std::abs(geometry.floor - from.y) < .25f &&
                       geometry.walkable(xz(from));
    if (exit == points.begin() && !local) exit = points.end() - 1;
    const auto tail = geometry.path(xz(local ? from : exit->point), xz(destination));
    if (tail.empty()) return false;
    points.erase(local ? points.begin() : exit + 1, points.end());
    for (std::size_t i = local ? 0 : 1; i < tail.size(); ++i) points.push_back({tail[i], {}});
    return true;
}

} // namespace viewer
