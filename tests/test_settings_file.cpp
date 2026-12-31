#include "settings_file.hpp"
#include "application_paths.hpp"
#include <chrono>
#include <limits>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
bool same(const viewer::Settings& first, const viewer::Settings& second) {
    const auto& a = first.graphics; const auto& b = second.graphics;
    return a.windowMode == b.windowMode && a.openGLVersion == b.openGLVersion &&
        a.resolution == b.resolution && a.distantScenery == b.distantScenery &&
        a.shadowCasters == b.shadowCasters && a.sunShadowResolution == b.sunShadowResolution &&
        a.skipHighestDetail == b.skipHighestDetail &&
        a.ambientOcclusion == b.ambientOcclusion && a.vehicleLighting == b.vehicleLighting &&
        a.remoteHeadlightRange == b.remoteHeadlightRange && a.sceneryAtlas == b.sceneryAtlas &&
        a.predictiveScenery == b.predictiveScenery && a.gpuQueueLimit == b.gpuQueueLimit &&
        a.cosmeticDetail == b.cosmeticDetail && first.audio.volume == second.audio.volume && first.audio.voice == second.audio.voice;
}
struct Scratch {
    std::filesystem::path path = viewer::executableDirectory() /
        ("settings-file-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch() { std::filesystem::create_directory(path); }
    ~Scratch() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
};
}
int main() {
    try {
        Scratch scratch;
        const auto defaultPath = viewer::executableDirectory() / "userdata/settings.toml";
        require(viewer::settingsPath() == defaultPath, "Preferences must live beside the executable");
        const auto previous = std::filesystem::current_path();
        std::filesystem::current_path(scratch.path);
        const auto fromOtherDirectory = viewer::settingsPath();
        std::filesystem::current_path(previous);
        require(fromOtherDirectory == defaultPath, "Working directory must not change the preference location");
        const auto path = scratch.path / std::filesystem::u8path(u8"user data/Áron/settings.toml");
        require(!viewer::loadSettings(path), "Missing settings must use defaults");
        require(!std::filesystem::exists(path.parent_path()), "Reading missing settings must not create directories");
        const auto privacy = scratch.path / "userdata/privacy.toml";
        require(viewer::privacySettingsPath() == defaultPath.parent_path() / "privacy.toml",
                "Privacy preferences must live beside the other user settings");
        require(viewer::loadPrivacySettings(privacy).generateCrashDumps && !std::filesystem::exists(privacy.parent_path()),
                "Fresh installs must default to local crash dumps without writing a file");
        viewer::savePrivacySettings(privacy, {false});
        viewer::saveSettings(privacy.parent_path() / "settings.toml", {});
        require(!viewer::loadPrivacySettings(privacy).generateCrashDumps,
                "Saving graphics and audio defaults must preserve the crash dump opt-out");
        viewer::savePrivacySettings(privacy, {true});
        require(viewer::loadPrivacySettings(privacy).generateCrashDumps, "Crash dumps must be re-enableable");
        for (const auto* invalid : {"schema_version = 1\n", "schema_version = 1\ngenerate_crash_dumps = 'false'\n",
                                    "schema_version = 2\ngenerate_crash_dumps = true\n"}) {
            std::ofstream(privacy) << invalid;
            bool failed = false;
            try { (void)viewer::loadPrivacySettings(privacy); } catch (const std::exception&) { failed = true; }
            require(failed, "An invalid privacy file must never silently enable crash dumps");
        }
        viewer::Settings chosen;
        require(chosen.graphics.sunShadowResolution == 3072, "Sun shadows must default to 3072 pixels");
        chosen.graphics.sunShadowResolution = 1536; // Custom viewer override.
        require(chosen.graphics.vehicleLighting, "Vehicle lighting must default to on");
        require(chosen.graphics.remoteHeadlightRange == 60, "Other cars must default to full headlight range");
        chosen.graphics.vehicleLighting = false;
        using viewer::WindowMode;
        using viewer::OpenGLVersion;
        require(chosen.graphics.windowMode == WindowMode::Maximized && chosen.graphics.openGLVersion == OpenGLVersion::Auto,
                "Default display must use a maximized window and automatic OpenGL selection");
        chosen.graphics.windowMode = WindowMode::Fullscreen;
        chosen.graphics.openGLVersion = OpenGLVersion::GL43;
        chosen.graphics.resolution = 2; chosen.graphics.distantScenery = 0;
        chosen.graphics.shadowCasters = viewer::ShadowCasters::Npcs; chosen.graphics.skipHighestDetail = true;
        using AO = viewer::AmbientOcclusionQuality;
        chosen.graphics.ambientOcclusion = AO::Balanced;
        chosen.graphics.sceneryAtlas = true;
        chosen.graphics.predictiveScenery = false;
        chosen.graphics.gpuQueueLimit = 3;
        chosen.graphics.cosmeticDetail = viewer::CosmeticDetail::Low;
        chosen.audio.volume = .37f;
        chosen.audio.voice = {viewer::VoiceMode::Activation, .42f, 1.75f, -32, 460};
        viewer::saveSettings(path, chosen);
        require(same(*viewer::loadSettings(path), chosen), "All graphics and audio settings must survive a save/load round trip");
        for (int resolution = 0; resolution < 3; ++resolution)
            for (int distance = 0; distance < static_cast<int>(viewer::distantSceneryDistances.size()); ++distance)
                for (int casters = 0; casters < 5; ++casters) {
                    chosen.graphics.resolution = resolution; chosen.graphics.distantScenery = distance;
                    chosen.graphics.shadowCasters = static_cast<viewer::ShadowCasters>(casters);
                    viewer::saveSettings(path, chosen);
                    require(same(*viewer::loadSettings(path), chosen), "Every supported selector value must round-trip");
                }
        for (const int meters : {0, 2, 10, 30, 60}) {
            chosen.graphics.remoteHeadlightRange = meters;
            viewer::saveSettings(path, chosen);
            require(same(*viewer::loadSettings(path), chosen), "Each headlight limit must survive with vehicle lighting off");
        }
        for (const int pixels : {1024, 2048, 3072}) {
            chosen.graphics.sunShadowResolution = pixels;
            viewer::saveSettings(path, chosen);
            require(same(*viewer::loadSettings(path), chosen), "Sun shadow sizes must round-trip with the caster choice");
        }
        for (auto detail : {viewer::CosmeticDetail::Off, viewer::CosmeticDetail::Low,
                            viewer::CosmeticDetail::Cached, viewer::CosmeticDetail::Full}) {
            chosen.graphics.cosmeticDetail = detail;
            viewer::saveSettings(path, chosen);
            require(same(*viewer::loadSettings(path), chosen), "Cosmetic detail must round-trip independently");
        }
        for (auto quality : {AO::BakedOnly, AO::BakedCars, AO::Balanced, AO::Full}) {
            chosen.graphics.ambientOcclusion = quality;
            viewer::saveSettings(path, chosen);
            require(same(*viewer::loadSettings(path), chosen), "Ambient occlusion must round-trip independently");
        }
        viewer::saveSettings(path, viewer::Settings{});
        require(same(*viewer::loadSettings(path), viewer::Settings{}), "Reset defaults must replace an existing save");
        auto invalid = chosen; invalid.graphics.resolution = 5;
        bool rejected = false;
        try { viewer::saveSettings(path, invalid); } catch (const std::exception&) { rejected = true; }
        require(rejected && same(*viewer::loadSettings(path), viewer::Settings{}),
                "Invalid writes must preserve the last good preferences");
        for (auto bad : {0, 1}) {
            invalid = chosen;
            if (bad == 0) invalid.graphics.windowMode = static_cast<WindowMode>(3);
            else invalid.graphics.openGLVersion = static_cast<OpenGLVersion>(3);
            rejected = false;
            try { viewer::saveSettings(path, invalid); } catch (const std::invalid_argument&) { rejected = true; }
            require(rejected && same(*viewer::loadSettings(path), viewer::Settings{}),
                    "Invalid display options must preserve the last good save");
        }
        invalid = chosen;
        invalid.graphics.cosmeticDetail = static_cast<viewer::CosmeticDetail>(4);
        rejected = false;
        try { viewer::saveSettings(path, invalid); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected && same(*viewer::loadSettings(path), viewer::Settings{}),
                "Invalid cosmetic detail must preserve the last good save");
        invalid = chosen;
        invalid.graphics.ambientOcclusion = static_cast<AO>(4);
        rejected = false;
        try { viewer::saveSettings(path, invalid); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected && same(*viewer::loadSettings(path), viewer::Settings{}),
                "Invalid ambient occlusion must preserve the last good save");
        for (const int pixels : {255, 8193}) {
            invalid = chosen;
            invalid.graphics.sunShadowResolution = pixels;
            rejected = false;
            try { viewer::saveSettings(path, invalid); } catch (const std::invalid_argument&) { rejected = true; }
            require(rejected && same(*viewer::loadSettings(path), viewer::Settings{}),
                    "Invalid sun shadow sizes must preserve the last good save");
        }
        for (const int limit : {-1, 4}) {
            invalid = chosen;
            invalid.graphics.gpuQueueLimit = limit;
            rejected = false;
            try { viewer::saveSettings(path, invalid); } catch (const std::invalid_argument&) { rejected = true; }
            require(rejected && same(*viewer::loadSettings(path), viewer::Settings{}),
                    "Invalid GPU queue limits must preserve the last good save");
        }
        for (const float volume : {0.f, .6f, 1.f}) {
            chosen.audio.volume = volume;
            viewer::saveSettings(path, chosen);
            require(same(*viewer::loadSettings(path), chosen), "Mute and full volume must round-trip with graphics intact");
        }
        for (const float volume : {-0.01f, 1.01f, std::numeric_limits<float>::quiet_NaN(),
                                   std::numeric_limits<float>::infinity()}) {
            auto badAudio = chosen; badAudio.audio.volume = volume;
            rejected = false;
            try { viewer::saveSettings(path, badAudio); } catch (const std::exception&) { rejected = true; }
            require(rejected && same(*viewer::loadSettings(path), chosen), "Invalid volume must preserve the last good save");
        }
        const std::string valid = "schema_version = 1\n[graphics]\nfullscreen = false\nrender_resolution = \"1280x720\"\n"
            "distant_scenery_meters = 0\nshadow_casters = \"objects\"\nskip_highest_detail = false\n[audio]\nvolume = 0.6\n";
        const auto malformed = scratch.path / "invalid.toml";
        std::ofstream(malformed, std::ios::binary) << valid;
        const auto oldSettings = viewer::loadSettings(malformed);
        require(oldSettings && oldSettings->graphics.windowMode == WindowMode::Windowed &&
                oldSettings->graphics.openGLVersion == OpenGLVersion::Auto, "Older settings must use automatic OpenGL selection");
        auto maximized = valid;
        maximized.replace(maximized.find("false"), 5, "true");
        std::ofstream(malformed, std::ios::binary) << maximized;
        require(viewer::loadSettings(malformed)->graphics.windowMode == WindowMode::Maximized,
                "Older maximized preferences must not take over a monitor");
        require(oldSettings && !oldSettings->graphics.sceneryAtlas &&
                oldSettings->graphics.distantScenery == viewer::distantSceneryDisabledIndex,
                "Preserve an older disabled cache and default to the single image");
        require(oldSettings && oldSettings->graphics.ambientOcclusion == AO::BakedOnly, "Older settings must default ambient occlusion to off");
        require(oldSettings->graphics.sunShadowResolution == 3072, "Older settings must use the new sunlight default");
        require(oldSettings->graphics.vehicleLighting, "Older settings must default vehicle lighting to on");
        require(oldSettings->graphics.remoteHeadlightRange == 60, "Older settings must retain adaptive headlights");
        require(oldSettings->graphics.cosmeticDetail == viewer::CosmeticDetail::Cached, "Older settings must default to Cached");
        const auto readGraphics = [&](const std::string& graphics) {
            auto text = valid;
            text.insert(text.find("[audio]"), graphics + "\n");
            std::ofstream(malformed, std::ios::binary) << text;
            return viewer::loadSettings(malformed)->graphics;
        };
        require(readGraphics("window_mode = 'fullscreen'").windowMode == WindowMode::Fullscreen,
                "Explicit window mode must take precedence over the old boolean");
        require(readGraphics("world_shading_cache = true").cosmeticDetail == viewer::CosmeticDetail::Cached &&
                readGraphics("world_shading_cache = false").cosmeticDetail == viewer::CosmeticDetail::Full &&
                readGraphics("world_shading_cache = false\ncosmetic_detail = 'off'").cosmeticDetail == viewer::CosmeticDetail::Off,
                "Migrate the old checkbox only when there is no explicit slider setting");
        require(readGraphics("ambient_occlusion = true").ambientOcclusion == AO::Full &&
                readGraphics("ambient_occlusion = false").ambientOcclusion == AO::BakedOnly &&
                readGraphics("ambient_occlusion = false\nambient_occlusion_quality = 'baked-cars'").ambientOcclusion == AO::BakedCars,
                "Preserve old AO settings and prefer an explicit slider setting");
        require(oldSettings->graphics.predictiveScenery && oldSettings->graphics.gpuQueueLimit == 0,
                "Older settings must enable prediction and keep driver scheduling");
        require(oldSettings && oldSettings->audio.voice == viewer::VoiceSettings{}, "Existing settings without voice preferences must keep working");
        for (int field = 0; field < 5; ++field) {
            auto badVoice = chosen;
            switch (field) {
            case 0: badVoice.audio.voice.mode = static_cast<viewer::VoiceMode>(99); break;
            case 1: badVoice.audio.voice.volume = -1; break;
            case 2: badVoice.audio.voice.microphoneGain = std::numeric_limits<float>::quiet_NaN(); break;
            case 3: badVoice.audio.voice.thresholdDb = -100; break;
            case 4: badVoice.audio.voice.releaseMs = 2000; break;
            }
            rejected = false;
            try { viewer::saveSettings(path, badVoice); } catch (const std::exception&) { rejected = true; }
            require(rejected && same(*viewer::loadSettings(path), chosen), "Invalid voice edits must preserve the last good preferences");
        }
        for (const auto& replacement : {std::pair<std::string, std::string>{"schema_version = 1", "schema_version = 9"},
                {"fullscreen = false", "fullscreen = 1"}, {"1280x720", "800x600"},
                {"[audio]", "window_mode = 'bordered'\n[audio]"},
                {"[audio]", "window_mode = true\n[audio]"},
                {"[audio]", "opengl_version = '4.0'\n[audio]"},
                {"[audio]", "opengl_version = 4.3\n[audio]"},
                {"distant_scenery_meters = 0", "distant_scenery_meters = 501"}, {"objects", "anything"},
                {"skip_highest_detail = false", "skip_highest_detail = 'false'"},
                {"[audio]", "sun_shadow_resolution = 0\n[audio]"},
                {"[audio]", "sun_shadow_resolution = 4294970368\n[audio]"},
                {"[audio]", "sun_shadow_resolution = '1024'\n[audio]"},
                {"[audio]", "scenery_atlas = 'false'\n[audio]"},
                {"[audio]", "predictive_scenery = 1\n[audio]"},
                {"[audio]", "gpu_queue_limit = -1\n[audio]"},
                {"[audio]", "gpu_queue_limit = 4\n[audio]"},
                {"[audio]", "gpu_queue_limit = 4294967297\n[audio]"},
                {"[audio]", "gpu_queue_limit = 1.5\n[audio]"},
                {"[audio]", "world_shading_cache = 'false'\n[audio]"},
                {"[audio]", "cosmetic_detail = 'ultra'\n[audio]"},
                {"[audio]", "cosmetic_detail = 2\n[audio]"},
                {"[audio]", "ambient_occlusion = 'false'\n[audio]"},
                {"[audio]", "ambient_occlusion_quality = 'ultra'\n[audio]"},
                {"[audio]", "ambient_occlusion_quality = true\n[audio]"},
                {"[audio]", "vehicle_lighting = 'false'\n[audio]"},
                {"[audio]", "remote_headlight_range_meters = -1\n[audio]"},
                {"[audio]", "remote_headlight_range_meters = 15\n[audio]"},
                {"[audio]", "remote_headlight_range_meters = 4294967298\n[audio]"},
                {"[audio]", "remote_headlight_range_meters = 2.5\n[audio]"},
                {"volume = 0.6", "volume = -0.1"}, {"volume = 0.6", "volume = 1.1"},
                {"volume = 0.6", "volume = nan"}, {"volume = 0.6", "volume = inf"},
                {"volume = 0.6", "volume = 'loud'"}, {"[audio]", "[missing]"}}) {
            auto contents = valid;
            contents.replace(contents.find(replacement.first), replacement.first.size(), replacement.second);
            std::ofstream(malformed, std::ios::binary) << contents;
            rejected = false;
            try { (void)viewer::loadSettings(malformed); } catch (const std::exception&) { rejected = true; }
            if (!rejected) throw std::runtime_error("Invalid setting was accepted: " + replacement.second);
        }
        require(!viewer::readSettings(malformed), "Startup must recover from a bad save");
        require(std::filesystem::exists(malformed), "Reading a bad save must leave it available for recovery");
        for (const auto& entry : std::filesystem::directory_iterator(path.parent_path()))
            require(entry.path() == path, "Successful saves must not leave temporary files behind");
        const auto legacy = scratch.path / "graphics.toml";
        const auto shared = scratch.path / "settings.toml";
        auto legacyText = valid;
        legacyText.replace(legacyText.find("1280x720"), 8, "960x540");
        legacyText.erase(legacyText.find("[audio]"));
        legacyText.erase(legacyText.find("[graphics]"), std::string("[graphics]\n").size());
        std::ofstream(legacy, std::ios::binary) << legacyText;
        auto migrated = viewer::readSettings(shared);
        require(migrated && migrated->graphics.windowMode == WindowMode::Maximized && migrated->graphics.resolution == 0 &&
                migrated->graphics.distantScenery == viewer::distantSceneryDisabledIndex && migrated->audio.volume == .6f,
                "Legacy graphics must adopt maximized startup and preserve render preferences");
        require(!std::filesystem::exists(shared), "Reading legacy preferences must not write a shared save");
        migrated->audio.volume = .21f;
        migrated->graphics.windowMode = WindowMode::Windowed;
        viewer::saveSettings(shared, *migrated);
        const auto restored = viewer::readSettings(shared);
        require(restored && restored->graphics.windowMode == WindowMode::Windowed && restored->audio.volume == .21f,
                "Explicit windowed preferences in the shared save must take precedence over legacy graphics");
        std::ifstream legacyInput(legacy, std::ios::binary);
        const std::string remainingLegacy((std::istreambuf_iterator<char>(legacyInput)), {});
        require(remainingLegacy == legacyText, "Migration must leave the legacy save untouched");
        std::ofstream(shared, std::ios::binary) << "broken = [";
        require(!viewer::readSettings(shared), "A malformed shared save must not silently load stale legacy settings");
        std::cout << "Shared settings persistence tests passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
