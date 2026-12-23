#include "prepared_map.hpp"
#include "compressed_map.hpp"
#include "model_io.hpp"
#include "map_binary.hpp"
#include <iostream>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <json.hpp>
#include <stdexcept>

namespace viewer {
namespace {
void validateContents(const std::filesystem::path& path, std::string_view memory) {
    try {
        auto extension = viewer::logicalMapPath(path).extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (extension != ".glb") throw std::runtime_error("Expected a self-contained GLB asset");
        std::ifstream stream;
        if (memory.empty()) stream.open(path, std::ios::binary);
        const auto size = memory.empty() ? std::filesystem::file_size(path) : memory.size();
        const auto read = [&](char* out, std::size_t count) {
            if (stream.is_open()) return bool(stream.read(out, count));
            if (count > memory.size()) return false;
            std::memcpy(out, memory.data(), count);
            memory.remove_prefix(count);
            return true;
        };
        const auto integer = [&] {
            unsigned char bytes[4]{};
            if (!read(reinterpret_cast<char*>(bytes), 4)) throw std::runtime_error("Truncated GLB header");
            return std::uint32_t(bytes[0]) | (std::uint32_t(bytes[1]) << 8) |
                (std::uint32_t(bytes[2]) << 16) | (std::uint32_t(bytes[3]) << 24);
        };
        const auto magic = integer(), version = integer(), length = integer();
        if (magic != 0x46546c67 || version != 2 || length != size || length < 20)
            throw std::runtime_error("Invalid GLB header");
        const auto jsonBytes = integer(), type = integer();
        if (type != 0x4e4f534a || jsonBytes > length - 20 || jsonBytes % 4)
            throw std::runtime_error("Invalid GLB JSON chunk");
        std::string storage;
        if (stream.is_open()) {
            storage.resize(jsonBytes);
            if (!read(storage.data(), jsonBytes)) throw std::runtime_error("Truncated GLB JSON");
            memory = storage;
        }
        const auto json = memory.substr(0, jsonBytes);
        // Generated maps have no URIs. Check syntax without allocating a DOM
        // for every mesh. A Unicode escape could also spell a URI key.
        if (json.find("\"uri\"") == json.npos && json.find("\\u") == json.npos) {
            if (!nlohmann::json::accept(json)) throw std::runtime_error("Invalid GLB JSON");
            return;
        }
        const auto document = nlohmann::json::parse(json);
        for (const auto* collection : {"buffers", "images"}) {
            if (!document.contains(collection)) continue;
            for (const auto& resource : document.at(collection)) {
                if (!resource.contains("uri")) continue;
                const auto uri = resource.at("uri").get<std::string>();
                if (uri.compare(0, 5, "data:") != 0)
                    throw std::runtime_error("External " + std::string(collection) + " URI: " + uri);
            }
        }
    } catch (const std::exception& error) {
        throw std::runtime_error("Multiplayer asset '" + path.string() + "': " + error.what());
    }
}

namespace fs = std::filesystem;
std::string prepare(MapSource& source) {
    const auto input = source.read();
    if (input.prepared) throw std::runtime_error("A prepared scene cannot be used as the source GLB");
    validateContents(source.path(), input.bytes);
    std::vector<MapFloorplan> plans;
    const auto model = convertMapForBake(source.path(), input.bytes, plans);
    return encodeMap(model, plans);
}
} // namespace

void bakeSceneMap(const fs::path& input, const fs::path& output) {
    if (fs::exists(output)) throw std::runtime_error("Map staging output already exists: " + output.string());
    MapSource source(input);
    const auto data = prepare(source);
    writePreparedScene(output, source.sha256(), data);
    if (readPreparedScene(output, source.sha256()).bytes != data)
        throw std::runtime_error("Prepared map verification failed");
    (void)decodeMap(data);
}

void validateSelfContainedGlb(const std::filesystem::path& path) {
    const auto stored = storedMapPath(path);
    if (isPreparedMap(stored)) {
        (void)decodeMap(readPreparedScene(stored).bytes);
        return;
    }
    auto bytes = isCompressedMap(stored) ? readCompressedMap(stored) : std::string{};
    validateContents(path, bytes);
}

Model loadSceneMap(MapSource& source, bool requireSelfContained) {
    const auto& path = source.path();
    if (!requireSelfContained && logicalMapPath(path).extension() != ".glb") return loadModel(path);
    const auto input = source.read();
    if (input.prepared) {
        // The scene contains embedded geometry and pixels only. There are no
        // external resource references or source GLB to resolve in a pack.
        auto result = decodeMap(input.bytes);
        std::cout << "Using prepared map " << storedMapPath(path) << '\n';
        return result;
    }
    if (requireSelfContained) validateContents(path, input.bytes);
    auto prepared = logicalMapPath(path);
    prepared += ".gdmap";
    try {
        if (fs::is_regular_file(prepared)) {
            auto result = decodeMap(readPreparedScene(prepared, source.sha256()).bytes);
            std::cout << "Using prepared map " << prepared << '\n';
            return result;
        }
    } catch (const std::exception& e) {
        std::cerr << "Ignoring prepared map " << prepared << ": " << e.what() << '\n';
    }
    return loadGlbMemory(path, input.bytes);
}
} // namespace viewer
