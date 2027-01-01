#pragma once

#include "inventory/inventory_action.hpp"
#include "command_wheel.hpp"
#include "mission_menu.hpp"
#include "settings.hpp"
#include "sleep_plan.hpp"
#include "player_health.hpp"
#include "../map_view.hpp"
#include "../map_layers.hpp"
#include "map_mark.hpp"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <glm/vec3.hpp>

namespace viewer {
class PlayerInventory;
struct MinimapSource;
struct Model;
struct HudRecording;
class GroundItems;
class Weapons;
class CollisionWorld;
class FPSController;
std::string movementStatus(const FPSController& player);

// Presentation snapshot only; callers retain simulation/network ownership.
struct HudState {
    HudScreen screen = HudScreen::Gameplay;
    double seconds = 0; // Monotonic simulation/session time; continues in menus.
    double gameSeconds = 0; // Session time for sleep deadlines and wake notices.
    double calendarOffsetSeconds = 0; // Campaign time minus session time, possibly negative after reset.
    DayNightCycle dayNight;
    std::uint32_t localPlayer = 0;
    SleepPlanState sleepPlan;
    glm::vec3 feet{0}, forward{0,0,-1}; // Ground inventory query/drop frame.
    glm::vec3 position{0}; // Runtime metres: X east, Y up, Z south.
    float yawDegrees = -90; // Camera yaw; -90 is north, 0 is east.
    std::optional<float> vehicleMapHeading; // Chassis yaw while driving or orbiting. The compass follows the camera.
    std::optional<bool> carRadio; // Shared cabin switch, independent of local mute.
    float speedMetersPerSecond = 0; // Horizontal travel speed; displayed in km/h.
    std::string movement = "FREE FLY", mode = "ITEM";
    std::string equipment = "CONNECTING", prompt;
    std::string replayNotice;
    std::string birdWarning; // Private directional alert, independent of interaction prompts.
    std::optional<int> loaded, reserve;
    std::optional<float> health; // Unknown while connecting.
    std::optional<float> stamina, strain; // Normalized stamina; unbounded strain index.
    std::optional<float> weariness; // Normalized long-term fatigue; separate from strain.
    std::optional<PlayerHealth> medical; // Owned presentation copy; absent if records are unavailable.
    double lastDamageSeconds = -1; // Successful direct hit, in the same clock as seconds.
    int slot = -1; // Equipment ID from weapons.hpp; -1 means unconfirmed.
    bool mouseCaptured = true;
    std::optional<glm::vec2> freehandPointer; // Window fractions at the fingertip.
    bool objectHandling = false, handInventoryActive = false;
    double handAccessRemaining = 0;
    std::uint32_t handStoreRejections = 0; // Monotonic event count, retained across snapshots.
    int selectionSlot = -1; // Hotbar preview 0..9; -1 hides the selector.
    double weaponSwitchRemaining = 0, weaponSwitchDuration = 0; // Seconds; zero hides progress.
    double reloadRemaining = 0, reloadDuration = 0; // Includes ammunition storage access.
    bool commandWheelOpen = false;
    glm::vec2 commandWheelOffset{0}; // Design dp, positive Y down.
    std::vector<HudSignal> signals;
    std::vector<MapPlayer> mapPlayers; // Existing client snapshots only; no map replication.
    std::vector<MapMark> mapMarks;
    std::vector<MapObjective> mapObjectives;
    std::vector<glm::dvec2> mapRoute;
    std::string missionObjective, missionHint;
    MissionMenuMode missionMode = MissionMenuMode::Standard;
    bool canSaveAndExit = false;
    std::string missionName, missionNotice, missionDebriefing;
    bool reportsEnabled = false;
    std::vector<glm::dvec2> raceCheckpoints; // Gate centers in runtime X/Z metres.
    bool showLocalMapPlayer = true;
    bool voiceChat = false;
    VoiceStatus voice;
    std::vector<std::string> voiceSpeakers;
};

// Owns a HUD context and shares the application's RmlUi runtime with the menu.
// One HUD at a time, on the GL thread.
// Construct/destroy with a current context. Draws into the currently bound FBO
// in framebuffer pixels, preserving GL state.
class Hud {
public:
    Hud(const std::filesystem::path& directory, PlayerInventory& inventory,
        const std::filesystem::path& weaponModels = {}); // Borrows inventory until destruction.
    ~Hud();
    Hud(const Hud&) = delete;
    Hud& operator=(const Hud&) = delete;
    void setGameplayCaching(bool enabled);
    // Presentation size is the destination framebuffer size; omit it when the
    // scene fills that framebuffer. Input uses the same fitted image as present().
    void draw(const HudState& state, int width, int height, int presentationWidth = 0, int presentationHeight = 0,
              HudRecording* recording = nullptr);
    void replay(const HudRecording& state);
    // Queue HUD input on the GL thread. Window fractions also work with
    // HiDPI displays, letterboxing and a different render resolution.
    void pointerMove(float normalizedX, float normalizedY);
    void pointerButton(int button, bool pressed); // 0: left, 1: right.
    void mouseWheel(float notches);
    void shortcutKey(int slot); // Assign the selected item/skill on Inventory or Skills.
    void cancelInventoryDrag();
    void resetMissionInteraction(); // Discard local previews/actions when returning to briefing.
    void cancelPointerInteraction(); // Screen switch/focus loss, including map gestures.
    // Consume a clicked page tab after draw(); apply it to the caller's screen
    // state so input routing and the next rendered page stay in agreement.
    std::optional<HudScreen> takeScreenRequest();
    std::optional<MissionMenuAction> takeMissionMenuAction();
    bool cancelMissionConfirmation();
    void missionMenuKey(MissionMenuKey key);
    std::optional<std::uint64_t> takeMapMarkRemoval();
    void setSettings(const Settings& settings);
    std::optional<Settings> takeSettingsRequest();
    bool testingMicrophone() const;
    std::vector<VoiceAction> takeVoiceActions();
    std::vector<InventoryDragAction> takeInventoryActions();
    std::optional<SleepAction> takeSleepAction();
    bool inventoryDragging() const; // Includes completed actions awaiting delivery.
    void setGroundItems(GroundItems& ground, Weapons& weapons, const CollisionWorld& collision);
    void refreshInventoryLayout(); // Call after applying an idle authoritative placement snapshot.
    // Borrow the terrain's uploaded OpenGL texture; its renderer must outlive
    // this HUD. The mapping is copied; no extra image decode/upload is needed.
    void setMinimap(const MinimapSource& source, unsigned int texture, MapLayers layers = {});
    // Call after setMinimap, even without roads. This uploads road surfaces
    // and retains one CPU snapshot of both layers for portable replay.
    void setMinimapRoads(const Model& model);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace viewer
