#pragma once
#include "race_progress.hpp"
#include "vehicle_seats.hpp"
#include <map>

namespace multiplayer {
// Authority owns a fixed grid of cars and reusable participant slots. Player
// IDs remain monotonic and are deliberately independent of grid indices.
class RaceSession {
public:
    explicit RaceSession(Scene& scene);
    void join(std::uint32_t player, VehicleSeats& seats, viewer::FPSController& controller,
              viewer::Camera& camera, double now);
    void leave(std::uint32_t player);
    void update(double now, const VehicleSeats& seats);
    std::optional<RaceProgress> progress(std::uint32_t player) const;
private:
    struct Participant { std::size_t slot; RaceProgressTracker progress; };
    Scene& scene_;
    std::vector<viewer::VehiclePose> grid_;
    std::map<std::uint32_t, Participant> players_;
};
} // namespace multiplayer
