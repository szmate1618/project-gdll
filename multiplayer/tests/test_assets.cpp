#include "asset_validation.hpp"
#include "compressed_map.hpp"
#include "file_fingerprint.hpp"
#include "prepared_map.hpp"
#include "race_level.hpp"
#include <zstd.h>
#include "client/upload_memory.hpp"
#include "scene.hpp"
#include "scene_preload.hpp"
#include "zombie_models.hpp"
#include <chrono>
#include <thread>
#include "session_settings.hpp"
#include <json.hpp>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
using Json = nlohmann::json;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

// Several scenes coexist in these comparisons and together exceed the default Windows stack.
std::unique_ptr<multiplayer::Scene> makeScene(const multiplayer::Options& options,
                                              multiplayer::SceneRole role = multiplayer::SceneRole::Authority,
                                              multiplayer::ScenePreload* preload = nullptr) {
    return std::make_unique<multiplayer::Scene>(options, multiplayer::ZombiePopulationLoader{}, std::nullopt,
                                               role, multiplayer::DogPopulationLoader{}, std::nullopt, preload);
}

void checkAccentedModelPath(const std::filesystem::path& rig) {
    namespace fs = std::filesystem;
#ifdef _WIN32
    // Older Windows versions can ignore the test manifest's locale request.
    const auto codePage = GetACP();
    std::cout << "Asset test Windows ANSI code page " << codePage << std::endl;
    if (std::getenv("GD_TEST_REQUIRE_LEGACY_ACP"))
        require(codePage != CP_UTF8, "Windows CI requires a legacy ANSI code page for the accented path test");
#endif
    // Construct the path here so narrow command-line arguments cannot lose accents.
    const auto copy = rig.parent_path() / fs::u8path(u8"Máté/Gödöllő game files") / rig.filename();
    fs::create_directories(copy.parent_path());
    fs::copy_file(rig, copy, fs::copy_options::overwrite_existing);
    std::cout << "Loading an animated GLB from an accented installation path" << std::endl;
    const auto loaded = viewer::loadZombieModel(copy);
    require(loaded.model.draws.at(0).name == "zombie" && !loaded.animation.at(0).frames.empty(),
            "Accented installation path lost model geometry or animation");
}

