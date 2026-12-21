#pragma once
#include "model.hpp"
#include <string_view>
namespace viewer {
// For compressed maps, validation and parsing share the same decompressed bytes.
Model loadGlbMemory(const std::filesystem::path& path, std::string_view bytes);
// Prepared vegetation has a separate texture payload. Retain the source mesh,
// transforms, materials, samplers and dimensions without decoding its pixels.
Model loadModelGeometry(const std::filesystem::path& path);
}
