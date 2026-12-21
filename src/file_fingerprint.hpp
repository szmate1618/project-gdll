#pragma once
#include <filesystem>
#include <string>
#include <string_view>
namespace viewer {
// Layer provenance always refers to the original GLB bytes.
std::string fileSha256(const std::filesystem::path& path);
std::string storedFileSha256(const std::filesystem::path& path);
// SHA-256 of canonical in-memory data, using the same lowercase hex encoding.
std::string dataSha256(std::string_view data);
}