void checkUploadMemory(multiplayer::Scene& replica) {
    const viewer::ImageData pixel{1, 1, {12, 34, 56, 255}};
    replica.model.images.push_back(pixel);
    replica.groundModels.front().images.push_back(pixel);
    viewer::Model* uploaded[] = {
        &replica.trees.emplace().assets.emplace_back().model,
        &replica.forests.emplace().volumes,
        &replica.zombies.assets.front().model,
        &replica.zombies.lodAssets.emplace_back().emplace_back().model,
        &replica.zombies.dismembermentAssets.emplace_back().meshes.emplace_back().model,
        &replica.dogs.assets.emplace_back().model,
        &replica.dogs.lodAssets.emplace_back().emplace_back().model,
    };
    for (auto* model : uploaded) model->images = {pixel, pixel};
    auto& severed = replica.zombies.dismembermentAssets.back().meshes.back();
    const glm::vec3 position{.1234567f, -2.0f, .8123456f};
    severed.model.primitives.emplace_back().vertices.emplace_back().position = position;
    severed.animation.emplace_back().skinning.resize(1);
    auto& lod = replica.zombies.lodAssets.back().front();
    lod.model.primitives = severed.model.primitives;
    lod.animation = severed.animation;
    auto& dog = replica.dogs.assets.back();
    dog.animation.emplace_back();
    for (auto* mesh : {&severed, &lod, &dog}) {
        mesh->animation.front().frames.resize(2);
        mesh->animation.front().frames.back().position = glm::vec4(position, 1);
    }
    multiplayer::releaseClientUploadMemory(replica);
    for (const auto* mesh : {&severed, &lod, &dog})
        require(mesh->animation.front().frames.capacity() == 0 && mesh->bakedBounds &&
                mesh->bakedBounds->maximum.x == position.x && mesh->bakedBounds->minimum.y == position.y,
                "Scene cleanup must preserve animation bounds before freeing CPU frames");
    require(severed.model.primitives.front().vertices.capacity() == 0 &&
            severed.animation.front().skinning.capacity() == 0 &&
            severed.animation.front().bindPositions == std::vector<glm::vec3>{position} &&
            lod.model.primitives.front().vertices.front().position == position &&
            lod.animation.front().skinning.size() == 1,
            "Only severed variants should replace uploaded vertices and weights with exact bind positions");
    for (const auto* model : uploaded) {
        require(model->images.size() == 2, "Upload cleanup invalidated image indices");
        for (const auto& image : model->images)
            require(image.width == 1 && image.height == 1 && image.rgba.capacity() == 0,
                    "Upload cleanup must release pixel allocations and keep dimensions");
    }
    require(replica.model.images.back().rgba == pixel.rgba &&
            replica.groundModels.front().images.back().rgba == pixel.rgba,
            "Upload cleanup released runtime texture data");
}
void integer(std::vector<std::uint8_t>& bytes, std::uint32_t n) {
    for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(n >> shift));
}
void number(std::vector<std::uint8_t>& bytes, float n) {
    std::uint32_t bits; std::memcpy(&bits, &n, 4); integer(bytes, bits);
}
void write(const std::filesystem::path& path, Json document, std::vector<std::uint8_t> binary) {
    auto json = document.dump(); while (json.size() % 4) json += ' ';
    while (binary.size() % 4) binary.push_back(0);
    std::vector<std::uint8_t> file;
    integer(file, 0x46546c67); integer(file, 2); integer(file, static_cast<std::uint32_t>(28 + json.size() + binary.size()));
    integer(file, static_cast<std::uint32_t>(json.size())); integer(file, 0x4e4f534a);
    file.insert(file.end(), json.begin(), json.end());
    integer(file, static_cast<std::uint32_t>(binary.size())); integer(file, 0x004e4942);
    file.insert(file.end(), binary.begin(), binary.end());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    require(bool(out), "Cannot write asset fixture");
}
Json geometry(std::vector<std::uint8_t>& binary, bool upright) {
    const std::vector<glm::vec3> vertices = upright ?
        std::vector<glm::vec3>{{-.5f, 0, 0}, {.5f, 0, 0}, {.5f, 1.8f, 0}, {-.5f, 1.8f, 0}} :
        std::vector<glm::vec3>{{-100, 0, -100}, {-100, 0, 100}, {100, 0, 100}, {100, 0, -100}};
    for (const auto p : vertices) { number(binary, p.x); number(binary, p.y); number(binary, p.z); }
    for (const std::uint8_t index : {0, 1, 2, 0, 2, 3}) binary.push_back(index);
    while (binary.size() % 4) binary.push_back(0);
    return Json{
        {"asset", {{"version", "2.0"}}}, {"scene", 0}, {"scenes", Json::array({{{"nodes", {0}}}})},
        {"nodes", Json::array({{{"mesh", 0}, {"name", upright ? "zombie" : "terrain"}}})},
        {"meshes", Json::array({{{"primitives", Json::array({{{"attributes", {{"POSITION", 0}}}, {"indices", 1}}})}}})},
        {"buffers", Json::array({{{"byteLength", binary.size()}}})},
        {"bufferViews", Json::array({{{"buffer", 0}, {"byteOffset", 0}, {"byteLength", 48}},
            {{"buffer", 0}, {"byteOffset", 48}, {"byteLength", 6}}})},
        {"accessors", Json::array({{{"bufferView", 0}, {"componentType", 5126}, {"count", 4}, {"type", "VEC3"}},
            {{"bufferView", 1}, {"componentType", 5121}, {"count", 6}, {"type", "SCALAR"}}})}
    };
}
template<class F> void rejects(F run, const std::string& expected) {
    try { run(); } catch (const std::exception& error) {
        require(std::string(error.what()).find(expected) != std::string::npos, "Asset rejected for an unrelated reason"); return;
    }
    throw std::runtime_error("Incompatible asset accepted");
}
void waitForMenuMap(const multiplayer::ScenePreload& preload) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!preload.ready()) {
        require(std::chrono::steady_clock::now() < deadline, "Menu worker did not finish");
        std::this_thread::yield();
    }
}

