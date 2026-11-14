#include "item_preview.hpp"
#include "inventory/item_config.hpp"
#include <iostream>

int main(int argc, char** argv) {
    try {
        if (argc != 4) throw std::runtime_error("Usage: render_item_previews <repository-or-package-root> <weapon-model-directory> <output-directory>");
        viewer::ItemPreviewModels models(argv[2]);
        std::size_t count = 0;
        for (const auto& file : std::filesystem::recursive_directory_iterator(std::filesystem::path(argv[1])/"storage")) {
            const auto name = file.path().filename().string();
            const std::string suffix = ".inventory.toml";
            if (!file.is_regular_file() || name.size() <= suffix.size() || name.substr(name.size()-suffix.size()) != suffix) continue;
            const auto item = viewer::loadItem(file.path().parent_path(),name.substr(0,name.size()-suffix.size()));
            const auto model = models.model(item);
            const auto& config = item.inventory();
            const auto key = viewer::itemPreviewKey(model,config.width,config.height);
            viewer::writeItemPreview(std::filesystem::path(argv[3])/(key+".png"),viewer::renderItemPreview(model,config.width,config.height));
            std::cout << item.id() << " " << key << ".png\n"; ++count;
        }
        std::cout << "Prepared " << count << " inventory item previews\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
