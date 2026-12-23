#pragma once

#include <filesystem>
#include <string>
#include <utility>

namespace viewer {
// One load's original GLB identity. Take it from the GLB bytes or the
// verified standalone scene. Only the identity stays resident.
// A layer loaded independently with just a path still verifies the file.
class MapSource {
public:
    MapSource(std::filesystem::path path) : path_(std::move(path)) {}
    MapSource(const char* path) : path_(path) {}
    const std::filesystem::path& path() const { return path_; }
    struct Contents {
        std::string bytes;
        bool prepared = false;
    };
    Contents read();
    std::string sha256() const;
private:
    std::filesystem::path path_;
    std::string digest_;
};
} // namespace viewer
