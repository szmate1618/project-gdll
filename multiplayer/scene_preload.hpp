#pragma once
#include "tree_manifest.hpp"
#include <atomic>
#include <future>
#include <memory>
#include <thread>

namespace multiplayer {
// A single menu visit can transfer its decoded data to one scene. No GL,
// simulation, role-specific textures or player state lives here.
struct MenuMap {
    explicit MenuMap(const std::filesystem::path& path) : source(path) {}
    viewer::MapSource source;
    viewer::Model model;
    std::optional<viewer::TreeManifest> trees;
};

class ScenePreload {
public:
    ~ScenePreload();
    // Poll on the window thread after drawing. An empty map cancels the draft.
    void request(const std::filesystem::path& map, const std::filesystem::path& trees);
    bool ready() const;
    // Called once by the loading thread after choosing a game or discovering
    // the server's settings. The menu no longer polls during this handoff.
    std::unique_ptr<MenuMap> take(const std::filesystem::path& map, const std::filesystem::path& trees);
private:
    std::filesystem::path map_, trees_;
    std::atomic<bool> cancelled_{false};
    std::future<std::unique_ptr<MenuMap>> result_;
    std::thread worker_;
};
} // namespace multiplayer
