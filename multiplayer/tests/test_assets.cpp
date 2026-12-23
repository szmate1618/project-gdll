#include "asset_validation.hpp"
#include "file_fingerprint.hpp"
#include "race_level.hpp"
#include <zstd.h>
#include "client/upload_memory.hpp"
#include "scene.hpp"
#include "session_settings.hpp"
#include <json.hpp>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using Json = nlohmann::json;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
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
    const multiplayer::Scene server(options);
    multiplayer::Scene client(options,{},std::nullopt,multiplayer::SceneRole::Replica);
    const glm::vec3 from(4,1,1), to(4,1,-9);
    require(server.fingerprint==client.fingerprint && client.crops && !server.crops &&
            !server.collision->perceptionLineOfSight(from,to) && client.collision->perceptionLineOfSight(from,to) &&
            server.collision->lineOfSight(from,to),"Only the authority should simulate mapped cover without forests");
    client.crops.reset(); // The renderer consumes this at startup.
    const auto rustles = [](const multiplayer::Scene& scene) {
        viewer::UndergrowthEmitter emitter;
        return emitter.update(.05f,{{4,0,-1}},{{4,0,-1.15f}},scene.undergrowth).has_value();
    };
    require(rustles(server) && rustles(client),"Server hearing and replica audio must share mapped placement");
    options.headless = true;
    layer["fields"][0]["cells"] = {{1,0}};
    std::ofstream(path)<<layer.dump();
    const multiplayer::Scene moved(options,{},std::nullopt,multiplayer::SceneRole::Replica);
    require(!moved.crops && moved.fingerprint!=server.fingerprint,"Placement changes must affect headless joins");
    std::ofstream(path)<<"unused";
    options.vegetation.select("none");
    const multiplayer::Scene disabled(options);
    require(disabled.collision->perceptionLineOfSight(from,to) && !rustles(disabled),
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
}
int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Fixture directory argument missing");
        const std::filesystem::path root(argv[1]); std::filesystem::create_directories(root);
        std::vector<std::uint8_t> binary; auto document = geometry(binary, false);
        const auto map = root / "ground.glb"; write(map, document, binary);
        multiplayer::Options options; options.map = map; options.trees = options.forests = false; options.zombieCount = 0;
        multiplayer::Scene valid(options);
        const auto packed = root / "packed.glb.zst";
        const auto logical = root / "packed.glb";
        compressFixture(map, packed);
        require(viewer::fileSha256(map)==viewer::fileSha256(packed) &&
                viewer::fileSha256(logical)==viewer::fileSha256(packed),"Changed compressed map identity");
        options.map = logical;
        multiplayer::Scene fromPack(options);
        require(valid.fingerprint==fromPack.fingerprint &&
                valid.model.draws.size()==fromPack.model.draws.size(),"Compressed-only installation mismatch");
        require(viewer::loadModel(packed).primitives.size()==valid.model.primitives.size(),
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
        rejects([&] { multiplayer::Scene invalid(options); }, "External buffers URI");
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
        options.map = map; options.zombieAssets = rig; options.zombieCount = 1;
        rejects([&] { multiplayer::Scene invalid(options); }, "129 skeleton nodes");
        zombie["nodes"].erase(zombie["nodes"].end() - 1);
        const auto boundary = root / "boundary-rig.glb"; write(boundary, zombie, binary);
        require(bool(std::ofstream(root / "boundary-rig.glb.zanim", std::ios::binary) << "invalid animation cache"),
                "Could not write animation cache fixture");
        options.zombieAssets = boundary;
        multiplayer::Scene atLimit(options);
        checkPlantCover(root/"mapped-cover",options);
        require(atLimit.zombies.assets[0].skeleton.size() == multiplayer::maxBones, "Compatible boundary skeleton rejected");
        // This tiny map cannot safely place 110,000 bodies. A replica must load
        // only shared assets and hidden ID slots, without a placement search.
        options.zombieCount = multiplayer::maxZombies;
        multiplayer::Scene replica(options, {}, std::nullopt, multiplayer::SceneRole::Replica);
        for (const auto* layer : {&atLimit.zombies, &replica.zombies}) {
            const auto& asset = layer->assets.front();
            require(!asset.preparedAnimation && !asset.animation.at(0).frames.empty(),
                    "Both authority and replica must bake from source when the animation cache is invalid");
        }
        require(replica.zombies.instances.size() == 110000 &&
            std::all_of(replica.zombies.instances.begin(), replica.zombies.instances.end(),
                [](const auto& instance) { return instance.removed; }) && !replica.zombies.navigation(),
            "Large replica initialization generated visible placements or navigation");
        checkUploadMemory(replica);
        options.zombieCount = multiplayer::maxZombies + 1;
        rejects([&] { multiplayer::Scene tooLarge(options, {}, std::nullopt, multiplayer::SceneRole::Replica); },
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
        multiplayer::Scene authority(options);
        require(authority.interiorZombies && authority.interiorZombies->reserveCount() == 10000 &&
                authority.zombies.instances.size() == 10001 && !authority.zombies.instances[0].removed &&
                std::all_of(authority.zombies.instances.begin() + 1, authority.zombies.instances.end(),
                    [](const auto& z) { return z.removed; }) && authority.floorplans->residentCount() == 0,
                "Authority must allocate exactly 10,000 additional dormant slots before any interior loads");
        const auto configured = multiplayer::applySessionSettings(options, multiplayer::sessionSettings(options, authority));
        multiplayer::Scene townReplica(configured, {}, std::nullopt, multiplayer::SceneRole::Replica);
        require(townReplica.zombies.instances.size() == 10001 && !townReplica.interiorZombies &&
                townReplica.fingerprint == authority.fingerprint,
                "Replica must load the advertised reserve once with matching session identity");
        options.zombieCount = 0;
        multiplayer::Scene disabled(options);
        require(disabled.zombies.instances.empty() && !disabled.interiorZombies,
                "Disabled zombie populations must not allocate an interior pool");
        std::cout << "Self-contained GLB and skeleton startup validation passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
