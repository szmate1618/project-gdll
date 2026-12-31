#include "settings_file.hpp"
#include "application_paths.hpp"
#include <toml++/toml.hpp>
#include <chrono>
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace viewer {
namespace {
constexpr std::array<const char*, 5> casterNames{"none", "buildings", "trees", "npcs", "objects"};
constexpr std::array<const char*, 3> voiceModes{"push_to_talk", "activation", "disabled"};
template<class T> T required(const toml::table& table, const char* key) {
    const auto value = table[key].value_exact<T>();
    if (!value) throw std::runtime_error(std::string("Missing or invalid setting: ") + key);
    return *value;
}
}
std::filesystem::path settingsPath() { return userDataDirectory() / "settings.toml"; }
void validateGraphicsSettings(const GraphicsSettings& settings) {
    remoteHeadlightRangeIndex(settings.remoteHeadlightRange);
    if (settings.windowMode < WindowMode::Windowed || settings.windowMode > WindowMode::Fullscreen ||
        settings.openGLVersion < OpenGLVersion::Auto || settings.openGLVersion > OpenGLVersion::GL43 ||
        settings.resolution < 0 || settings.resolution >= static_cast<int>(renderResolutions.size()) ||
        !validSunShadowResolution(settings.sunShadowResolution) ||
        settings.cosmeticDetail < CosmeticDetail::Off || settings.cosmeticDetail > CosmeticDetail::Full ||
        settings.ambientOcclusion < AmbientOcclusionQuality::BakedOnly || settings.ambientOcclusion > AmbientOcclusionQuality::Full ||
        settings.gpuQueueLimit < 0 || settings.gpuQueueLimit > maxGpuQueueLimit ||
        settings.distantScenery < 0 || settings.distantScenery >= static_cast<int>(distantSceneryDistances.size()) ||
        settings.shadowCasters < ShadowCasters::None || settings.shadowCasters > ShadowCasters::Objects)
        throw std::invalid_argument("Invalid graphics settings");
}
namespace {
GraphicsSettings parseGraphics(const toml::table& table) {
    GraphicsSettings result;
    if (table.contains("window_mode")) {
        const auto mode = required<std::string>(table, "window_mode");
        const auto found = std::find(windowModeNames.begin(), windowModeNames.end(), mode);
        if (found == windowModeNames.end()) throw std::runtime_error("Invalid window mode");
        result.windowMode = static_cast<WindowMode>(found - windowModeNames.begin());
    } else {
        // The old two-button menu saved Maximized as fullscreen = true.
        result.windowMode = required<bool>(table, "fullscreen") ? WindowMode::Maximized : WindowMode::Windowed;
    }
    if (table.contains("opengl_version"))
        result.openGLVersion = parseOpenGLVersion(required<std::string>(table, "opengl_version"));
    result.skipHighestDetail = required<bool>(table, "skip_highest_detail");
    if (table.contains("sun_shadow_resolution")) {
        const auto pixels = required<std::int64_t>(table, "sun_shadow_resolution");
        if (!validSunShadowResolution(pixels)) throw std::invalid_argument("Invalid sun shadow resolution");
        result.sunShadowResolution = static_cast<int>(pixels);
    }
    if (table.contains("scenery_atlas")) result.sceneryAtlas = required<bool>(table, "scenery_atlas");
    if (table.contains("predictive_scenery")) result.predictiveScenery = required<bool>(table, "predictive_scenery");
    if (table.contains("gpu_queue_limit")) {
        const auto limit = required<std::int64_t>(table, "gpu_queue_limit");
        if (limit < 0 || limit > maxGpuQueueLimit) throw std::invalid_argument("Invalid GPU queue limit");
        result.gpuQueueLimit = static_cast<int>(limit);
    }
    if (table.contains("cosmetic_detail"))
        result.cosmeticDetail = parseCosmeticDetail(required<std::string>(table, "cosmetic_detail"));
    else if (table.contains("world_shading_cache"))
        result.cosmeticDetail = required<bool>(table, "world_shading_cache") ? CosmeticDetail::Cached : CosmeticDetail::Full;
    if (table.contains("ambient_occlusion_quality"))
        result.ambientOcclusion = parseAmbientOcclusion(required<std::string>(table, "ambient_occlusion_quality"));
    else if (table.contains("ambient_occlusion"))
        result.ambientOcclusion = required<bool>(table, "ambient_occlusion") ? AmbientOcclusionQuality::Full : AmbientOcclusionQuality::BakedOnly;
    if (table.contains("vehicle_lighting")) result.vehicleLighting = required<bool>(table, "vehicle_lighting");
    if (table.contains("remote_headlight_range_meters")) {
        const auto meters = required<std::int64_t>(table, "remote_headlight_range_meters");
        result.remoteHeadlightRange = remoteHeadlightRanges[remoteHeadlightRangeIndex(meters)];
    }
    result.resolution = parseRenderResolution(required<std::string>(table, "render_resolution"));
    const auto distance = required<std::int64_t>(table, "distant_scenery_meters");
    const auto casters = required<std::string>(table, "shadow_casters");
    result.distantScenery = -1;
    result.shadowCasters = static_cast<ShadowCasters>(-1);
    for (std::size_t i = 0; i < distantSceneryDistances.size(); ++i)
        if (distance == distantSceneryDistances[i]) result.distantScenery = static_cast<int>(i);
    for (std::size_t i = 0; i < casterNames.size(); ++i)
        if (casters == casterNames[i]) result.shadowCasters = static_cast<ShadowCasters>(i);
    validateGraphicsSettings(result);
    return result;
}
}
std::optional<Settings> loadSettings(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return {};
    const auto table = toml::parse_file(path.u8string());
    if (required<std::int64_t>(table, "schema_version") != 1) throw std::runtime_error("Unsupported settings version");
    const auto* graphics = table["graphics"].as_table();
    const auto* audio = table["audio"].as_table();
    if (!graphics || !audio) throw std::runtime_error("Settings require graphics and audio sections");
    Settings result;
    result.graphics = parseGraphics(*graphics);
    const auto volume = (*audio)["volume"].value<double>();
    if (!volume || !std::isfinite(*volume) || *volume < 0 || *volume > 1)
        throw std::runtime_error("Audio volume must be a number between 0 and 1");
    result.audio.volume = static_cast<float>(*volume);
    if (const auto* voice = (*audio)["voice"].as_table()) {
        auto& preferences = result.audio.voice;
        const auto mode = required<std::string>(*voice, "mode");
        const auto found = std::find(voiceModes.begin(), voiceModes.end(), mode);
        if (found == voiceModes.end()) throw std::runtime_error("Invalid voice mode");
        preferences.mode = static_cast<VoiceMode>(found - voiceModes.begin());
        preferences.volume = static_cast<float>(required<double>(*voice, "volume"));
        preferences.microphoneGain = static_cast<float>(required<double>(*voice, "microphone_gain"));
        preferences.thresholdDb = static_cast<float>(required<double>(*voice, "threshold_db"));
        const auto release = required<std::int64_t>(*voice, "release_ms");
        if (release < 100 || release > 1000) throw std::runtime_error("Invalid voice release time");
        preferences.releaseMs = static_cast<int>(release);
    } else if ((*audio).contains("voice")) throw std::runtime_error("Voice settings must be a table");
    validateSettings(result);
    return result;
}
std::optional<Settings> readSettings(const std::filesystem::path& path) {
    try {
        if (const auto saved = loadSettings(path)) return saved;
        const auto legacy = path.parent_path() / "graphics.toml";
        if (!std::filesystem::exists(legacy)) return {};
        const auto table = toml::parse_file(legacy.u8string());
        if (required<std::int64_t>(table, "schema_version") != 1)
            throw std::runtime_error("Unsupported legacy graphics settings version");
        auto graphics = parseGraphics(table);
        // The legacy file predates maximized windows as the startup default.
        // Import render preferences without retaining its old windowed default.
        graphics.windowMode = GraphicsSettings{}.windowMode;
        return Settings{graphics, {}};
    } catch (const std::exception& error) {
        std::cerr << "Settings: " << error.what() << "; using startup defaults (" << path.u8string() << ")\n";
        return {};
    }
}
void validateSettings(const Settings& settings) {
    validateGraphicsSettings(settings.graphics);
    if (!std::isfinite(settings.audio.volume) || settings.audio.volume < 0 || settings.audio.volume > 1)
        throw std::invalid_argument("Audio volume must be between 0 and 1");
    const auto& voice = settings.audio.voice;
    if (voice.mode < VoiceMode::PushToTalk || voice.mode > VoiceMode::Disabled ||
        !std::isfinite(voice.volume) || voice.volume < 0 || voice.volume > 1 ||
        !std::isfinite(voice.microphoneGain) || voice.microphoneGain < 0 || voice.microphoneGain > 4 ||
        !std::isfinite(voice.thresholdDb) || voice.thresholdDb < -60 || voice.thresholdDb > -10 ||
        voice.releaseMs < 100 || voice.releaseMs > 1000)
        throw std::invalid_argument("Invalid voice settings");
}
namespace {
template<class Write, class Validate>
void saveSettingsFile(const std::filesystem::path& path, Write write, Validate validate) {
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    auto temporary = path;
    temporary += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
    try {
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            write(output);
            output.flush();
            if (!output) throw std::runtime_error("Cannot write settings");
        }
        validate(temporary);
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace settings");
#else
        std::filesystem::rename(temporary, path);
#endif
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
}
}
void saveSettings(const std::filesystem::path& path, const Settings& preferences) {
    validateSettings(preferences);
    const auto& settings = preferences.graphics;
    saveSettingsFile(path, [&](std::ostream& output) {
        // Older clients still require the two-state field in schema 1.
        output << "schema_version = 1\n\n[graphics]\nfullscreen = " << (settings.windowMode == WindowMode::Windowed ? "false" : "true")
               << "\nwindow_mode = \"" << windowModeNames.at(static_cast<int>(settings.windowMode)) << '"'
               << "\nopengl_version = \"" << openGLVersionNames.at(static_cast<int>(settings.openGLVersion)) << '"'
               << "\nrender_resolution = \"" << resolutionName(settings.resolution)
               << "\"\ndistant_scenery_meters = " << static_cast<int>(distantSceneryDistances[settings.distantScenery])
               << "\nshadow_casters = \"" << casterNames[static_cast<int>(settings.shadowCasters)]
               << "\"\nsun_shadow_resolution = " << settings.sunShadowResolution
               << "\nskip_highest_detail = " << (settings.skipHighestDetail ? "true" : "false")
               << "\nscenery_atlas = " << (settings.sceneryAtlas ? "true" : "false")
               << "\npredictive_scenery = " << (settings.predictiveScenery ? "true" : "false")
               << "\ngpu_queue_limit = " << settings.gpuQueueLimit
               << "\ncosmetic_detail = \"" << cosmeticDetailNames.at(static_cast<int>(settings.cosmeticDetail)) << '"'
               << "\nambient_occlusion_quality = \"" << ambientOcclusionNames.at(static_cast<int>(settings.ambientOcclusion)) << '"'
               << "\nvehicle_lighting = " << (settings.vehicleLighting ? "true" : "false")
               << "\nremote_headlight_range_meters = " << settings.remoteHeadlightRange
               << "\n\n[audio]\nvolume = " << toml::value<double>(preferences.audio.volume) << '\n';
        const auto& voice = preferences.audio.voice;
        output << "\n[audio.voice]\nmode = \"" << voiceModes.at(static_cast<int>(voice.mode))
               << "\"\nvolume = " << toml::value<double>(voice.volume)
               << "\nmicrophone_gain = " << toml::value<double>(voice.microphoneGain)
               << "\nthreshold_db = " << toml::value<double>(voice.thresholdDb)
               << "\nrelease_ms = " << voice.releaseMs << '\n';
    }, loadSettings);
}
void writeSettings(const std::filesystem::path& path, const Settings& settings) {
    if (path.empty()) return;
    try { saveSettings(path, settings); }
    catch (const std::exception& error) {
        std::cerr << "Settings could not be saved to " << path.u8string() << ": " << error.what() << '\n';
    }
}
std::filesystem::path privacySettingsPath() { return userDataDirectory() / "privacy.toml"; }
PrivacySettings loadPrivacySettings(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return {};
    const auto table = toml::parse_file(path.u8string());
    if (required<std::int64_t>(table, "schema_version") != 1)
        throw std::runtime_error("Unsupported privacy settings version");
    return {required<bool>(table, "generate_crash_dumps")};
}
void savePrivacySettings(const std::filesystem::path& path, PrivacySettings privacy) {
    saveSettingsFile(path, [&](std::ostream& output) {
        output << "schema_version = 1\ngenerate_crash_dumps = "
               << (privacy.generateCrashDumps ? "true" : "false") << '\n';
    }, loadPrivacySettings);
}
}
