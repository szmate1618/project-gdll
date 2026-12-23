#include "scene_preload.hpp"
#include "file_fingerprint.hpp"
#include "prepared_map.hpp"
#include <chrono>
#include <iostream>

namespace multiplayer {
namespace fs = std::filesystem;

ScenePreload::~ScenePreload() {
    cancelled_ = true;
    if (worker_.joinable()) worker_.join();
}

bool ScenePreload::ready() const {
    return result_.valid() && result_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void ScenePreload::request(const fs::path& map, const fs::path& trees) {
    if (!cancelled_ && map_ == map && trees_ == trees) return;
    // Keep at most one map in flight. A rapid A -> B -> A switch cannot
    // revive a cancelled job. Only the current frame's choice can restart it.
    if (worker_.joinable()) {
        cancelled_ = true;
        if (result_.valid() && !ready()) return;
        worker_.join();
        result_ = {};
    }
    cancelled_ = false;
    map_ = map;
    trees_ = trees;
    if (map.empty()) return;
    // A packaged task lets a mismatched session drop its future immediately
    // without waiting for the old map to finish decoding.
    std::packaged_task<std::unique_ptr<MenuMap>()> load([this, map, trees]() -> std::unique_ptr<MenuMap> {
        auto data = std::make_unique<MenuMap>(map);
        data->model = viewer::loadSceneMap(data->source, true);
        if (cancelled_) return {};
        if (!trees.empty() && fs::is_regular_file(trees))
            data->trees = viewer::parseTreeManifest(trees, data->source, true);
        return data;
    });
    result_ = load.get_future();
    try {
        worker_ = std::thread(std::move(load));
    } catch (const std::system_error&) {
        result_ = {}; // Thread creation is optional. The ordinary loader still works.
    }
}

std::unique_ptr<MenuMap> ScenePreload::take(const fs::path& map, const fs::path& trees) {
    auto result = std::move(result_);
    if (!result.valid() || cancelled_ || map_ != map || map.empty()) {
        cancelled_ = true;
        return {};
    }
    try {
        auto data = result.get();
        // Content may have been republished while the menu was open. A path
        // or modification time alone cannot establish multiplayer identity.
        if (!data || viewer::fileSha256(map) != data->source.sha256()) return {};
        if (data->trees && (trees_ != trees || viewer::storedFileSha256(trees) != data->trees->digest))
            data->trees.reset();
        std::cout << "Reused menu map" << (data->trees ? " and tree placements " : " ") << map << '\n';
        return data;
    } catch (const std::exception&) {
        // Retry through the normal path. Only errors for the actual session
        // should surface, including when a draft used different vegetation.
        return {};
    }
}
} // namespace multiplayer
