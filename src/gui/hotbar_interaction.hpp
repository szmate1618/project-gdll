#pragma once

#include "hud_pointer.hpp"
#include "inventory/inventory_action.hpp"
#include <vector>

namespace Rml { class ElementDocument; }
namespace viewer {
class PlayerInventory;
struct PresentationViewport;
// Edits shortcuts without transferring storage ownership. InventoryInteraction
// handles binding a cursor-held item after restoring its original placement.
class HotbarInteraction {
public:
    HotbarInteraction(Rml::ElementDocument& document, PlayerInventory& inventory);
    bool process(const HudPointerEvent& event, int width, int height, const PresentationViewport& presentation, bool busy);
    std::vector<InventoryDragAction> takeActions();
    void cancel();
    bool pendingActions() const { return !actions_.empty(); }
private:
    void assign(int slot, const std::string& reference);
    Rml::ElementDocument& document_;
    PlayerInventory& inventory_;
    std::vector<InventoryDragAction> actions_;
    std::string selected_, pressed_;
    int source_ = -1;
    float x_ = 0, y_ = 0;
};
}
