#pragma once
#include <filesystem>
#include <json.hpp>

namespace viewer {
// Read the bounded JSON chunk without loading binary geometry or textures.
nlohmann::json readGlbDocument(const std::filesystem::path& path);
}
