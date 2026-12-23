#pragma once

#include <cstddef>
#include <vector>

namespace viewer {
struct StorageEquipment;

// All measurements are in loadout design dp. Indices address the supplied
// equipment and its slots, never the items currently occupying the grids.
struct BodyPocket {
    std::size_t slot;
    int left = 0, top = 0; // Relative to the gear card.
};

struct BodyStorageCard {
    std::size_t equipment;
    std::vector<BodyPocket> pockets;
    int left = 0, top = 0, width = 0, height = 0;
};

struct BodyStorageLayout {
    static constexpr int width = 348, viewportHeight = 376;
    static constexpr double figureScale = 1.5;
    int cell = 0, height = viewportHeight;
    std::vector<BodyStorageCard> cards;
};

BodyStorageLayout layoutBodyStorage(const std::vector<StorageEquipment>& equipment);
} // namespace viewer
