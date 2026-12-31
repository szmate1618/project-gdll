#include "scene.hpp"
#include <openssl/sha.h>
#include <array>
#include <fstream>
#include <iostream>
#include <locale>
#include <stdexcept>
#include <string_view>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
struct GroupedNumbers : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '_'; }
    std::string do_grouping() const override { return "\1"; }
};
std::string referenceFingerprint(std::string_view settingsBytes, std::uint32_t version = multiplayer::protocolVersion) {
    std::string reference{static_cast<char>(version), static_cast<char>(version >> 8),
                          static_cast<char>(version >> 16), static_cast<char>(version >> 24)};
    // Compiled native models must differ from clients without this catalog.
    reference += "native-furniture";
    reference.append("\x07\x00\x00\x00", 4);
    reference += "prefab-interiors";
    reference.append("\x03\x00\x00\x00", 4);
    reference += "shop-interiors";
    reference.append("\x01\x00\x00\x00", 4);
    reference += "industrial-interiors";
    reference.append("\x01\x00\x00\x00", 4);
    reference.append(settingsBytes);
    // hashlib.sha256(b'abc').hexdigest(), the content shared by both fixtures.
    reference += "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    SHA256(reinterpret_cast<const unsigned char*>(reference.data()), reference.size(), digest.data());
    std::string expected;
    for (const auto byte : digest) {
        expected += "0123456789abcdef"[byte >> 4];
        expected += "0123456789abcdef"[byte & 15];
    }
    return expected;
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Fixture directory argument missing");
        const std::filesystem::path directory(argv[1]);
        std::filesystem::create_directories(directory);
        const auto first = directory / "first.txt", second = directory / "second.txt";
        for (const auto& path : {first, second}) {
            std::ofstream file(path, std::ios::binary);
            file << "abc";
            if (!file) throw std::runtime_error("Cannot write fingerprint fixture");
        }
        for (const auto* mode : {"osm-tuned2", "orthophoto", "osm", "sentinel-astra", "none"}) {
            const char* args[] = {"client", "--vegetation", mode};
            const auto selected = multiplayer::parseOptions(3, const_cast<char**>(args), false);
            require(selected.vegetation.explicitSelection, "Multiplayer ignored vegetation selection");
            const char* repeated[] = {"server", "--vegetation", mode, "--vegetation", "osm"};
            bool rejected = false;
            try { (void)multiplayer::parseOptions(5, const_cast<char**>(repeated), true); }
            catch (const std::runtime_error&) { rejected = true; }
            require(rejected, "Multiplayer accepted conflicting vegetation presets");
        }
        multiplayer::Options options;
        {
            const char* args[] = {"client", "--no-terrain-horizon", "--no-sun-receiver-culling"};
            const auto defaults = multiplayer::parseOptions(1, const_cast<char**>(args), false);
            const auto sunOnly = multiplayer::parseOptions(2, const_cast<char**>(args), false);
            const auto disabled = multiplayer::parseOptions(3, const_cast<char**>(args), false);
            require(defaults.terrainHorizon && defaults.sunReceiverCulling &&
                    !sunOnly.terrainHorizon && sunOnly.sunReceiverCulling &&
                    !disabled.terrainHorizon && !disabled.sunReceiverCulling,
                    "Outdoor culling must default on and accept independent client opt-outs");
        }
        {
            const char* args[] = {"client", "--scenery-occlusion", "--scalar-scenery-occlusion"};
            const auto normal=multiplayer::parseOptions(2,const_cast<char**>(args),false);
            const auto fallback=multiplayer::parseOptions(3,const_cast<char**>(args),false);
            require(!options.sceneryOcclusion && normal.sceneryOcclusion && !normal.scalarScenery &&
                    fallback.sceneryOcclusion && fallback.scalarScenery,"Scenery CPU selection flags");
        }
        {
            const char* args[] = {"client", "--no-indoor-wall-occlusion"};
            require(multiplayer::parseOptions(1, const_cast<char**>(args), false).indoorWallOcclusion &&
                    !multiplayer::parseOptions(2, const_cast<char**>(args), false).indoorWallOcclusion,
                    "Indoor wall occlusion must default on and accept the client opt-out");
        }
        {
            const char* args[] = {"client", "--distant-scene-cache"};
            viewer::Settings saved;
            saved.graphics.distantScenery = viewer::distantSceneryDisabledIndex;
            require(multiplayer::parseOptions(1, const_cast<char**>(args), false, saved).graphics.distantScenery ==
                        viewer::distantSceneryDisabledIndex &&
                    multiplayer::parseOptions(2, const_cast<char**>(args), false, saved).graphics.distantScenery ==
                        viewer::distantSceneryShortcutIndex,
                    "Client ignored the distant cache flag");
        }
        for (const bool server : {false, true}) {
            const char* args[] = {"game", "--no-cars"};
            require(!multiplayer::parseOptions(2, const_cast<char**>(args), server).cars,
                    "Client/server ignored --no-cars");
        }
        options.forests = false;
        const glm::vec3 spawn{1.5f, -2.25f, 0};
        const auto fingerprint = multiplayer::sceneFingerprint(options, 7, spawn, {first});
        {
            const char* args[] = {"client", "--no-streetlights", "--streetlights"};
            require(multiplayer::parseOptions(1, const_cast<char**>(args), false).streetlights &&
                    !multiplayer::parseOptions(2, const_cast<char**>(args), false).streetlights &&
                    multiplayer::parseOptions(3, const_cast<char**>(args), false).streetlights,
                    "Mapped night lamps must default on and accept explicit off and on switches");
            const char* changing[] = {"client", "--no-weather", "--weather", "--no-lightning"};
            const auto normal = multiplayer::parseOptions(1, const_cast<char**>(changing), false);
            const auto fixed = multiplayer::parseOptions(2, const_cast<char**>(changing), false);
            const auto automatic = multiplayer::parseOptions(4, const_cast<char**>(changing), false);
            require(normal.weather.changing && !fixed.weather.changing && automatic.weather.changing &&
                    !automatic.lightning && !automatic.weather.rain,
                    "Weather must default on and accept independent forecast and lightning controls");
            const char* weather[] = {"client", "--tree-wind", "--fog-patches", "--clouds", "--rain"};
            const auto effects = multiplayer::parseOptions(5, const_cast<char**>(weather), false);
            require(!options.weather.treeWind && !options.weather.fogPatches && !options.weather.clouds && !options.weather.rain &&
                    effects.weather.treeWind && effects.weather.fogPatches && effects.weather.clouds && effects.weather.rain,
                    "Explicit weather overrides must default off");
            const char* debris[] = {"client", "--wind-debris"};
            const auto windy = multiplayer::parseOptions(2, const_cast<char**>(debris), false);
            require(windy.weather.windDebris && !windy.weather.treeWind && !windy.weather.rain && !windy.weather.fogPatches &&
                    !effects.weather.windDebris && !options.weather.windDebris,
                    "Forcing wind debris must leave the other weather overrides alone");
            const char* reduced[] = {"client", "--rain", "--no-puddles", "--no-tire-spray", "--no-roof-runoff"};
            const auto limited = multiplayer::parseOptions(5, const_cast<char**>(reduced), false);
            require(effects.rainEffects.puddles && effects.rainEffects.tireSpray && effects.rainEffects.roofRunoff &&
                    limited.weather.rain && !limited.rainEffects.puddles && !limited.rainEffects.tireSpray &&
                    !limited.rainEffects.roofRunoff, "Puddles, spray and runoff must follow rain unless opted out");
            auto lit = options;
            lit.weather.changing = false;
            lit.lightning = false;
            lit.weather.rain = true;
            lit.rainEffects = limited.rainEffects;
            lit.weather.clouds = true;
            lit.weather.treeWind = true;
            lit.weather.windDebris = true;
            lit.weather.fogPatches = true;
            lit.streetlights = false;
            require(multiplayer::sceneFingerprint(lit, 7, spawn, {first}) == fingerprint,
                    "Local visual effects must not change multiplayer identity");
        }
        // Golden bytes from Python's struct.pack('<II6f2B',
        // 7,0,100,1.5,-2.25,0,12,1200,1,0).
        // The protocol and native furniture catalog precede these settings.
        constexpr char referenceSettings[] =
            "\x07\x00\x00\x00\x00\x00\x00\x00"
            "\x00\x00\xc8\x42\x00\x00\xc0\x3f\x00\x00\x10\xc0"
            "\x00\x00\x00\x00\x00\x00\x40\x41\x00\x00\x96\x44\x01\x00";
        require(fingerprint == referenceFingerprint({referenceSettings, sizeof(referenceSettings) - 1}),
                "Scene fingerprint differs from the cross-platform reference");
        auto campaign = options;
        campaign.campaignMode = true;
        const auto campaignSettings = std::string(referenceSettings, sizeof(referenceSettings)-1) + "campaign-mariabesnyo-v1";
        std::vector<std::string> legacy;
        const auto current = multiplayer::sceneFingerprint(campaign, 7, spawn, {first}, {}, nullptr, &legacy);
        require(current == referenceFingerprint(campaignSettings) && legacy.size()==2 &&
                legacy[0] == referenceFingerprint(campaignSettings,141) && legacy[1] == referenceFingerprint(campaignSettings,142),
                "A compatible campaign save must still match its original world, separately from the handshake");
        const auto original = legacy;
        multiplayer::sceneFingerprint(campaign, 8, spawn, {first}, {}, nullptr, &legacy);
        require(legacy[0]!=original[0] && legacy[1]!=original[1], "Legacy campaign check ignored a changed population");
        require(multiplayer::sceneFingerprint(options, 7, spawn, {second}) == fingerprint,
                "Resource paths changed the fingerprint");
        auto cachedOptions = options;
        cachedOptions.graphics.distantScenery = viewer::distantSceneryDisabledIndex;
        cachedOptions.graphics.sceneryAtlas = true;
        require(multiplayer::sceneFingerprint(cachedOptions, 7, spawn, {first}) == fingerprint,
                "Client scenery cache must not change shared world identity");
        const auto previous = std::locale::global(std::locale(std::locale::classic(), new GroupedNumbers));
        const auto localized = multiplayer::sceneFingerprint(options, 7, spawn, {first});
        std::locale::global(previous);
        require(localized == fingerprint, "Locale changed the scene fingerprint");
        require(multiplayer::sceneFingerprint(options, 7, {1.5f, -2.25f, -0.0f}, {first}) == fingerprint,
                "Signed zero changed the scene fingerprint");
        auto changed = options;
        changed.indoorWallOcclusion = false;
        changed.terrainHorizon = false;
        changed.sceneryOcclusion = changed.scalarScenery = true;
        changed.sunReceiverCulling = false;
        changed.graphics.windowMode = viewer::WindowMode::Fullscreen;
        changed.graphics.openGLVersion = viewer::OpenGLVersion::GL43;
        changed.graphics.resolution = 0;
        changed.graphics.shadowCasters = viewer::ShadowCasters::Trees;
        changed.graphics.sunShadowResolution = 1024;
        changed.graphics.distantScenery = 1; changed.graphics.skipHighestDetail = true;
        changed.graphics.ambientOcclusion = viewer::AmbientOcclusionQuality::BakedCars;
        changed.graphics.vehicleLighting = false;
        changed.graphics.remoteHeadlightRange = 0;
        changed.graphics.cosmeticDetail = viewer::CosmeticDetail::Off;
        changed.graphics.predictiveScenery = false;
        changed.graphics.gpuQueueLimit = 3;
        changed.settingsFile = "userdata/settings.toml";
        changed.audioSettings.volume = .12f;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) == fingerprint,
                "Local display/audio settings changed the shared scene fingerprint");
        for (const char* value : {"960x540", "1280x720", "1920x1080"}) {
            const char* args[] = {"client", "--fullscreen", "--resolution", value};
            const auto size = multiplayer::parseOptions(4, const_cast<char**>(args), false).graphics.renderSize();
            require(std::to_string(size.x) + "x" + std::to_string(size.y) == value, "Incorrect render resolution");
        }
        for (const char* value : {"", "0x0", "960X540", "1280x720junk", "800x600"}) {
            const char* args[] = {"client", "--resolution", value};
            bool rejected = false;
            try { (void)multiplayer::parseOptions(3, const_cast<char**>(args), false); }
            catch (const std::runtime_error&) { rejected = true; }
            require(rejected, "Invalid render resolution was accepted");
        }
        changed = options;
        changed.dogCount = 1000;
        require(multiplayer::sceneFingerprint(changed,7,spawn,{first}) != fingerprint,"Dog population missing from fingerprint");
        changed = options;
        changed.cars = false;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) != fingerprint,
                "Disabled cars were not fingerprinted without a sidecar");
        changed = options;
        changed.zombieRadius = 101;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) != fingerprint, "Radius was not fingerprinted");
        require(multiplayer::sceneFingerprint(options, 8, spawn, {first}) != fingerprint, "Count was not fingerprinted");
        require(multiplayer::sceneFingerprint(options, 7, {1.5f, -2.25f, 1}, {first}) != fingerprint, "Spawn was not fingerprinted");
        changed = options; changed.trees = false;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) != fingerprint, "Tree setting was not fingerprinted");
        changed = options; changed.forests = true;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) != fingerprint, "Forest setting was not fingerprinted");
        changed = options; changed.dayNight.startHour = 0;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) != fingerprint, "Starting hour was not fingerprinted");
        changed = options; changed.dayNight.dayLengthSeconds = 0;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) != fingerprint, "Day length was not fingerprinted");
        changed = options;
        changed.vegetation.select("none");
        auto disabled = options;
        disabled.trees = disabled.forests = false;
        require(multiplayer::sceneFingerprint(changed, 7, spawn, {first}) ==
                multiplayer::sceneFingerprint(disabled, 7, spawn, {first}),
                "None preset must fingerprint the effective disabled vegetation");
        options.zombieRadius = 999.25f; options.trees = false; options.forests = true;
        // Same serialization as above, with count=1024, radius=999.25,
        // spawn=(0, 0.1, -123.5), and vegetation bytes (0, 1).
        constexpr char fractionalSettings[] =
            "\x00\x04\x00\x00\x00\x00\x00\x00"
            "\x00\xd0\x79\x44\x00\x00\x00\x00\xcd\xcc\xcc\x3d"
            "\x00\x00\xf7\xc2\x00\x00\x40\x41\x00\x00\x96\x44\x00\x01";
        require(multiplayer::sceneFingerprint(options, 1024, {0, .1f, -123.5f}, {first}) ==
                referenceFingerprint({fractionalSettings, sizeof(fractionalSettings) - 1}),
                "Fractional settings differ from the cross-platform reference");
        std::ofstream(second, std::ios::binary) << "abd";
        multiplayer::sceneFingerprint(campaign, 7, spawn, {second}, {}, nullptr, &legacy);
        require(legacy[0]!=original[0] && legacy[1]!=original[1], "Legacy campaign check ignored changed assets");
        require(multiplayer::sceneFingerprint(options, 1024, {0, .1f, -123.5f}, {second}) !=
                multiplayer::sceneFingerprint(options, 1024, {0, .1f, -123.5f}, {first}), "Resource content was not fingerprinted");
        std::cout << "Scene fingerprint checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
