#include "item_previews.hpp"
#include "inventory/player_inventory.hpp"
#include "ground_items.hpp"
#include <RmlUi/Core.h>

namespace viewer {
std::string itemPreviewMarkup(const std::string& item, int rotation, bool ground) {
    return "<div class='item-preview-frame'><img class='item-preview' data-preview-rotation='"+std::to_string(rotation)+"' data-preview-"+
        std::string(ground ? "ground" : "item")+"='"+Rml::StringUtilities::EncodeRml(item)+"' /></div>";
}
ItemPreviewsUi::ItemPreviewsUi(std::filesystem::path weapons, std::filesystem::path prepared, std::filesystem::path cache)
    : cache_(std::move(weapons),std::move(prepared),std::move(cache)) {}
void ItemPreviewsUi::discover(const PlayerInventory& inventory, const std::vector<GroundItem>& ground) {
    items_.clear(); ground_.clear();
    // All carried items are discovered even while their storage page is closed.
    for (const auto& [id,item] : inventory.items()) items_.emplace(id,cache_.request(item));
    for (const auto& [id,item] : inventory.shortcutItems())
        if (item.crafted() && !inventory.shortcutGround(id)) items_.emplace(id,cache_.request(item));
    for (const auto& entry : ground) ground_.emplace(std::to_string(entry.id),cache_.request(entry.item));
    std::set<std::string> active;
    for (const auto& [id,key] : items_) { (void)id; active.insert(key); }
    for (const auto& [id,key] : ground_) { (void)id; active.insert(key); }
    cache_.retain(active);
    cache_.advance();
}
void ItemPreviewsUi::bind(Rml::ElementDocument& document) {
    // Pointer handling can resize/move a drag ghost or rebuild a drawer in this
    // frame. Fit the image to that final layout, including after viewport changes.
    document.UpdateDocument();
    Rml::ElementList images;
    document.GetElementsByClassName(images,"item-preview");
    for (auto* image : images) {
        const auto item = image->GetAttribute<Rml::String>("data-preview-item", "");
        const auto ground = image->GetAttribute<Rml::String>("data-preview-ground", "");
        const auto& keys = ground.empty() ? items_ : ground_;
        const auto found = keys.find(ground.empty() ? item : ground);
        const auto source = found == keys.end() || !cache_.image(found->second) ? "" : "item-preview://"+found->second;
        if (image->GetAttribute<Rml::String>("src", "") != source) {
            if (source.empty()) image->RemoveAttribute("src");
            else image->SetAttribute("src",source);
        }
        const auto* raster = found == keys.end() ? nullptr : cache_.image(found->second);
        if (!raster) continue;
        const auto size = image->GetParentNode()->GetBox().GetSize(Rml::BoxArea::Content);
        const int rotation = image->GetAttribute<int>("data-preview-rotation",0);
        const bool quarter = rotation == 90 || rotation == 270;
        const float scale = std::min(size.x / (quarter ? raster->height : raster->width),
            size.y / (quarter ? raster->width : raster->height));
        const float width = raster->width*scale, height = raster->height*scale;
        const auto layout = std::to_string(size.x)+":"+std::to_string(size.y)+":"+
            std::to_string(width)+":"+std::to_string(height)+":"+std::to_string(rotation);
        if (image->GetAttribute<Rml::String>("data-preview-layout", "") == layout) continue;
        image->SetAttribute("data-preview-layout",layout);
        for (const auto& [id,value] : {std::pair{Rml::PropertyId::Width,width}, {Rml::PropertyId::Height,height},
                {Rml::PropertyId::Left,(size.x-width)*.5f}, {Rml::PropertyId::Top,(size.y-height)*.5f}})
            image->SetProperty(id,Rml::Property(value,Rml::Unit::PX));
        image->SetProperty("transform","rotate("+std::to_string(rotation)+"deg)");
    }
}
}