void checkMenuPreload(const std::filesystem::path& root, multiplayer::Options options) {
    namespace fs = std::filesystem;
    fs::create_directories(root);
    const auto first = root/"town.glb", other = root/"other.glb", trees = root/"trees.instances.json";
    std::vector<std::uint8_t> binary;
    auto doc = geometry(binary, false);
    write(first, doc, binary);
    doc["nodes"][0]["name"] = "another";
    write(other, doc, binary);
    const auto digest = viewer::fileSha256(first);
    Json manifest = {{"schema", "godollo.tree-instances"}, {"version", 1}, {"map", {{"map_sha256", digest}}},
                     {"assets", Json::object()}, {"instances", Json::array()}};
    std::ofstream(trees) << manifest.dump();
    {
        multiplayer::ScenePreload preload;
        preload.request(first, trees);
        // Play before the task finishes must wait for the matching data only.
        auto data = preload.take(first, trees);
        require(data && data->source.sha256() == digest && data->trees && data->model.draws.at(0).name == "terrain",
                "Matching menu data was not handed to the scene");
        require(!preload.take(first, trees), "Menu data was published twice");
    }
    {
        multiplayer::ScenePreload preload;
        preload.request(first, trees);
        preload.request(other, {});
        waitForMenuMap(preload);
        preload.request(other, {});
        auto data = preload.take(other, {});
        require(data && !data->trees && data->model.draws.at(0).name == "another",
                "Cancelled map replaced a newer draft");
    }
    {
        multiplayer::ScenePreload preload;
        preload.request(first, trees);
        require(!preload.take(other, {}), "Remote level selection consumed a different menu map");
    }
    {
        multiplayer::ScenePreload preload;
        preload.request(first, trees);
        waitForMenuMap(preload);
        auto data = preload.take(first, {});
        require(data && !data->trees, "Join used trees after discovery disabled vegetation");
    }
    {
        multiplayer::ScenePreload preload;
        preload.request(first, trees);
        waitForMenuMap(preload);
        const auto time = fs::last_write_time(trees);
        manifest["version"] = 9;
        std::ofstream(trees) << manifest.dump();
        fs::last_write_time(trees, time);
        auto data = preload.take(first, trees);
        require(data && !data->trees, "Stale tree placements survived a same-time replacement");
        options.trees = true;
        options.map = first;
        multiplayer::ScenePreload invalid;
        invalid.request(first, trees);
        rejects([&] { makeScene(options, multiplayer::SceneRole::Replica, &invalid); },
                "Unsupported tree instance version");
    }
    {
        multiplayer::ScenePreload preload;
        preload.request(first, {});
        waitForMenuMap(preload);
        const auto time = fs::last_write_time(first);
        write(first, doc, binary);
        fs::last_write_time(first, time);
        require(!preload.take(first, {}), "Stale map survived a same-time replacement");
    }
    {
        multiplayer::ScenePreload closing;
        closing.request(first, {});
        closing.request({}, {});
    }
}

void checkPlantCover(const std::filesystem::path& root, multiplayer::Options options) {
    std::filesystem::create_directories(root/"osm");
    options.map = root/"town.glb";
    options.trees = true;
    options.forests = false;
    std::vector<std::uint8_t> bytes;
    auto terrain = geometry(bytes,false);
    terrain["scenes"][0]["extras"] = {{"units","meters"},{"crs","EPSG:32634"},{"origin_projected_m",{0,0}},
        {"gltf_axes",{{"X","projected east"},{"Y","up"},{"Z","projected south"}}}};
    write(options.map,terrain,bytes);
    const auto path = root/"osm/crops.json";
    Json layer = {{"schema","godollo.crop-fields"},{"version",2},{"map_sha256",viewer::fileSha256(options.map)},
        {"crs","EPSG:32634"},{"origin_projected_m",{0,0}},{"cell_m",8},
        {"fields",Json::array({{{"crop","hedge"},{"row_radians",0},{"cells",{{0,0}}}}})}};
    std::ofstream(path)<<layer.dump();
    const auto server = makeScene(options);
    const auto client = makeScene(options, multiplayer::SceneRole::Replica);
    const glm::vec3 from(4,1,1), to(4,1,-9);
    require(server->fingerprint==client->fingerprint && client->crops && !server->crops &&
            !server->collision->perceptionLineOfSight(from,to) && client->collision->perceptionLineOfSight(from,to) &&
            server->collision->lineOfSight(from,to),"Only the authority should simulate mapped cover without forests");
    client->crops.reset(); // The renderer consumes this at startup.
    const auto rustles = [](const multiplayer::Scene& scene) {
        viewer::UndergrowthEmitter emitter;
        return emitter.update(.05f,{{4,0,-1}},{{4,0,-1.15f}},scene.undergrowth).has_value();
    };
    require(rustles(*server) && rustles(*client),"Server hearing and replica audio must share mapped placement");
    options.headless = true;
    layer["fields"][0]["cells"] = {{1,0}};
    std::ofstream(path)<<layer.dump();
    const auto moved = makeScene(options, multiplayer::SceneRole::Replica);
    require(!moved->crops && moved->fingerprint!=server->fingerprint,"Placement changes must affect headless joins");
    std::ofstream(path)<<"unused";
    options.vegetation.select("none");
    const auto disabled = makeScene(options);
    require(disabled->collision->perceptionLineOfSight(from,to) && !rustles(*disabled),
            "Disabled vegetation must skip plant cover and rustling");
}

