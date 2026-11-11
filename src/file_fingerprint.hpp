#pragma once
#include <filesystem>
#include <string>
#include <string_view>
namespace viewer {
// Streaming SHA-256, shared by runtime layer provenance checks.
std::string fileSha256(const std::filesystem::path& path);
// SHA-256 of canonical in-memory data, using the same lowercase hex encoding.
std::string dataSha256(std::string_view data);
}
