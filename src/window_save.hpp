#pragma once
#include "map_source.hpp"
#include <cstdint>
#include <filesystem>
#include <string>

namespace viewer {
class WindowLayer;

// Optional authority-side save. Breaks reconstruct settled debris on load.
// The map and layer outlive the save. An empty path keeps state session-local.
class WindowSave {
public:
    WindowSave(WindowLayer* layer, const std::filesystem::path& path, const MapSource& map);
    void update(double realSeconds);
    void flush();
private:
    WindowLayer* layer_;
    std::filesystem::path path_;
    std::string fingerprint_;
    std::uint64_t saved_ = 0;
    double nextSave_ = 0;
};
} // namespace viewer
