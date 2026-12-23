#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace viewer {
bool isCompressedMap(const std::filesystem::path& path);
bool isPreparedMap(const std::filesystem::path& path);
std::filesystem::path logicalMapPath(std::filesystem::path path);
// A raw GLB takes precedence for editing. Installed levels can use either
// a standalone .glb.gdmap or a legacy .glb.zst under the logical .glb name.
std::filesystem::path storedMapPath(const std::filesystem::path& path);
std::string readCompressedMap(const std::filesystem::path& stored);
std::string compressedMapFingerprint(const std::filesystem::path& stored);

struct PreparedScene {
    std::string sourceHash;
    std::string bytes;
};
PreparedScene readPreparedScene(const std::filesystem::path& path, std::string_view expectedSource = {});
void writePreparedScene(const std::filesystem::path& path, std::string_view sourceHash, std::string_view bytes);
std::string preparedMapFingerprint(const std::filesystem::path& path);
} // namespace viewer
