#pragma once

#include "model.hpp"
#include "inventory/item.hpp"
#include <deque>
#include <set>

namespace viewer {
// Transparent, fixed-light orthographic photographs of opaque item geometry.
// CPU rendering is shared by offline preparation and the runtime queue; no GL
// context, scene lighting, physics pose, server or image-generation service.
std::string itemPreviewKey(const Model& model, int columns, int rows);
ImageData renderItemPreview(const Model& model, int columns, int rows);
bool readItemPreview(const std::filesystem::path& path, ImageData& image);
void writeItemPreview(const std::filesystem::path& path, const ImageData& image);

class ItemPreviewModels {
public:
    explicit ItemPreviewModels(std::filesystem::path weapons) : weapons_(std::move(weapons)) {}
    Model model(const Item& item);
private:
    std::filesystem::path weapons_;
    std::map<std::string, Model> native_;
};

// Owns appearance snapshots, never live inventory pointers. Jobs execute on the
// client's UI thread, at most one new raster per advance(). Disk caching is best
// effort; images remain usable in memory when userdata is not writable.
class ItemPreviewCache {
public:
    ItemPreviewCache(std::filesystem::path weapons, std::filesystem::path prepared, std::filesystem::path cache);
    std::string request(const Item& item);
    bool advance();
    void retain(const std::set<std::string>& active); // Bound inactive in-memory rasters; disk cache remains reusable.
    const ImageData* image(const std::string& key) const;
    std::size_t pending() const { return queue_.size(); }
private:
    struct Entry {
        Model model;
        int columns = 1, rows = 1;
        ImageData image;
    };
    ItemPreviewModels models_;
    std::filesystem::path prepared_, cache_;
    std::map<std::string, std::string> appearances_; // Process-local geometry -> portable content hash.
    std::map<std::string, Entry> entries_;
    std::deque<std::string> queue_;
};
}
