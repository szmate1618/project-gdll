#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace viewer {

struct BackpackAccessConfig {
    double obstructionTimePerCell = 0; // Seconds added per obstruction score point.
    double supportTimePerCell = 0; // Seconds subtracted per support score point.
};
struct StorageGrid {
    int width = 0;
    int height = 0;
    double accessTime = 0; // Seconds to access this compartment, independent of cell.
    // Empty accepts any item; otherwise at least one item tag must match.
    std::vector<std::string> allowedTags{};
    // Only main backpack grids use occupancy-dependent access times.
    std::optional<BackpackAccessConfig> backpackAccess{};
};

// Position on the standing wearer. X runs from their left hand (-1) to
// their right (+1), Y from crown (0) to soles (1).
struct StorageBodyAnchor {
    double x, y;
};

struct StorageSlot {
    std::string id;
    std::string name;
    // At a body anchor these order the pockets across and down the gear.
    // Otherwise they are normalized panel coordinates (right and down).
    double x = 0;
    double y = 0;
    StorageGrid grid;
    std::optional<StorageBodyAnchor> bodyAnchor{}; // Resolved from gear or slot.
};

struct StorageEquipment {
    std::string id;
    std::string name;
    std::vector<StorageSlot> slots;
};

struct StorageBackpack : StorageEquipment {
    StorageGrid grid;
};

struct StorageLoadout {
    std::vector<StorageEquipment> equipment;
    std::optional<StorageBackpack> backpack;
};

// Reads catalogs and resolves loadout.toml once. Throws with file/field context
// for invalid definitions or references. No connection to weapon ownership.
StorageLoadout loadStorageLoadout(const std::filesystem::path& directory);

} // namespace viewer
