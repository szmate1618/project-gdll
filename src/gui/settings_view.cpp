#include "settings_view.hpp"
#include <RmlUi/Core.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace viewer {
namespace {
constexpr std::array<const char*, maxGpuQueueLimit + 1> queueButtons{
    "graphics-queue-driver", "graphics-queue-1", "graphics-queue-2", "graphics-queue-3"};
struct SunShadowButton {
    const char* id;
    int pixels;
};
constexpr std::array<SunShadowButton, 3> sunShadowButtons{{
    {"graphics-sun-1024", 1024}, {"graphics-sun-2048", 2048}, {"graphics-sun-3072", 3072}}};
}

SettingsView::SettingsView(Rml::ElementDocument& document, const Settings& settings)
    : document_(document), settings_(settings) {
    refresh();
    document_.AddEventListener("click", this);
    document_.AddEventListener("change", this);
}
SettingsView::~SettingsView() {
    document_.RemoveEventListener("click", this);
    document_.RemoveEventListener("change", this);
}
Rml::Element& SettingsView::element(const char* id) const {
    auto* result = document_.GetElementById(id);
    if (!result) throw std::runtime_error(std::string("Missing settings element: ") + id);
    return *result;
}
void SettingsView::setSettings(const Settings& settings) {
    if (settings_.graphics.windowMode == settings.graphics.windowMode && settings_.graphics.resolution == settings.graphics.resolution &&
        settings_.graphics.openGLVersion == settings.graphics.openGLVersion &&
        settings_.graphics.distantScenery == settings.graphics.distantScenery && settings_.graphics.shadowCasters == settings.graphics.shadowCasters &&
        settings_.graphics.sunShadowResolution == settings.graphics.sunShadowResolution &&
        settings_.graphics.skipHighestDetail == settings.graphics.skipHighestDetail &&
        settings_.graphics.ambientOcclusion == settings.graphics.ambientOcclusion &&
        settings_.graphics.vehicleLighting == settings.graphics.vehicleLighting &&
        settings_.graphics.remoteHeadlightRange == settings.graphics.remoteHeadlightRange &&
        settings_.graphics.sceneryAtlas == settings.graphics.sceneryAtlas &&
        settings_.graphics.predictiveScenery == settings.graphics.predictiveScenery &&
        settings_.graphics.gpuQueueLimit == settings.graphics.gpuQueueLimit &&
        settings_.graphics.cosmeticDetail == settings.graphics.cosmeticDetail &&
        settings_.audio.volume == settings.audio.volume && settings_.audio.voice == settings.audio.voice) return;
    settings_ = settings;
    refresh();
}
std::optional<Settings> SettingsView::takeRequest() { return std::exchange(requested_, {}); }
void SettingsView::stopMicrophoneTest() {
    if (testingMicrophone_) { testingMicrophone_ = false; refresh(); }
}
void SettingsView::refresh() {
    syncing_ = true;
    const auto text = [&](const char* id, const std::string& value) {
        auto& target = element(id);
        const auto encoded = Rml::StringUtilities::EncodeRml(value);
        if (target.GetInnerRML() != encoded) target.SetInnerRML(encoded);
    };
    const auto slider = [&](const char* id, int value) {
        auto& input = dynamic_cast<Rml::ElementFormControlInput&>(element(id));
        if (std::stof(input.GetValue()) != value) input.SetValue(std::to_string(value));
    };
    element("settings-graphics-tab").SetClass("selected", !audioTab_);
    element("settings-audio-tab").SetClass("selected", audioTab_);
    element("graphics-content").SetProperty("display", audioTab_ ? "none" : "block");
    element("audio-content").SetProperty("display", audioTab_ ? "block" : "none");
    slider("audio-volume", static_cast<int>(std::lround(settings_.audio.volume * 100)));
    text("audio-volume-value", std::to_string(static_cast<int>(std::lround(settings_.audio.volume * 100))) + "%");
    const auto& voice = settings_.audio.voice;
    element("voice-ptt").SetClass("selected", voice.mode == VoiceMode::PushToTalk);
    element("voice-activation").SetClass("selected", voice.mode == VoiceMode::Activation);
    element("voice-off").SetClass("selected", voice.mode == VoiceMode::Disabled);
    slider("voice-volume", static_cast<int>(std::lround(voice.volume * 100)));
    text("voice-volume-value", std::to_string(static_cast<int>(std::lround(voice.volume * 100))) + "%");
    slider("voice-gain", static_cast<int>(std::lround(voice.microphoneGain * 100)));
    text("voice-gain-value", std::to_string(static_cast<int>(std::lround(voice.microphoneGain * 100))) + "%");
    slider("voice-threshold", static_cast<int>(std::lround(voice.thresholdDb)));
    text("voice-threshold-value", std::to_string(static_cast<int>(std::lround(voice.thresholdDb))) + " dB / Quieter speech < > Louder speech");
    slider("voice-release", voice.releaseMs);
    text("voice-release-value", std::to_string(voice.releaseMs) + " ms / Keep speech active through short pauses");
    text("voice-test", testingMicrophone_ ? "STOP TEST" : "TEST MICROPHONE");
    const auto mode = settings_.graphics.windowMode;
    element("graphics-windowed").SetClass("selected", mode == WindowMode::Windowed);
    element("graphics-maximized").SetClass("selected", mode == WindowMode::Maximized);
    element("graphics-fullscreen").SetClass("selected", mode == WindowMode::Fullscreen);
    for (int i = 0; i <= maxGpuQueueLimit; ++i)
        element(queueButtons[i]).SetClass("selected", i == settings_.graphics.gpuQueueLimit);
    slider("graphics-resolution", settings_.graphics.resolution);
    const auto size = settings_.graphics.renderSize();
    text("graphics-resolution-value", std::to_string(size.x) + " x " + std::to_string(size.y));
    slider("graphics-distant", settings_.graphics.distantScenery);
    text("graphics-distant-value", settings_.graphics.distantScenery == distantSceneryDisabledIndex ? "Disabled" :
        std::to_string(static_cast<int>(distantSceneryDistances.at(settings_.graphics.distantScenery))) + " m");
    constexpr std::array<const char*, 5> shadows{"None", "Buildings", "+Trees", "+NPCs", "+Objects"};
    constexpr std::array<const char*, 5> descriptions{"No dynamic shadows.", "Buildings only.",
        "Buildings and vegetation.", "Buildings, vegetation, zombies and dogs.",
        "Buildings, vegetation, zombies and dogs, cars and props."};
    const auto shadow = static_cast<int>(settings_.graphics.shadowCasters);
    slider("graphics-shadows", shadow);
    text("graphics-shadows-value", shadows.at(shadow));
    text("graphics-shadow-groups", descriptions.at(shadow));
    const auto pixels = settings_.graphics.sunShadowResolution;
    bool preset = false;
    for (const auto& button : sunShadowButtons) {
        element(button.id).SetClass("selected", button.pixels == pixels);
        preset |= button.pixels == pixels;
    }
    text("graphics-sun-label", preset ? "Sun shadow resolution" : "Sun shadows (" + std::to_string(pixels) + " px)");
    const auto checkbox = [&](const char* id, bool checked) {
        auto& control = element(id);
        if (checked == control.HasAttribute("checked")) return;
        if (checked) control.SetAttribute("checked", "checked");
        else control.RemoveAttribute("checked");
    };
    checkbox("graphics-lod", settings_.graphics.skipHighestDetail);
    checkbox("graphics-vehicle-lighting", settings_.graphics.vehicleLighting);
    const int range = settings_.graphics.remoteHeadlightRange;
    slider("graphics-remote-headlights", remoteHeadlightRangeIndex(range));
    text("graphics-remote-headlights-value", range ? std::to_string(range) + " m" : "Off");
    checkbox("graphics-atlas", settings_.graphics.sceneryAtlas);
    checkbox("graphics-predictive", settings_.graphics.predictiveScenery);
    constexpr std::array<const char*, 4> finishes{"Off", "Low", "Cached", "Full"};
    constexpr std::array<const char*, 4> finishHelp{
        "Base surfaces, car colours and canopy shade. Damage and working lights stay visible.",
        "Simple surfaces and sunlit treetops. No blade detail, foundation stains or moving reflections.",
        "Grouped leaves, detailed grass, verges and car reflections. Reuse wall and ground shading in daylight.",
        "Dappled treetops, all surface details and car reflections. Shade walls and ground every frame."};
    const auto detail = static_cast<int>(settings_.graphics.cosmeticDetail);
    slider("graphics-cosmetic", detail);
    text("graphics-cosmetic-value", finishes.at(detail));
    text("graphics-cosmetic-help", finishHelp.at(detail));
    constexpr std::array<const char*, 4> aoLevels{"Baked Only", "Baked + Cars", "Balanced", "Full"};
    constexpr std::array<const char*, 4> aoHelp{
        "Keep built-in surface shading and contact shadows. No live ambient occlusion.",
        "Shade nearby cars and the surfaces around them. Skip foliage.",
        "Add soft contact shadows across the scene at lower resolution. Skip foliage.",
        "Keep finer contact shadows on nearby surfaces. Skip foliage."};
    const auto ao = static_cast<int>(settings_.graphics.ambientOcclusion);
    slider("graphics-ao", ao);
    text("graphics-ao-value", aoLevels.at(ao));
    text("graphics-ao-help", aoHelp.at(ao));
    text("graphics-distant-help", settings_.graphics.distantScenery == distantSceneryDisabledIndex ?
        "Choose a distance to enable scenery caching." : settings_.graphics.sceneryAtlas ?
        "Distant groups update separately. Turn prediction only applies to the single image." :
        settings_.graphics.predictiveScenery ?
        "Look ahead during turns. Nearby scenery stays at full frame rate." :
        "Reuse one image of distant scenery. Nearby scenery stays at full frame rate.");
    syncing_ = false;
}
void SettingsView::setVoiceStatus(const VoiceStatus& status) {
    auto& message = element("voice-status");
    const auto text = Rml::StringUtilities::EncodeRml(status.microphone);
    if (message.GetInnerRML() != text) message.SetInnerRML(text);
    const float level = std::clamp((status.levelDb + 60) / 60, 0.f, 1.f);
    element("voice-level-fill").SetProperty("width", std::to_string(level * 100) + "%");
    element("voice-level-threshold").SetProperty("left", std::to_string((settings_.audio.voice.thresholdDb + 60) / 60 * 100) + "%");
}
void SettingsView::ProcessEvent(Rml::Event& event) {
    if (syncing_) return;
    auto* target = event.GetTargetElement();
    if (!target) return;
    const auto& id = target->GetId();
    if (event.GetType() == "click") {
        if (id == "settings-graphics-tab" || id == "settings-audio-tab") {
            audioTab_ = id == "settings-audio-tab";
            if (!audioTab_) testingMicrophone_ = false;
            refresh();
            return;
        }
        if (id == "voice-test") { testingMicrophone_ = !testingMicrophone_; refresh(); return; }
        const auto queue = std::find(queueButtons.begin(), queueButtons.end(), id);
        const auto sun = std::find_if(sunShadowButtons.begin(), sunShadowButtons.end(),
            [&](const SunShadowButton& button) { return button.id == id; });
        if (queue != queueButtons.end()) settings_.graphics.gpuQueueLimit = static_cast<int>(queue - queueButtons.begin());
        else if (sun != sunShadowButtons.end()) settings_.graphics.sunShadowResolution = sun->pixels;
        else if (id == "graphics-windowed") settings_.graphics.windowMode = WindowMode::Windowed;
        else if (id == "graphics-maximized") settings_.graphics.windowMode = WindowMode::Maximized;
        else if (id == "graphics-fullscreen") settings_.graphics.windowMode = WindowMode::Fullscreen;
        else if (id == "graphics-reset") {
            GraphicsSettings defaults;
            defaults.openGLVersion = settings_.graphics.openGLVersion; // Startup preferences are outside this menu.
            settings_.graphics = defaults;
        }
        else if (id == "audio-reset") { settings_.audio = AudioSettings{}; testingMicrophone_ = false; }
        else if (id == "voice-ptt") settings_.audio.voice.mode = VoiceMode::PushToTalk;
        else if (id == "voice-activation") settings_.audio.voice.mode = VoiceMode::Activation;
        else if (id == "voice-off") settings_.audio.voice.mode = VoiceMode::Disabled;
        else return;
    } else if (event.GetType() == "change") {
        if (id == "graphics-lod") settings_.graphics.skipHighestDetail = target->HasAttribute("checked");
        else if (id == "graphics-atlas") settings_.graphics.sceneryAtlas = target->HasAttribute("checked");
        else if (id == "graphics-predictive") settings_.graphics.predictiveScenery = target->HasAttribute("checked");
        else if (id == "graphics-vehicle-lighting") settings_.graphics.vehicleLighting = target->HasAttribute("checked");
        else {
            const auto* input = dynamic_cast<Rml::ElementFormControlInput*>(target);
            if (!input) return;
            const int value = static_cast<int>(std::lround(std::stof(input->GetValue())));
            if (id == "audio-volume") settings_.audio.volume = std::clamp(value, 0, 100) / 100.f;
            else if (id == "voice-volume") settings_.audio.voice.volume = std::clamp(value, 0, 100) / 100.f;
            else if (id == "voice-gain") settings_.audio.voice.microphoneGain = std::clamp(value, 0, 400) / 100.f;
            else if (id == "voice-threshold") settings_.audio.voice.thresholdDb = static_cast<float>(std::clamp(value, -60, -10));
            else if (id == "voice-release") settings_.audio.voice.releaseMs = std::clamp(value, 100, 1000);
            else if (id == "graphics-resolution") settings_.graphics.resolution = std::clamp(value, 0, 2);
            else if (id == "graphics-distant") settings_.graphics.distantScenery = std::clamp(value, 0, distantSceneryDisabledIndex);
            else if (id == "graphics-shadows") settings_.graphics.shadowCasters = static_cast<ShadowCasters>(std::clamp(value, 0, 4));
            else if (id == "graphics-cosmetic") settings_.graphics.cosmeticDetail = static_cast<CosmeticDetail>(std::clamp(value, 0, 3));
            else if (id == "graphics-ao") settings_.graphics.ambientOcclusion = static_cast<AmbientOcclusionQuality>(std::clamp(value, 0, 3));
            else if (id == "graphics-remote-headlights")
                settings_.graphics.remoteHeadlightRange = remoteHeadlightRanges.at(std::clamp(value, 0, 4));
            else return;
        }
    } else return;
    requested_ = settings_;
    refresh();
}
}
