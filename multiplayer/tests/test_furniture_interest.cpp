#include "inventory_state.hpp"
#include "furniture.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool contains(const std::vector<multiplayer::GroundItemState>& state, std::uint64_t id) {
    return std::any_of(state.begin(), state.end(), [&](const auto& entry) { return entry.id == id; });
}
std::vector<std::uint64_t> ids(const std::vector<multiplayer::GroundItemState>& state) {
    std::vector<std::uint64_t> result;
    for (const auto& entry : state) result.push_back(entry.id);
    require(std::is_sorted(result.begin(), result.end()), "Ground snapshots must retain stable ID order");
    return result;
}

void crowdedHouses() {
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    const auto& pillow = viewer::furnitureItem(viewer::FurnitureKind::Pillow);
    std::uint64_t first = 0, farthest = 0;
    for (int index = 0; index < 520; ++index) {
        const auto id = ground.add(pillow, 0, {}, {30 + index * .02f, .2f, 0});
        if (!index) first = id;
        farthest = id;
    }
    const auto chair = ground.add(viewer::furnitureItem(viewer::FurnitureKind::Chair), 0, {}, {1, .5f, 0});
    const auto outside = ground.add(pillow, 0, {}, {81, .2f, 0});
    const auto nearby = multiplayer::captureGround(ground, {});
    require(nearby.size() == 512, "Crowded furniture must respect the ground snapshot limit");
    require(contains(nearby, chair) && contains(nearby, first) && !contains(nearby, farthest),
            "Nearby furniture added after the old population must displace its farthest records");
    require(!contains(nearby, outside), "Furniture outside interest range must remain excluded");
    const auto initialIds = ids(nearby);
    require(initialIds == ids(multiplayer::captureGround(ground, {})), "Repeated snapshots must select the same furniture deterministically");
    require(initialIds == ids(multiplayer::captureGround(ground, {.001f, 0, 0})),
            "Small observer motion must not reorder unchanged membership");

    const auto moved = multiplayer::captureGround(ground, {80, 0, 0});
    require(moved.size() == 512 && contains(moved, farthest) && contains(moved, outside) && !contains(moved, chair),
            "Observer movement must select the nearer household objects");
    require(ids(moved) != initialIds, "Observer movement must refresh ground interest membership");

    // Dense body removal swaps the last entry into the erased slot. Publishing
    // ID order must not expose that owner-internal reordering to clients.
    require(ground.erase(first), "Fixture must remove an old furniture object");
    const auto removed = multiplayer::captureGround(ground, {});
    require(!contains(removed, first) && contains(removed, chair), "Removed furniture must leave the selected set");
    ids(removed);
}

void distanceTies() {
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    const auto& pillow = viewer::furnitureItem(viewer::FurnitureKind::Pillow);
    for (int index = 0; index < 510; ++index) ground.add(pillow, 0, {}, {1, .2f, 0});
    const auto earlier = ground.add(pillow, 0, {}, {10, .2f, 0});
    const auto later = ground.add(pillow, 0, {}, {-10, .2f, 0});
    const auto close = ground.add(pillow, 0, {}, {2, .2f, 0});
    const auto snapshot = multiplayer::captureGround(ground, {});
    require(snapshot.size() == 512 && contains(snapshot, earlier) && !contains(snapshot, later) && contains(snapshot, close),
            "Equal-distance selection at the cap must prefer the lower stable ID");
    ids(snapshot);
}
}

int main() {
    try {
        crowdedHouses();
        distanceTies();
        std::cout << "Furniture interest tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
