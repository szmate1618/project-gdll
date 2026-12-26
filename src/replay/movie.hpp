#pragma once
#include "options.hpp"
#include "video.hpp"
#include <filesystem>
#include <functional>

namespace viewer::replay {
// The queue callback supplies straight, top-down RGBA for displayed frames
// only. The first skip compressed pictures are present just for decoding.
void writeMovie(const std::filesystem::path& directory, Mode mode, Format format,
                const std::vector<Packet>& video, std::size_t skip, const std::function<Bytes()>& nextOverlay);
} // namespace viewer::replay
