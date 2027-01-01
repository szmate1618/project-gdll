#pragma once

#include "doorway.hpp"

#include <optional>
#include <unordered_map>
#include <vector>

namespace viewer {
class CollisionWorld;

// Static exterior geometry only. Live panel angles and bodies still gate
// actual movement. The side is relative to the aperture's right vector.
enum class DoorwayApproach { blocked, direct, leftRamp, rightRamp };
// Optional supported waypoints run from the threshold out to the street.
DoorwayApproach streetDoorwayApproach(const CollisionWorld& world,glm::vec3 center,
                                      glm::vec3 outward,float bottom,
                                      std::vector<glm::vec3>* waypoints = nullptr);

// Simulation-thread local passage coordination, owned by one actor population.
// It neither changes behavior targets nor opens doors. Only direct movers
// request passage; stale requests expire, including actors entering attacks.
class DoorwayGuidance {
public:
    DoorwayGuidance(float radius, float height, bool canPushDoors = false)
        : bodyRadius_(radius), bodyHeight_(height), canPushDoors_(canPushDoors) {}
    void beginStep(float seconds);
    void erase(std::size_t id);
    void reset();
    bool hasRequest(std::size_t id) const { return requests_.count(id) != 0; }
    std::optional<glm::vec3> destination(std::size_t id, glm::vec3 feet,
                                         glm::vec3 target, const CollisionWorld& world);

private:
    float bodyRadius_, bodyHeight_;
    bool canPushDoors_;
    struct Key {
        std::uint64_t source;
        std::size_t door;
        bool operator==(const Key& other) const { return source == other.source && door == other.door; }
    };
    struct Hash { std::size_t operator()(const Key& key) const; };
    struct Request {
        Key key;
        glm::vec3 feet;
        float entrySide, yieldSide;
        std::uint64_t step;
        double yieldUntil = 0;
        std::size_t slot;
        DoorwayApproach approach = DoorwayApproach::direct;
        unsigned rampPoint = 0;
    };
    struct Passage {
        DoorwayAperture opening;
        std::vector<std::size_t> members;
        std::optional<std::size_t> owner;
        bool committed = false;
        float bestProgress = 0;
        double progressSeconds = 0;
    };
    void reserve(Passage& passage, std::size_t owner);
    std::unordered_map<std::size_t, Request> requests_;
    std::unordered_map<Key, Passage, Hash> passages_;
    std::uint64_t step_ = 0;
    double seconds_ = 0;
};

} // namespace viewer
