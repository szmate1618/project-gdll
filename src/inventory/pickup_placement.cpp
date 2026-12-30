#include "pickup_placement.hpp"
#include "inventory_access.hpp"
#include <algorithm>
#include <limits>

namespace viewer {
bool canMergePickup(const PlayerInventory& inventory, const Item& item, int quantity, const std::string& targetId) {
    const auto* target = inventory.find(targetId);
    return target && itemStacksCompatible(item, *target) &&
        quantity <= target->inventory().maxStack - inventory.quantity(targetId);
}

std::optional<ItemPlacement> pickupPlacement(const PlayerInventory& inventory, const Item& item, int quantity) {
    if (inventory.held()) return {};
    std::optional<ItemPlacement> best;
    double bestSeconds = std::numeric_limits<double>::infinity();
    if (item.inventory().stackable) {
        for (const auto& [reference, container] : inventory.layout()) {
            if (!inventoryItemAllowed(container.grid, item)) continue;
            for (const auto& target : container.items) {
                if (!canMergePickup(inventory, item, quantity, target.item)) continue;
                const double seconds = inventoryAccess(container, target).seconds;
                if (seconds < bestSeconds) {
                    bestSeconds = seconds;
                    best = inventory.placements().at(target.item);
                }
            }
        }
    }

    for (const auto& [reference, container] : inventory.layout()) {
        const auto& grid = container.grid;
        if (!inventoryItemAllowed(grid, item)) continue;
        for (int rotation : {0, 90}) {
            if (rotation && item.inventory().width == item.inventory().height) break;
            auto rect = inventoryRectangle(item, {"", 0, 0, rotation});
            if (!inventoryRectangleFits(grid, rect)) continue;
            // A foreign stack may share an ID with a carried stack until insertion.
            // None of the carried items should be excluded from this score.
            rect.item.clear();
            const double lowerBound = inventoryAccessRange(grid, rect.height).best;
            for (rect.x = 0; rect.x <= grid.width - rect.width && bestSeconds > lowerBound; ++rect.x) {
                for (rect.y = 0; rect.y <= grid.height - rect.height; ++rect.y) {
                    if (!inventory.allowsPickup(reference, rect, item)) continue;
                    if (std::any_of(container.items.begin(), container.items.end(), [&](const auto& other) {
                            return inventoryRectanglesOverlap(rect, other);
                        })) continue;
                    const double seconds = inventoryAccess(container, rect).seconds;
                    if (seconds < bestSeconds) {
                        bestSeconds = seconds;
                        best = ItemPlacement{reference, rect.x, rect.y, rotation};
                    }
                    // At fixed x, moving down can only add obstruction and lose support.
                    // A fixed-time pocket reaches its lower bound on the first fit.
                    break;
                }
            }
        }
    }
    return best;
}
} // namespace viewer
