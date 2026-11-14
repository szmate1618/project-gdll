#include "item_preview.hpp"
#include "inventory/item_config.hpp"
#include "item_model_geometry.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
struct Scratch {
    std::filesystem::path path = std::filesystem::current_path() / ("item-preview-fixture-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Scratch() { std::error_code error; std::filesystem::remove_all(path,error); }
};
void catalog() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    viewer::ItemPreviewModels models(VIEWER_WEAPON_ASSETS);
    std::size_t count = 0;
    for (const auto& file : std::filesystem::recursive_directory_iterator(root/"storage")) {
        const auto name = file.path().filename().string();
        const std::string suffix = ".inventory.toml";
        if (!file.is_regular_file() || name.size() <= suffix.size() || name.substr(name.size()-suffix.size()) != suffix) continue;
        const auto item = viewer::loadItem(file.path().parent_path(),name.substr(0,name.size()-suffix.size()));
        const auto model = models.model(item);
        const auto key = viewer::itemPreviewKey(model,item.inventory().width,item.inventory().height);
        viewer::ImageData image;
        if (!viewer::readItemPreview(root/"storage/previews"/(key+".png"),image))
            throw std::runtime_error("Missing or stale prepared preview for "+item.id());
        std::size_t visible = 0, transparent = 0;
        for (std::size_t i = 3; i < image.rgba.size(); i += 4) { visible += image.rgba[i]>0; transparent += image.rgba[i]==0; }
        require(visible > 20 && transparent > image.rgba.size()/16,"A prepared preview must contain recognizable geometry and transparent padding");
        ++count;
    }
    require(count >= 45,"The preview audit skipped item descriptor directories");
}
void runtimeCache() {
    Scratch scratch;
    viewer::ItemInventoryConfig config;
    config.name = "Generated crate"; config.type = "equipment"; config.width = 2; config.height = 3;
    config.model.parts.push_back({"wood",viewer::ItemModelShape::Box,"wood",{}, {.3f,.5f,.2f}, {.5f,.2f,.08f}});
    const auto box = viewer::Item("crate_1",config,{}, {"wood"}).withModel(config.model);
    viewer::ItemPreviewCache cache(VIEWER_WEAPON_ASSETS,scratch.path/"prepared",scratch.path/"cache");
    const auto key = cache.request(box);
    require(key.size() == 64 && !cache.image(key) && cache.pending()==1,"The first generated appearance must enqueue one raster");
    require(cache.request(box.renamed("crate_2")) == key && cache.pending()==1,"Identical generated items must share one image");
    require(cache.advance() && cache.image(key) && !cache.advance(),"Queued rendering must complete once and remain cached");
    const auto image = *cache.image(key);
    require(image.height > image.width && image.rgba[3]==0,"Portrait storage must retain aspect and transparent padding");
    auto changed = config.model; changed.parts[0].color = {.05f,.2f,.7f};
    const auto next = cache.request(box.withModel(changed));
    require(next != key && cache.pending()==1 && cache.advance() && cache.image(next)->rgba != image.rgba,
        "Changing a crafted appearance must invalidate the old raster");
    viewer::ItemPreviewCache restored(VIEWER_WEAPON_ASSETS,scratch.path/"prepared",scratch.path/"cache");
    require(restored.request(box)==key && restored.pending()==0 && restored.image(key)->rgba==image.rgba,
        "A subsequent session must reuse the disk image without rerendering");
    const auto path = scratch.path/"cache"/(key+".png");
    bool rejected = false;
    try { viewer::writeItemPreview(path,{}); } catch (const std::invalid_argument&) { rejected = true; }
    viewer::ImageData intact;
    require(rejected && viewer::readItemPreview(path,intact) && intact.rgba==image.rgba,
        "Invalid replacement output must leave the last good PNG intact");
    std::ofstream(path,std::ios::binary) << "broken";
    viewer::ItemPreviewCache repair(VIEWER_WEAPON_ASSETS,scratch.path/"prepared",scratch.path/"cache");
    require(repair.request(box)==key && repair.pending()==1 && repair.advance() && repair.image(key)->rgba==image.rgba,
        "A corrupt cache entry must regenerate without poisoning its appearance key");
}
}
int main() {
    try { catalog(); runtimeCache(); std::cout << "Catalog and runtime item previews passed\n"; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