void compressFixture(const std::filesystem::path& original, const std::filesystem::path& packed) {
    std::ifstream input(original,std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(input)),{});
    std::vector<char> frame(ZSTD_compressBound(bytes.size()));
    const auto length=ZSTD_compress(frame.data(),frame.size(),bytes.data(),bytes.size(),3);
    require(!ZSTD_isError(length),"Cannot compress test map");
    std::ofstream out(packed,std::ios::binary);
    out.write(frame.data(),length);
    require(bool(out),"Cannot write compressed map");
}
void checkPreparedMap(const std::filesystem::path& root, multiplayer::Options options) {
    namespace fs = std::filesystem;
    fs::create_directories(root);
    const auto path = root / "level.glb", packed = root / "level.glb.zst", cache = root / "level.glb.gdmap";
    fs::remove(cache);
    std::vector<std::uint8_t> binary;
    auto doc = geometry(binary, false);
    doc["nodes"][0]["translation"] = {1, 2, 3};
    doc["materials"] = Json::array({{{"doubleSided", true}, {"alphaMode", "MASK"}, {"alphaCutoff", .25f}}});
    doc["meshes"][0]["primitives"][0]["material"] = 0;
    write(path, doc, binary);
    options.map = path;
    const auto original = makeScene(options);
    const auto digest = viewer::fileSha256(path);
    viewer::bakeSceneMap(path, cache);
    const auto load = [&](viewer::MapSource& source, bool prepared) {
        // Check the actual branch, since a silent GLB fallback also returns valid geometry.
        std::ostringstream messages;
        struct Restore {
            std::streambuf* previous;
            ~Restore() { std::cout.rdbuf(previous); }
        } restore{std::cout.rdbuf(messages.rdbuf())};
        auto model = viewer::loadSceneMap(source, true);
        require((messages.str().find("Using prepared map") != std::string::npos) == prepared,
                "Unexpected prepared map selection");
        require(model.draws.at(0).transform[3] == glm::vec4(1,2,3,1) &&
                model.materials.at(0).doubleSided && model.materials.at(0).alphaCutoff == .25f &&
                model.primitives.at(0).indices == original->model.primitives.at(0).indices &&
                model.boundsMin == original->model.boundsMin && model.boundsMax == original->model.boundsMax,
                "Prepared map changed geometry or materials");
        return model.draws.at(0).name;
    };
    viewer::MapSource first(path);
    require(load(first, true) == "terrain" && first.sha256() == digest, "Wrong prepared map identity");
    compressFixture(path, packed);
    fs::remove(path);
    for (const auto& file : {path, packed}) {
        viewer::MapSource compressed(file);
        require(load(compressed, true) == "terrain" && compressed.sha256() == digest,
                "Compressed map lost its prepared companion");
    }
    fs::remove(packed);
    for (const auto& file : {path, cache}) {
        viewer::MapSource standalone(file);
        require(load(standalone, true) == "terrain" && standalone.sha256() == digest &&
                viewer::fileSha256(file) == digest && viewer::logicalMapPath(file) == path &&
                viewer::loadModel(file).boundsMin == original->model.boundsMin,
                "Standalone map did not preserve the original GLB identity and geometry");
        multiplayer::validateSessionGlb(file);
    }
    const auto resolved = multiplayer::resolveSessionLevel(root/"other.glb", "level.glb");
    require(viewer::storedMapPath(resolved) == fs::weakly_canonical(cache) &&
            multiplayer::resolveSessionLevel(cache, "level.glb") == fs::weakly_canonical(cache),
            "Session discovery lost a binary-only level");
    const auto installed = makeScene(options, multiplayer::SceneRole::Replica);
    options.map = cache;
    multiplayer::ScenePreload preload;
    preload.request(cache, {});
    const auto host = makeScene(options, multiplayer::SceneRole::Authority, &preload);
    require(installed->fingerprint == original->fingerprint && installed->spawnEye == original->spawnEye &&
            host->fingerprint == original->fingerprint && host->spawnEye == original->spawnEye,
            "Prepared replica and ordinary host disagree");

    write(path, doc, binary);
    const auto time = fs::last_write_time(path);
    doc["nodes"][0]["name"] = "changed";
    write(path, doc, binary);
    fs::last_write_time(path, time);
    viewer::MapSource changed(path);
    require(load(changed, false) == "changed" && changed.sha256() != digest && first.sha256() == digest,
            "Replacing same-size GLB with the same timestamp reused the wrong load's identity");
    doc["nodes"][0]["name"] = "terrain";
    write(path, doc, binary);
    std::ifstream input(cache, std::ios::binary);
    const std::string good((std::istreambuf_iterator<char>(input)), {});
    input.close();
    for (const auto offset : {std::size_t(7), std::size_t(8), std::size_t(80), good.size()-1, good.size()/2}) {
        auto damaged = good;
        if (offset == good.size()/2) damaged.resize(offset);
        else damaged[offset] ^= 1;
        std::ofstream(cache, std::ios::binary).write(damaged.data(), damaged.size());
        viewer::MapSource fallback(path);
        require(load(fallback, false) == "terrain" && fallback.sha256() == digest,
                "Invalid prepared data broke source fallback");
        fs::remove(path);
        rejects([&] { multiplayer::loadSessionMap(path); }, "prepared map");
        rejects([&] { viewer::fileSha256(cache); }, "prepared map");
        write(path, doc, binary);
    }
    doc["buffers"][0]["uri"] = "outside.bin";
    write(path, doc, binary);
    // Even a matching cache header must never bypass multiplayer source validation.
    const auto retagged = good.substr(0,8) + viewer::fileSha256(path) + good.substr(72,good.size()-72-64);
    std::ofstream(cache, std::ios::binary) << retagged << viewer::dataSha256(retagged);
    rejects([&] { multiplayer::loadSessionMap(path); }, "External buffers URI");
}
}
int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Fixture directory argument missing");
        const std::filesystem::path root(argv[1]); std::filesystem::create_directories(root);
        std::vector<std::uint8_t> binary; auto document = geometry(binary, false);
        const auto map = root / "ground.glb"; write(map, document, binary);
        multiplayer::Options options; options.map = map; options.trees = options.forests = false; options.zombieCount = 0;
        checkPreparedMap(root / "prepared", options);
        checkMenuPreload(root / "menu", options);
        const auto valid = makeScene(options);
        const auto packed = root / "packed.glb.zst";
        const auto logical = root / "packed.glb";
        compressFixture(map, packed);
        require(viewer::fileSha256(map)==viewer::fileSha256(packed) &&
                viewer::fileSha256(logical)==viewer::fileSha256(packed),"Changed compressed map identity");
        options.map = logical;
        const auto fromPack = makeScene(options);
        require(valid->fingerprint==fromPack->fingerprint &&
                valid->model.draws.size()==fromPack->model.draws.size(),"Compressed-only installation mismatch");
        require(viewer::loadModel(packed).primitives.size()==valid->model.primitives.size(),
                "Explicit compressed map failed to load");
        require(multiplayer::resolveSessionLevel(packed, "packed.glb")==std::filesystem::weakly_canonical(packed),
                "The installed map must match the session's original level name");
        const auto discovered = multiplayer::resolveSessionLevel(map, "packed.glb");
        require(viewer::fileSha256(discovered)==viewer::fileSha256(map),
                "A session could not switch to a compressed-only level");
        { std::ofstream out(packed,std::ios::binary|std::ios::app); out.put('x'); }
        rejects([&] { viewer::fileSha256(logical); }, "Invalid compressed GLB");
        rejects([&] { multiplayer::loadSessionMap(logical); }, "Invalid compressed GLB");
        std::filesystem::resize_file(packed,std::filesystem::file_size(packed)-2);
        rejects([&] { viewer::loadModel(packed); }, "Invalid compressed GLB");
        auto external = document; external["buffers"][0]["uri"] = "outside.bin";
        const auto outside = root / "outside.bin";
        { std::ofstream out(outside, std::ios::binary);
          out.write(reinterpret_cast<const char*>(binary.data()), static_cast<std::streamsize>(binary.size())); }
        options.map = root / "external.glb"; write(options.map, external, binary);
        require(!viewer::loadModel(options.map).draws.empty(), "External-buffer GLB must be a valid viewer asset");
        rejects([&] { makeScene(options); }, "External buffers URI");
        compressFixture(options.map,packed);
        rejects([&] { multiplayer::loadSessionMap(logical); }, "External buffers URI");
        require(viewer::fileSha256(logical)!=viewer::fileSha256(map),"Stale packed map fingerprint");
        external = document; external["images"] = Json::array({{{"uri", "outside.png"}}});
        const auto image = root / "external-image.glb"; write(image, external, binary);
        rejects([&] { multiplayer::validateSessionGlb(image); }, "External images URI");
        const auto uppercase = root / "external.GLB"; write(uppercase, external, binary);
        rejects([&] { multiplayer::validateSessionGlb(uppercase); }, "External images URI");
        auto embedded = document;
        embedded["buffers"].push_back({{"byteLength", 4}, {"uri", "data:application/octet-stream;base64,AAAAAA=="}});
        const auto data = root / "data-uri.glb"; write(data, embedded, binary);
        multiplayer::validateSessionGlb(data);

        binary.clear(); auto zombie = geometry(binary, true);
        while (zombie["nodes"].size() < multiplayer::maxBones + 1) zombie["nodes"].push_back(Json::object());
        const auto times = binary.size(); number(binary, 0); number(binary, 1);
        const auto translations = binary.size(); for (int i = 0; i < 6; ++i) number(binary, 0);
        zombie["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", times}, {"byteLength", 8}});
        zombie["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", translations}, {"byteLength", 24}});
        zombie["accessors"].push_back({{"bufferView", 2}, {"componentType", 5126}, {"count", 2}, {"type", "SCALAR"}});
        zombie["accessors"].push_back({{"bufferView", 3}, {"componentType", 5126}, {"count", 2}, {"type", "VEC3"}});
        zombie["buffers"][0]["byteLength"] = binary.size();
        zombie["animations"] = Json::array({{{"name", "idle"},
            {"samplers", Json::array({{{"input", 2}, {"output", 3}}})},
            {"channels", Json::array({{{"sampler", 0}, {"target", {{"node", 0}, {"path", "translation"}}}}})}}});
        const auto rig = root / "large-rig.glb"; write(rig, zombie, binary);
        require(viewer::loadZombieModel(rig).skeleton.size() == 129, "Large skeleton must load in the shared viewer");
        checkAccentedModelPath(rig);
        options.map = map; options.zombieAssets = rig; options.zombieCount = 1;
        rejects([&] { makeScene(options); }, "129 skeleton nodes");
        zombie["nodes"].erase(zombie["nodes"].end() - 1);
        const auto boundary = root / "boundary-rig.glb"; write(boundary, zombie, binary);
        require(bool(std::ofstream(root / "boundary-rig.glb.zanim", std::ios::binary) << "invalid animation cache"),
                "Could not write animation cache fixture");
        const auto characters = root / "variants";
        std::filesystem::create_directories(characters);
        for (const auto* name : {"c", "a", "b"}) {
            zombie["nodes"][0]["name"] = name;
            write(characters / (std::string(name) + ".glb"), zombie, binary);
        }
        viewer::ZombieModelLoad models(viewer::zombieModelFiles(characters), 5, true);
        auto parallel = models.place({glm::mat4(1), glm::mat4(1)}, false, 3);
        require(parallel.assets.size() == 3 && parallel.instances.size() == 5 &&
                parallel.assets[0].skeleton[0].name == "a" && parallel.assets[1].skeleton[0].name == "b" &&
                parallel.assets[2].skeleton[0].name == "c" && parallel.instances[4].asset == 1 &&
                parallel.instances[4].removed && !parallel.instances[1].removed,
                "Concurrent model loading changed character order or dormant slot IDs");
        options.zombieAssets = boundary;
        const auto atLimit = makeScene(options);
        checkPlantCover(root/"mapped-cover",options);
        require(atLimit->zombies.assets[0].skeleton.size() == multiplayer::maxBones, "Compatible boundary skeleton rejected");
        // This tiny map cannot safely place 110,000 bodies. A replica must load
        // only shared assets and hidden ID slots, without a placement search.
        options.zombieCount = multiplayer::maxZombies;
        const auto replica = makeScene(options, multiplayer::SceneRole::Replica);
        for (const auto* layer : {&atLimit->zombies, &replica->zombies}) {
            const auto& asset = layer->assets.front();
            require(!asset.preparedAnimation && !asset.animation.at(0).frames.empty(),
                    "Both authority and replica must bake from source when the animation cache is invalid");
        }
        require(replica->zombies.instances.size() == 110000 &&
            std::all_of(replica->zombies.instances.begin(), replica->zombies.instances.end(),
                [](const auto& instance) { return instance.removed; }) && !replica->zombies.navigation(),
            "Large replica initialization generated visible placements or navigation");
        checkUploadMemory(*replica);
        options.zombieCount = multiplayer::maxZombies + 1;
        rejects([&] { makeScene(options, multiplayer::SceneRole::Replica); },
                "Zombie population exceeds multiplayer capacity");

        // A map door enables the shared reserve without requiring any eager
        // house generation. Keep this fixture far from the player spawn.
        std::vector<std::uint8_t> townBytes;
        auto town = geometry(townBytes, false);
        const auto doorOffset = townBytes.size();
        for (const glm::vec3 p : {glm::vec3(-.5f, 0, 0), {.5f, 0, 0}, {.5f, 2.1f, 0}, {-.5f, 2.1f, 0}})
            { number(townBytes, p.x); number(townBytes, p.y); number(townBytes, p.z); }
        for (const std::uint8_t index : {0, 1, 2, 0, 2, 3}) townBytes.push_back(index);
        while (townBytes.size() % 4) townBytes.push_back(0);
        town["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", doorOffset}, {"byteLength", 48}});
        town["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", doorOffset + 48}, {"byteLength", 6}});
        town["accessors"].push_back({{"bufferView", 2}, {"componentType", 5126}, {"count", 4}, {"type", "VEC3"}});
        town["accessors"].push_back({{"bufferView", 3}, {"componentType", 5121}, {"count", 6}, {"type", "SCALAR"}});
        town["meshes"].push_back({{"primitives", Json::array({{{"attributes", {{"POSITION", 2}}}, {"indices", 3}}})}});
        town["nodes"].push_back({{"mesh", 1}, {"name", "building_test_doors"}, {"translation", {20, 0, 0}}});
        town["scenes"][0]["nodes"].push_back(1);
        town["buffers"][0]["byteLength"] = townBytes.size();
        options.map = root / "town.glb"; options.zombieCount = 1;
        write(options.map, town, townBytes);
        const auto authority = makeScene(options);
        require(authority->interiorZombies && authority->interiorZombies->reserveCount() == 10000 &&
                authority->zombies.instances.size() == 10001 && !authority->zombies.instances[0].removed &&
                std::all_of(authority->zombies.instances.begin() + 1, authority->zombies.instances.end(),
                    [](const auto& z) { return z.removed; }) && authority->floorplans->residentCount() == 0,
                "Authority must allocate exactly 10,000 additional dormant slots before any interior loads");
        const auto configured = multiplayer::applySessionSettings(options, multiplayer::sessionSettings(options, *authority));
        const auto townReplica = makeScene(configured, multiplayer::SceneRole::Replica);
        require(townReplica->zombies.instances.size() == 10001 && !townReplica->interiorZombies &&
                townReplica->fingerprint == authority->fingerprint,
                "Replica must load the advertised reserve once with matching session identity");
        options.zombieCount = 0;
        const auto disabled = makeScene(options);
        require(disabled->zombies.instances.empty() && !disabled->interiorZombies,
                "Disabled zombie populations must not allocate an interior pool");
        std::cout << "Self-contained GLB and skeleton startup validation passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
