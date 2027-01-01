#include "item_preview.hpp"
#include "item_model_geometry.hpp"
#include "sword_geometry.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#endif
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace viewer {
bool readItemPreview(const std::filesystem::path& path, ImageData& image) {
    int width = 0, height = 0, channels = 0;
    if (!stbi_info(path.u8string().c_str(), &width, &height, &channels) || width < 1 || height < 1 || width > 256 || height > 256) return false;
    const std::unique_ptr<unsigned char,decltype(&stbi_image_free)> pixels(
        stbi_load(path.u8string().c_str(), &width, &height, &channels, 4),stbi_image_free);
    if (!pixels) return false;
    image = {width,height,std::vector<std::uint8_t>(pixels.get(), pixels.get()+std::size_t(width)*height*4)};
    return true;
}
void writeItemPreview(const std::filesystem::path& path, const ImageData& image) {
    if (image.width < 1 || image.width > 256 || image.height < 1 || image.height > 256 ||
        image.rgba.size() != std::size_t(image.width)*image.height*4) throw std::invalid_argument("Invalid preview image");
    std::filesystem::create_directories(path.parent_path());
    const auto temporary = std::filesystem::path(path.string()+".tmp-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto append = [](void* context, void* data, int bytes) {
        auto& stream = *static_cast<std::ofstream*>(context);
        stream.write(static_cast<const char*>(data),bytes);
    };
    try {
        std::ofstream output(temporary,std::ios::binary);
        if (!output || !stbi_write_png_to_func(append,&output,image.width,image.height,4,image.rgba.data(),image.width*4))
            throw std::runtime_error("Cannot encode item preview");
        output.close();
        if (!output) throw std::runtime_error("Cannot write item preview");
        ImageData verify;
        if (!readItemPreview(temporary,verify) || verify.width!=image.width || verify.height!=image.height || verify.rgba!=image.rgba)
            throw std::runtime_error("Invalid item preview PNG");
        if (std::filesystem::is_regular_file(path)) {
            ImageData existing;
            if (readItemPreview(path,existing) && existing.rgba == image.rgba) {
                std::filesystem::remove(temporary); return;
            }
        }
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::system_error(int(GetLastError()),std::system_category(),"Cannot publish item preview");
#else
        std::filesystem::rename(temporary,path);
#endif
    } catch (...) { std::error_code error; std::filesystem::remove(temporary,error); throw; }
}
Model ItemPreviewModels::model(const Item& item) {
    if (item.gameplay().id == "sword") return makeSwordModel();
    const auto& config = item.inventory().model;
    if (!config.parts.empty() || !config.mesh.empty()) return buildItemModel(config);
    auto id = item.gameplay().id;
    if (item.inventory().ammoType == "he_grenades") id = "he_grenade";
    if (item.inventory().ammoType == "molotovs") id = "molotov";
    if (item.hasTag("stake")) id = "stake";
    if (id.empty()) throw std::runtime_error("Item has no preview model: "+item.prototype());
    auto found = native_.find(id);
    if (found == native_.end()) found = native_.emplace(id,loadModel(weapons_/(id+".glb"))).first;
    return found->second;
}
ItemPreviewCache::ItemPreviewCache(std::filesystem::path weapons, std::filesystem::path prepared, std::filesystem::path cache)
    : models_(std::move(weapons)), prepared_(std::move(prepared)), cache_(std::move(cache)) {}
std::string ItemPreviewCache::request(const Item& item) {
    const auto& config = item.inventory();
    const auto appearance = itemModelGeometryKey(config.model)+"/"+item.gameplay().id+"/"+config.ammoType+
        (item.hasTag("stake") ? "/stake" : "")+"/"+std::to_string(config.width)+"/"+std::to_string(config.height);
    if (const auto known = appearances_.find(appearance); known != appearances_.end() && entries_.count(known->second)) return known->second;
    auto model = models_.model(item);
    const auto key = itemPreviewKey(model,config.width,config.height);
    appearances_.insert_or_assign(appearance,key);
    auto [found,added] = entries_.try_emplace(key);
    if (!added) return key;
    auto& entry = found->second;
    if (!readItemPreview(prepared_/(key+".png"),entry.image) && !readItemPreview(cache_/(key+".png"),entry.image)) {
        entry.model = std::move(model); entry.columns = config.width; entry.rows = config.height;
        queue_.push_back(key);
    }
    return key;
}
bool ItemPreviewCache::advance() {
    if (queue_.empty()) return false;
    const auto key = queue_.front(); queue_.pop_front();
    auto& entry = entries_.at(key);
    entry.image = renderItemPreview(entry.model,entry.columns,entry.rows);
    entry.model = {}; // Release the captured geometry once its raster exists.
    try { writeItemPreview(cache_/(key+".png"),entry.image); }
    catch (const std::exception& error) { std::cerr << "Inventory preview cache: " << error.what() << '\n'; }
    return true;
}
const ImageData* ItemPreviewCache::image(const std::string& key) const {
    const auto found = entries_.find(key);
    return found == entries_.end() || found->second.image.rgba.empty() ? nullptr : &found->second.image;
}
void ItemPreviewCache::retain(const std::set<std::string>& active) {
    constexpr std::size_t maxResident = 256;
    if (entries_.size() <= maxResident) return;
    for (auto it = entries_.begin(); it != entries_.end() && entries_.size() > maxResident;) {
        if (!active.count(it->first)) it = entries_.erase(it);
        else ++it;
    }
    queue_.erase(std::remove_if(queue_.begin(),queue_.end(),[&](const auto& key) { return !entries_.count(key); }),queue_.end());
    for (auto it = appearances_.begin(); it != appearances_.end();)
        if (!entries_.count(it->second)) it = appearances_.erase(it); else ++it;
}
}
