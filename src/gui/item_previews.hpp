#pragma once

#include "item_preview.hpp"
#include "inventory/item_id.hpp"

namespace Rml { class ElementDocument; }
namespace viewer {
class PlayerInventory;
struct GroundItem;
// Item images use separate attributes so their child elements do not interfere
// with storage hit tests, ground IDs, hotbar bindings or drag ownership.
std::string itemPreviewMarkup(ItemId item, int rotation = 0, bool ground = false);
class ItemPreviewsUi {
public:
    ItemPreviewsUi(std::filesystem::path weapons, std::filesystem::path prepared, std::filesystem::path cache);
    void discover(const PlayerInventory& inventory, const std::vector<GroundItem>& ground);
    void advance() { cache_.advance(); }
    void bind(Rml::ElementDocument& document);
    const ImageData* image(const std::string& key) const { return cache_.image(key); }
private:
    ItemPreviewCache cache_;
    std::map<ItemId,std::string> items_, ground_;
};
}
