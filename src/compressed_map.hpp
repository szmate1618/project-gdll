#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace viewer {
bool isCompressedMap(const std::filesystem::path& path);
std::filesystem::path logicalMapPath(std::filesystem::path path);
// A raw GLB takes precedence for editing. A pack can ship just its .glb.zst.
std::filesystem::path storedMapPath(const std::filesystem::path& path);
std::string readCompressedMap(const std::filesystem::path& stored);
std::string compressedMapFingerprint(const std::filesystem::path& stored);
} // namespace viewer
