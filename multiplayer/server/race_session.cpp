#include "race_session.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
bool overlappingStarts(const std::pair<glm::vec3,glm::quat>& first,
                       const std::pair<glm::vec3,glm::quat>& second, glm::vec3 dimensions) {
    const auto axis = [](glm::quat rotation, glm::vec3 local) {
        const auto world = rotation * local;
        return glm::vec2(world.x,world.z);
    };
    const std::array<glm::vec2,2> a{axis(first.second,{1,0,0}),axis(first.second,{0,0,1})};
    const std::array<glm::vec2,2> b{axis(second.second,{1,0,0}),axis(second.second,{0,0,1})};
    const auto delta3 = second.first-first.first;
    const glm::vec2 delta(delta3.x,delta3.z), half(dimensions.x*.5f,dimensions.z*.5f);
    for (const auto direction : {a[0],a[1],b[0],b[1]}) {
        const float radiusA = std::abs(glm::dot(direction,a[0]))*half.x + std::abs(glm::dot(direction,a[1]))*half.y;
        const float radiusB = std::abs(glm::dot(direction,b[0]))*half.x + std::abs(glm::dot(direction,b[1]))*half.y;
        if (std::abs(glm::dot(delta,direction)) > radiusA+radiusB+.05f) return false;
    }
    return true;
}
glm::vec3 startingCenter(const Scene& scene, const viewer::RaceStart& start, glm::quat rotation,
                         const viewer::VehicleConfig& vehicle) {
    const auto low = scene.model.boundsMin.y - 2, high = scene.model.boundsMax.y + 2;
    const auto support = scene.collision->groundAt(start.position.x, start.position.y, low, high);
    if (!support || support->normal.y < .8f) throw std::runtime_error("Race starting position has no supported ground");
    const glm::vec3 ground(start.position.x, support->height, start.position.y);
    float highest = support->height;
    const auto half = vehicle.dimensions * .5f;
    for (float x : {-half.x, 0.f, half.x}) for (float z : {-half.z, 0.f, half.z}) {
        const auto sample = ground + rotation * glm::vec3(x, 0, z);
        const auto hit = scene.collision->groundAt(sample.x, sample.z, low, high);
        if (!hit || hit->normal.y < .8f)
            throw std::runtime_error("Race starting car needs a clear, supported footprint");
        const glm::vec3 supported(sample.x,hit->height,sample.z);
        if (scene.collision->insideBuilding(supported, .1f, vehicle.dimensions.y))
            throw std::runtime_error("Race starting car needs a clear, supported footprint");
        for (const auto& contact : scene.collision->contacts(supported + glm::vec3(0,.05f,0), .12f, vehicle.dimensions.y))
            if (contact.depth > .02f && contact.normal.y < .7f)
                throw std::runtime_error("Race starting car overlaps an obstacle");
        highest = std::max(highest,hit->height);
    }
    // Keep the initial horizontal car above the entire supported footprint;
    // gravity and suspension then settle it onto the unchanged terrain.
    return {ground.x,highest+viewer::vehiclePivotHeight,ground.z};
}
}
RaceSession::RaceSession(Scene& scene) : scene_(scene) {
    const auto& race = *scene_.race;
    viewer::validateRaceScenarioConfig(race);
    if (scene_.vehicles->count()) throw std::runtime_error("Race grid requires its own vehicle population");
    std::size_t type = 0;
    while (type < scene_.vehicles->typeCount() && scene_.vehicles->typeConfig(type).id != race.vehicle) ++type;
    if (type == scene_.vehicles->typeCount()) throw std::runtime_error("Race vehicle is not installed: " + race.vehicle);
    // Validate every starting pose before creating any car, so an earlier car
    // cannot become another slot's ground support.
    std::vector<std::pair<glm::vec3, glm::quat>> starts;
    for (const auto& start : race.starts) {
        const auto rotation = glm::angleAxis(glm::radians(-90.f - start.yawDegrees), glm::vec3(0,1,0));
        starts.push_back({startingCenter(scene_, start, rotation, scene_.vehicles->typeConfig(type)), rotation});
    }
    for (std::size_t a=0;a<starts.size();++a) for (std::size_t b=a+1;b<starts.size();++b)
        if (overlappingStarts(starts[a],starts[b],scene_.vehicles->typeConfig(type).dimensions))
            throw std::runtime_error("Race starting cars overlap; increase grid spacing");
    for (const auto& [center, rotation] : starts) {
        const auto car = scene_.vehicles->add(center, rotation, type);
        grid_.push_back(scene_.vehicles->pose(car));
    }
}
void RaceSession::join(std::uint32_t player, VehicleSeats& seats, viewer::FPSController& controller,
                       viewer::Camera& camera, double now) {
    std::size_t slot = 0;
    while (slot < grid_.size() && (seats.occupied(slot) || std::any_of(players_.begin(), players_.end(), [&](const auto& entry) {
        return entry.second.slot == slot;
    }))) ++slot;
    if (slot == grid_.size()) throw std::runtime_error("Race starting grid is full");
    scene_.vehicles->setDriven(slot, false);
    scene_.vehicles->setPose(slot, grid_[slot], glm::vec3(0));
    seats.assign(player, slot, 0, controller, camera);
    const auto position = glm::vec2(grid_[slot].chassis.center.x, grid_[slot].chassis.center.z);
    players_.emplace(player, Participant{slot, RaceProgressTracker(*scene_.race, position, now)});
}
void RaceSession::leave(std::uint32_t player) { players_.erase(player); }
void RaceSession::update(double now, const VehicleSeats& seats) {
    for (auto& [id, player] : players_) {
        const auto position = scene_.vehicles->pose(player.slot).chassis.center;
        player.progress.update({position.x, position.z}, now, seats.car(id) == player.slot && seats.seat(id) == 0);
    }
}
std::optional<RaceProgress> RaceSession::progress(std::uint32_t player) const {
    const auto found = players_.find(player);
    return found == players_.end() ? std::nullopt : std::optional<RaceProgress>(found->second.progress.state());
}
} // namespace multiplayer
