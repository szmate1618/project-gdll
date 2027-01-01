#include "session.hpp"
#include "spray_prediction.hpp"
#include "campaign_config.hpp"
#include "window_layer.hpp"
#include "building_appearance.hpp"
#include "connection.hpp"
#include "combat_camera_feedback.hpp"
#include <utility>
#include "session_setup.hpp"
#include "inventory_state.hpp"
#include "network.hpp"
#include "character_appearances.hpp"
#include "character_skin.hpp"
#include "character_profile.hpp"
#include "character_library.hpp"
#include "arena_record.hpp"
#include "arena.hpp"
#include "sleep_watch.hpp"
#include "resources.hpp"
#include "prediction.hpp"
#include "player_fall_pose.hpp"
#include "punch_prediction.hpp"
#include "snapshots.hpp"
#include "firearm_hits.hpp"
#include "pellet_impacts.hpp"
#include "signals.hpp"
#include "boid/replica.hpp"
#include "camera.hpp"
#include "interaction_camera.hpp"
#include "weapon_motion.hpp"
#include "weapon_accuracy.hpp"
#include "weapon_aim.hpp"
#include "action_selection.hpp"
#include "player_eyesight.hpp"

#include "vehicle_player.hpp"
#include "context_action.hpp"
#include "water_interaction.hpp"
#include "race_progress.hpp"
#include "inventory/inventory_config.hpp"
#ifdef MP_GRAPHICS
#include "players.hpp"
#include "upload_memory.hpp"
#include "voice.hpp"
#include "flashlights.hpp"
#include "night_lighting.hpp"
#include "renderer.hpp"
#include "camera_occlusion.hpp"
#include "terrain_horizon.hpp"
#include "scenery_occlusion.hpp"
#include "gpu_timer.hpp"
#include "boid/bird_renderer.hpp"
#include "reticle_overlay.hpp"
#include "replay/recorder.hpp"
#include "gui/hud.hpp"
#include "minimap.hpp"
#include "weapon_overlay.hpp"
#include "player_body_renderer.hpp"
#include "audio_playback.hpp"
#include "settings_file.hpp"
#include "weapon_feedback.hpp"
#include "sound_cues.hpp"
#include "window.hpp"
#include "briefing_view.hpp"
#include "report_view.hpp"
#include "diagnostics/client.hpp"
#include "mouse_input.hpp"
#include <GLFW/glfw3.h>
#else
struct GLFWwindow;
#endif
#include <chrono>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <map>
#include <thread>
#include <future>
#include <iomanip>
#include <sstream>

namespace {
struct Input {
    viewer::Camera camera;
    viewer::WeaponMotion weaponMotion;
    viewer::CombatCameraFeedback combatCamera;
    viewer::SwordMelee sword; // Local timing prediction for every directional melee slot.
    viewer::ShotInaccuracy shotInaccuracy;
    viewer::ActionSelection actionSelection;
    viewer::ActionShortcuts actions;
    bool suppressLeftUntilRelease = false, suppressRightUntilRelease = false, weaponSwitching = false, weaponReloading = false;
    std::size_t equippedSlot = 0; // Authoritative slot, independent of requested slot.

    viewer::VehiclePlayer driver;
    bool contextAction = false, toggleDrivingCamera = false, punchWindow = false, toggleRadio = false;
    bool hornPressed = false;
    bool capture = true, firstMouse = true, prone = false, reload = false;
    bool equipmentCursor = false, equipmentGripHeld = false;
    bool craftingReturnCapture = true, craftingReturnEquipmentCursor = false;
    bool craftingHandling = false; // Also retained until a grip outlives the frame.
    bool craftingExitPending = false;
    std::uint64_t craftingExitSequence = 0; // Preserve queued retrievals until this command is acknowledged.
    glm::ivec2 renderSize{1280,720};
    glm::vec2 cursorFraction{.5f};
    bool leftPressed = false, rightPressed = false, leftHeld = false;
    bool rightHeld = false, wheelOpen = false, signalMouseSuppressed = false;
    bool throwHeld = false, throwPressed = false, suppressThrowUntilRelease = false;
    bool holdingProp = false, handInventoryActive = false;
    bool arenaMode = false;
    bool cancelInteraction = false; // Preserve cancellation even between outgoing commands.
    std::array<bool, 2> altHeld{};
    bool seatDoorHeld = false;
    glm::vec2 wheelOffset{0}; // Design dp; same scale as the shared HUD.
    multiplayer::SignalKind pendingSignal = multiplayer::SignalKind::None;
    void cancelSignal() { wheelOpen = false; pendingSignal = multiplayer::SignalKind::None; }
    bool canScope = false;
    bool canThrowGrenade = false;
    bool seatedFirearm = false;
    bool flashlight = true;
    bool leave = false;
    bool talkHeld = false;
    bool mouseTalkHeld = false;
    std::uint64_t removeMapMark = 0;
    std::vector<viewer::InventoryDragAction> inventoryActions;
    std::optional<viewer::SleepAction> sleepAction;
    bool inSleepSession = false; // Sleeping or standing automatic watch; both suspend direct control.
    std::uint64_t sleepRevision = 0;
#ifdef MP_GRAPHICS
    // Keep the requested cursor mode separate from temporary window state.
    bool focused = true, minimized = false;
    bool active() const { return focused && !minimized; }
    bool distantSceneCache = false;
    viewer::HudScreen hudScreen = viewer::HudScreen::Gameplay;
    viewer::replay::Recorder* replay = nullptr;
    viewer::Hud* hud = nullptr; // Borrowed from Graphics on the GL thread.
    multiplayer::BriefingView* briefingView = nullptr;
    multiplayer::ReportView* reports = nullptr;
    bool reporting() const { return reports && reports->visible(); }
    bool aiming() const {
        return equippedSlot < 3 && !canScope && rightHeld && !suppressRightUntilRelease &&
            active() && capture && !inSleepSession && !briefing && !reporting() && !driver.occupied() &&
            hudScreen == viewer::HudScreen::Gameplay && !handling() && !wheelOpen && !signalMouseSuppressed &&
            !actionSelection.open() && selectionReady() && !weaponSwitching && !weaponReloading;
    }
    bool briefing = true, deathNotice = false, wonBeforeDeath = false;
    bool choosingVictory = false, dismissedVictory = false;
#endif
    double lastX = 0, lastY = 0;
    glm::vec2 drag{0};
    float gripScroll = 0;
    std::uint8_t slot = 0;
    viewer::ItemId equippedItem = 0, requestedItem = 0;
    bool slotRequestQueued = false;
    std::optional<std::uint64_t> slotRequest;
    std::optional<std::pair<std::uint64_t, std::uint8_t>> groundSlotRequest;
    void acknowledgeGroundSlot(const multiplayer::PlayerState& player) {
        if (!groundSlotRequest || player.resolved < groundSlotRequest->first || player.inventoryDragging) return;
        if (slot == groundSlotRequest->second) slot = player.slot;
        groundSlotRequest.reset();
    }
    bool selectionReady() const {
        return !slotRequestQueued && !slotRequest && slot == equippedSlot;
    }
    void reconcileSelection(const multiplayer::PlayerState& player) {
        equippedSlot = player.slot;
        equippedItem = player.equippedItem;
        acknowledgeGroundSlot(player);
        // An external equipment change can satisfy a preview before the
        // next input tick. It need not send a redundant request.
        if (slotRequestQueued && slot == equippedSlot && requestedItem == equippedItem)
            slotRequestQueued = false;
        if (slotRequest && player.resolved >= *slotRequest) slotRequest.reset();
        // Acknowledgements also arrive during inventory drags and after a
        // rejected or interrupted draw. Neither requires a full layout.
        if (!slotRequestQueued && !slotRequest && !groundSlotRequest && player.weaponSwitchRemaining <= 0)
            slot = player.slot;
    }
    bool temporaryHandling() const {
        return !arenaMode && (capture || equipmentCursor) && !driver.occupied() && equippedSlot != viewer::handlingSlot &&
            (craftingHandling || altHeld[0] || altHeld[1]);
    }
    bool handling() const { return equippedSlot == viewer::handlingSlot || temporaryHandling(); }
    bool crafting() const {
#ifdef MP_GRAPHICS
        return hudScreen == viewer::HudScreen::Crafting && !driver.occupied();
#else
        return false;
#endif
    }
    bool handPointer() const {
#ifdef MP_GRAPHICS
        return active() && (capture || equipmentCursor) && hudScreen == viewer::HudScreen::Gameplay && handling() &&
            !driver.occupied() && !wheelOpen && !briefing && !inSleepSession;
#else
        return false;
#endif
    }
    bool freehandCursor() const { return capture && handPointer(); }
    bool showHandIcon() const { return handPointer() && !holdingProp; }
};
#ifdef MP_GRAPHICS
void syncCursor(GLFWwindow* window, Input& in, bool center = false) {
    if (viewer::syncGameplayCursor(window, in.active() && !in.briefing && in.capture && viewer::hudShowsGameplay(in.hudScreen),
                                   in.handPointer(), in.firstMouse, center)) {
        in.cursorFraction = {.5f, .5f};
        if (in.hud) in.hud->pointerMove(.5f, .5f);
    }
}
Input& input(GLFWwindow* window) { return *static_cast<Input*>(glfwGetWindowUserPointer(window)); }
void showHudScreen(GLFWwindow* window, Input& in, viewer::HudScreen screen) {
    if (in.hudScreen == screen) return;
    const bool preserveGrip = viewer::hudShowsGameplay(in.hudScreen) && viewer::hudShowsGameplay(screen);
    if (screen == viewer::HudScreen::Crafting) {
        in.craftingExitPending = false; in.craftingExitSequence = 0;
        in.craftingReturnCapture = in.capture;
        in.craftingReturnEquipmentCursor = in.equipmentCursor;
        in.equipmentGripHeld |= in.handling() && in.leftHeld;
        in.capture = false; in.equipmentCursor = true; in.craftingHandling = true;
        while (in.camera.viewMode() != viewer::Camera::ViewMode::original) in.camera.cycleViewMode();
    } else if (in.hudScreen == viewer::HudScreen::Crafting) {
        in.craftingExitPending = screen == viewer::HudScreen::Gameplay;
        in.craftingExitSequence = 0;
        in.capture = in.craftingReturnCapture;
        // A drawer press can still be awaiting its authoritative retrieval.
        const bool holding = in.holdingProp || in.handInventoryActive || in.equipmentGripHeld || in.leftHeld || in.craftingExitPending;
        in.equipmentCursor = in.craftingReturnEquipmentCursor || (!in.capture && preserveGrip && holding);
        in.craftingHandling = preserveGrip && holding;
    }
    in.cancelInteraction |= !preserveGrip;
    in.altHeld.fill(false);
    in.hudScreen = screen;
    if (!preserveGrip || !in.handling()) {
        in.suppressLeftUntilRelease |= in.leftHeld;
        in.suppressRightUntilRelease |= in.rightHeld;
    }
    in.suppressThrowUntilRelease |= in.throwHeld; in.throwPressed = false;
    in.firstMouse = true; in.drag = {};
    in.cancelSignal();
    in.actionSelection.close();
    in.leftPressed = in.rightPressed = in.prone = in.reload = false;
    in.contextAction = in.toggleDrivingCamera = in.punchWindow = in.toggleRadio = in.hornPressed = false;
    if (!preserveGrip) {
        in.craftingExitPending = false; in.craftingExitSequence = 0;
        in.craftingHandling = screen == viewer::HudScreen::Crafting;
        in.equipmentGripHeld = false;
        if (screen != viewer::HudScreen::Crafting) in.equipmentCursor = false;
        if (in.hud) in.hud->cancelPointerInteraction();
    }
    syncCursor(window, in);
}
void key(GLFWwindow* window, int code, int, int action, int modifiers) {
    auto& in = input(window);
    if (in.reporting()) { in.reports->key(code, action, modifiers); return; }
    if (code == GLFW_KEY_V && !(in.briefing && in.briefingView && in.briefingView->editing())) {
        if (action == GLFW_RELEASE) in.talkHeld = false;
        else if (action == GLFW_PRESS) in.talkHeld = glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
        return;
    }
    if (in.briefing) { if (in.briefingView) in.briefingView->key(code,action,modifiers); return; }
    if (in.replay && in.replay->key(code,action,modifiers)) return;
    if (code == GLFW_KEY_F && action == GLFW_RELEASE) {
        in.throwHeld = false; in.suppressThrowUntilRelease = false;
    }
    if (in.inSleepSession && in.hudScreen != viewer::HudScreen::MissionMenu &&
        code != GLFW_KEY_TAB && code != GLFW_KEY_ESCAPE) return;
    if (code == GLFW_KEY_LEFT_ALT || code == GLFW_KEY_RIGHT_ALT) {
        const bool wasTemporaryHandling = in.temporaryHandling();
        in.altHeld[code == GLFW_KEY_RIGHT_ALT ? 1 : 0] = action != GLFW_RELEASE &&
            viewer::hudShowsGameplay(in.hudScreen) && (in.capture || in.equipmentCursor);
        if (wasTemporaryHandling != in.temporaryHandling()) {
            syncCursor(window, in);
            in.cancelInteraction = true;
            in.suppressLeftUntilRelease |= in.leftHeld;
            in.suppressRightUntilRelease |= in.rightHeld;
            in.suppressThrowUntilRelease |= in.throwHeld; in.throwPressed = false;
            in.leftPressed = in.rightPressed = in.reload = false;
            in.drag = {}; in.actionSelection.close();
            if (in.temporaryHandling()) while (in.camera.viewMode() != viewer::Camera::ViewMode::original)
                in.camera.cycleViewMode();
        }
        if (!in.altHeld[0] && !in.altHeld[1]) in.seatDoorHeld = false;
        return;
    }
    if (code == GLFW_KEY_CAPS_LOCK && in.driver.occupied()) {
        if (action == GLFW_PRESS && in.hudScreen == viewer::HudScreen::Gameplay) in.toggleDrivingCamera = true;
        return;
    }
    if (action != GLFW_PRESS) return;
    if (in.hudScreen == viewer::HudScreen::MissionMenu) {
        if (in.hud) {
            if (code == GLFW_KEY_UP) in.hud->missionMenuKey(viewer::MissionMenuKey::Previous);
            if (code == GLFW_KEY_DOWN) in.hud->missionMenuKey(viewer::MissionMenuKey::Next);
            if (code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER) in.hud->missionMenuKey(viewer::MissionMenuKey::Activate);
        }
        if (code == GLFW_KEY_ESCAPE && (!in.hud || !in.hud->cancelMissionConfirmation())) {
            in.deathNotice=false;
            if (in.choosingVictory) in.dismissedVictory=true;
            showHudScreen(window, in, viewer::HudScreen::Gameplay);
        }
        return;
    }
    if ((code >= GLFW_KEY_F1 && code <= GLFW_KEY_F5) || code == GLFW_KEY_F12 ||
        (code == GLFW_KEY_ESCAPE && in.hudScreen != viewer::HudScreen::Gameplay)) {
        constexpr std::array<viewer::HudScreen, 5> screens{viewer::HudScreen::Inventory, viewer::HudScreen::Skills,
            viewer::HudScreen::Health, viewer::HudScreen::Map, viewer::HudScreen::Crafting};
        const auto requested = code == GLFW_KEY_ESCAPE ? viewer::HudScreen::Gameplay :
            code == GLFW_KEY_F12 ? viewer::HudScreen::Settings : screens[code - GLFW_KEY_F1];
        showHudScreen(window, in, in.hudScreen == requested ? viewer::HudScreen::Gameplay : requested);
        return;
    }
    if (!viewer::hudShowsGameplay(in.hudScreen)) {
        if (in.hud && (in.hudScreen == viewer::HudScreen::Inventory || in.hudScreen == viewer::HudScreen::Skills) &&
            code >= GLFW_KEY_0 && code <= GLFW_KEY_9) in.hud->shortcutKey(code - GLFW_KEY_0);
        return;
    }
    if (code == GLFW_KEY_F && action == GLFW_PRESS && (in.capture || in.equipmentCursor) &&
        !in.driver.occupied() && !in.wheelOpen && !in.actionSelection.open() &&
        !in.weaponSwitching && !in.weaponReloading && in.selectionReady()) {
        if (in.handling()) { in.throwHeld = true; in.throwPressed = true; }
        else in.inventoryActions.push_back({viewer::InventoryDragActionKind::DiscardEquipped, 0, ""});
        return;
    }
    if ((code == GLFW_KEY_G || code == GLFW_KEY_H) && (in.capture || in.equipmentCursor) &&
        !in.driver.occupied() && !in.wheelOpen && !in.actionSelection.open() &&
        !in.weaponSwitching && !in.weaponReloading && in.selectionReady()) {
        in.inventoryActions.push_back({code == GLFW_KEY_G ? viewer::InventoryDragActionKind::PickUpBackpack :
            viewer::InventoryDragActionKind::EquipGround, 0, ""});
        return;
    }
    if (code == GLFW_KEY_TAB) {
        in.contextAction = in.toggleRadio = in.hornPressed = false;
        in.equipmentCursor = in.capture; in.capture = !in.capture;
        if (in.equipmentCursor) in.equipmentGripHeld = in.handling() && in.leftHeld;
        if (!in.handling()) {
            in.cancelInteraction = true;
            in.suppressLeftUntilRelease |= in.leftHeld;
            in.suppressRightUntilRelease |= in.rightHeld;
        }
        in.leftPressed = in.rightPressed = in.reload = false;
        in.firstMouse = true; in.actionSelection.close();
        syncCursor(window, in, in.equipmentCursor && in.hudScreen == viewer::HudScreen::Gameplay);
        return;
    }
    if (code == GLFW_KEY_F7) {
        in.distantSceneCache = !in.distantSceneCache;
        std::cout << "Distant scenery cache: " << (in.distantSceneCache ? "on" : "off") << '\n';
        return;
    }
    if (code == GLFW_KEY_ESCAPE && in.wheelOpen) { in.cancelSignal(); return; }
    if (in.wheelOpen) return;
    if (code == GLFW_KEY_ESCAPE && in.actionSelection.open()) { in.actionSelection.close(); return; }
    if (code == GLFW_KEY_ESCAPE) { showHudScreen(window, in, viewer::HudScreen::MissionMenu); return; }
    if (code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER) {
        if (in.capture && !in.driver.busy() && !in.actionSelection.open() && !in.arenaMode)
            in.contextAction = true;
        return;
    }
    if (code == GLFW_KEY_J && in.hudScreen == viewer::HudScreen::Gameplay && !in.actionSelection.open()) {
        if (in.capture && in.driver.cabinCar()) in.toggleRadio = !in.toggleRadio;
        return;
    }
    if (code == GLFW_KEY_K && in.capture && in.driver.occupied() && in.driver.seat() == 0 &&
        !in.driver.busy() && !in.actionSelection.open()) in.hornPressed = true;
    if (code == GLFW_KEY_F && in.driver.occupied() && in.capture && !in.driver.thirdPerson() &&
        !in.driver.driving() && !in.driver.busy() && !in.actionSelection.open() && !in.weaponSwitching && !in.weaponReloading)
        in.punchWindow = true;
    if (in.driver.occupied() && code != GLFW_KEY_R &&
        code != GLFW_KEY_GRAVE_ACCENT && !(code >= GLFW_KEY_0 && code <= GLFW_KEY_9)) return;
    if (code == GLFW_KEY_C) in.prone = true;
    if (code == GLFW_KEY_R && !in.temporaryHandling() && !in.weaponSwitching && !in.weaponReloading && !in.actionSelection.open()) {
        in.reload = true;
        in.suppressLeftUntilRelease |= in.leftHeld;
    }
    if (code == GLFW_KEY_L) in.flashlight = !in.flashlight;
    if (code == GLFW_KEY_0 || code == GLFW_KEY_GRAVE_ACCENT || (code >= GLFW_KEY_1 && code <= GLFW_KEY_9)) {
        in.cancelInteraction |= in.handling() || viewer::directionalMeleeSlot(in.equippedSlot) || viewer::unarmedSlot(in.equippedSlot);
        if (in.equippedSlot == viewer::punchSlot) in.suppressRightUntilRelease |= in.rightHeld;
        in.actionSelection.highlight((code == GLFW_KEY_0 || code == GLFW_KEY_GRAVE_ACCENT) ? 0 : code - GLFW_KEY_1 + 1);
        in.suppressLeftUntilRelease |= in.leftHeld;
        in.leftPressed = false;
    }
}
void hudPointer(GLFWwindow* window, viewer::Hud* hud, double x, double y) {
    int width, height; glfwGetWindowSize(window, &width, &height);
    if (width > 0 && height > 0) {
        input(window).cursorFraction = {float(x / width),float(y / height)};
        if (hud) hud->pointerMove(float(x / width), float(y / height));
    }
}
void mouse(GLFWwindow* window, double x, double y) {
    auto& in = input(window);
    if (!in.active()) return;
    if (in.reporting()) {
        int width, height; glfwGetWindowSize(window, &width, &height);
        if (width > 0 && height > 0) in.reports->pointer(float(x/width), float(y/height));
        return;
    }
    if (in.briefing) {
        int width,height; glfwGetWindowSize(window,&width,&height);
        if (in.briefingView && width>0 && height>0) in.briefingView->pointer(float(x/width),float(y/height));
        return;
    }
    if (in.inSleepSession && in.capture && viewer::hudShowsGameplay(in.hudScreen)) { in.firstMouse = true; return; }
    if (in.firstMouse && (in.freehandCursor() || (in.equipmentCursor && in.hudScreen == viewer::HudScreen::Gameplay)))
        viewer::resolveFirstPointerMove(window, x, y);
    if (in.freehandCursor()) hudPointer(window, in.hud, x, y);
    if (!viewer::hudShowsGameplay(in.hudScreen) || !in.capture) {
        hudPointer(window, in.hud, x, y);
        if (in.equipmentCursor && !in.firstMouse)
            in.drag = glm::clamp(in.drag + glm::vec2(float(x - in.lastX), float(in.lastY - y)), glm::vec2(-2000), glm::vec2(2000));
        in.lastX = x; in.lastY = y; in.firstMouse = false; return;
    }
    if (!in.capture || !viewer::hudShowsGameplay(in.hudScreen)) return;
    if (in.firstMouse) { in.firstMouse = false; in.lastX = x; in.lastY = y; return; }
    const float dx = static_cast<float>(x - in.lastX), dy = static_cast<float>(in.lastY - y);
    in.lastX = x; in.lastY = y;
    if (in.wheelOpen) {
        int width, height; glfwGetWindowSize(window, &width, &height);
        const float scale = std::min(float(width) / 1280, float(height) / 720);
        if (scale > 0) in.wheelOffset += glm::vec2(dx, -dy) / scale;
        const float length = glm::length(in.wheelOffset);
        if (length > viewer::commandPageOuterRadius) in.wheelOffset *= viewer::commandPageOuterRadius / length;
        return;
    }
    if (in.seatDoorHeld) {
        in.drag = glm::clamp(in.drag + glm::vec2(dx,dy),glm::vec2(-2000),glm::vec2(2000));
        return;
    }
    const bool meleeDrag = viewer::directionalMeleeSlot(in.equippedSlot) && in.leftHeld && !in.suppressLeftUntilRelease &&
        !in.handling() && !in.driver.occupied() && !in.weaponSwitching && !in.actionSelection.open();
    const bool rotateGrip = in.handling() && in.rightHeld && !in.suppressRightUntilRelease;
    const bool fists = in.equippedSlot == viewer::punchSlot && !in.handling();
    const bool punchDrag = fists && in.rightHeld && !in.suppressRightUntilRelease && !in.driver.occupied() &&
        !in.weaponSwitching && !in.actionSelection.open() && !in.signalMouseSuppressed;
    if (!meleeDrag && !rotateGrip && !punchDrag) {
        if (in.freehandCursor()) in.camera.look(dx * .5f, 0);
        else in.camera.look(dx, dy);
    }
    // A quick drag and release can both precede the next command. Subsequent
    // camera movement must not overwrite those captured pixels.
    if (!fists || punchDrag)
        in.drag = glm::clamp(in.drag + glm::vec2(dx, dy), glm::vec2(-2000), glm::vec2(2000));
}
void button(GLFWwindow* window, int buttonCode, int action, int modifiers) {
    auto& in = input(window);
    if (!in.active()) return;
    if (in.reporting()) {
        if (buttonCode == GLFW_MOUSE_BUTTON_LEFT) in.reports->button(action == GLFW_PRESS);
        return;
    }
    if (in.briefing && buttonCode!=GLFW_MOUSE_BUTTON_4) {
        if (in.briefingView) in.briefingView->button(action==GLFW_PRESS,buttonCode,modifiers);
        return;
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_4) {
        in.mouseTalkHeld = action != GLFW_RELEASE && glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
        return;
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_LEFT) {
        in.leftHeld = action == GLFW_PRESS;
        if (action == GLFW_RELEASE) {
            in.suppressLeftUntilRelease = false;
            in.seatDoorHeld = false;
        } else if (in.capture && in.driver.canReachDoor() && (in.altHeld[0] || in.altHeld[1]) &&
                   in.hudScreen == viewer::HudScreen::Gameplay) {
            in.leftPressed = in.punchWindow = false;
            in.seatDoorHeld = in.suppressLeftUntilRelease = true;
            in.drag = {};
            return;
        }
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_RIGHT) {
        in.rightHeld = action == GLFW_PRESS;
        if (action == GLFW_RELEASE) in.suppressRightUntilRelease = false;
        else if ((!in.capture && !in.equipmentCursor) || in.driver.occupied() || in.wheelOpen || in.signalMouseSuppressed ||
                 !viewer::hudShowsGameplay(in.hudScreen) ||
                 in.weaponSwitching || in.weaponReloading || !in.selectionReady())
            in.suppressRightUntilRelease = true;
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_MIDDLE) {
        if (action == GLFW_PRESS && in.capture && !in.driver.occupied() && in.hudScreen == viewer::HudScreen::Gameplay) {
            in.cancelInteraction = true;
            in.wheelOpen = true; in.wheelOffset = {}; in.drag = {};
            in.actionSelection.close();
            in.leftPressed = in.rightPressed = in.reload = false;
            in.suppressThrowUntilRelease |= in.throwHeld; in.throwPressed = false;
            in.signalMouseSuppressed = true;
        } else if (action == GLFW_RELEASE && in.wheelOpen) {
            if (const auto page = viewer::commandWheelPageSelection(in.wheelOffset)) showHudScreen(window, in, *page);
            else {
                in.pendingSignal = multiplayer::signalWheelSelection(in.wheelOffset);
                in.wheelOpen = false;
            }
        }
        return;
    }
    if (!viewer::hudShowsGameplay(in.hudScreen) || !in.capture || (in.freehandCursor() && !in.actionSelection.open())) {
        double x, y; glfwGetCursorPos(window, &x, &y);
        hudPointer(window, in.hud, x, y);
        if (in.hud) in.hud->pointerButton(buttonCode, action == GLFW_PRESS);
        return;
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE && in.capture && in.handling())
        in.inventoryActions.push_back({in.crafting() ? viewer::InventoryDragActionKind::HandEndDrag :
            viewer::InventoryDragActionKind::HandRelease, 0, ""});
    if (!in.capture || in.wheelOpen || in.signalMouseSuppressed || action != GLFW_PRESS || !viewer::hudShowsGameplay(in.hudScreen)) return;
    if (buttonCode == GLFW_MOUSE_BUTTON_LEFT && in.actionSelection.open()) {
        const auto& item = in.actions[in.actionSelection.selected()].item;
        const auto target = in.actionSelection.confirm(in.actions, in.equippedSlot, in.equippedItem);
        if (target && (!in.driver.occupied() || (!in.driver.busy() && (*target < 4 || *target == viewer::punchSlot))) &&
            !in.weaponSwitching && !in.weaponReloading && in.selectionReady() && !in.groundSlotRequest) {
            in.slot = static_cast<std::uint8_t>(*target);
            in.requestedItem = item;
            in.slotRequestQueued = true;
            while (in.camera.viewMode() != viewer::Camera::ViewMode::original)
                in.camera.cycleViewMode();
        }
        in.leftPressed = false; in.suppressLeftUntilRelease = true;
        return;
    }
    if (in.driver.occupied() && !in.seatedFirearm) {
        if (buttonCode == GLFW_MOUSE_BUTTON_LEFT && in.equippedSlot == viewer::punchSlot && !in.driver.thirdPerson() &&
            !in.driver.driving() && !in.driver.busy() && !in.weaponSwitching && !in.weaponReloading)
            in.punchWindow = true;
        return;
    }
    if (in.weaponSwitching || in.weaponReloading || !in.selectionReady()) {
        if (buttonCode == GLFW_MOUSE_BUTTON_LEFT) in.suppressLeftUntilRelease = true;
        return;
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_LEFT) {
        in.leftPressed = true;
        if (viewer::directionalMeleeSlot(in.equippedSlot)) in.drag = {};
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_RIGHT &&
        (in.handling() || in.canThrowGrenade || viewer::directionalMeleeSlot(in.equippedSlot))) in.rightPressed = true;
    if (buttonCode == GLFW_MOUSE_BUTTON_RIGHT && in.equippedSlot == viewer::punchSlot && !in.handling()) {
        in.suppressRightUntilRelease |= in.actionSelection.open();
        in.rightPressed = !in.suppressRightUntilRelease;
        in.drag = {};
    }
    if (buttonCode == GLFW_MOUSE_BUTTON_RIGHT && in.canScope && !in.handling()) in.camera.cycleViewMode();
}
void scroll(GLFWwindow* window, double, double y) {
    auto& in = input(window);
    if (!in.active()) return;
    if (in.reporting()) { in.reports->wheel(float(y)); return; }
    if (in.briefing) { if (in.briefingView) in.briefingView->wheel(float(y)); return; }
    if (in.wheelOpen) return;
    if (viewer::hudShowsGameplay(in.hudScreen) && (in.capture || in.equipmentCursor) &&
        in.handling() && (in.holdingProp || in.handInventoryActive) && !in.driver.occupied() && !in.inSleepSession && std::isfinite(y) && y != 0) {
        in.gripScroll = std::clamp(in.gripScroll + static_cast<float>(std::clamp(y,-20.0,20.0)), -20.f, 20.f);
        return;
    }
    if ((!viewer::hudShowsGameplay(in.hudScreen) || !in.capture) && in.hud) {
        double x, cursorY; glfwGetCursorPos(window, &x, &cursorY);
        hudPointer(window, in.hud, x, cursorY);
        in.hud->mouseWheel(static_cast<float>(y));
    }
    if (viewer::hudShowsGameplay(in.hudScreen) && in.capture && std::isfinite(y) && y != 0) {
        in.cancelInteraction |= in.handling() || viewer::directionalMeleeSlot(in.equippedSlot) || viewer::unarmedSlot(in.equippedSlot);
        if (in.equippedSlot == viewer::punchSlot) in.suppressRightUntilRelease |= in.rightHeld;
        in.actionSelection.cycle(y > 0 ? 1 : -1, in.actions, in.equippedSlot, in.equippedItem);
        in.suppressLeftUntilRelease |= in.leftHeld;
        in.leftPressed = false;
    }
}
void cancelHeldInput(Input& in) {
    in.cancelInteraction = true;
    in.talkHeld = in.mouseTalkHeld = false;
    if (in.briefingView) in.briefingView->focusLost();
    in.altHeld.fill(false);
    in.cancelSignal();
    in.signalMouseSuppressed = false;
    in.throwHeld = in.throwPressed = in.suppressThrowUntilRelease = false;
    in.actionSelection.close();
    if (in.hud) in.hud->cancelPointerInteraction();
    in.drag = {}; in.gripScroll = 0; in.prone = in.reload = false;
    in.contextAction = in.toggleDrivingCamera = in.punchWindow = in.toggleRadio = in.hornPressed = false;
    in.leftPressed = in.rightPressed = in.leftHeld = in.rightHeld = in.equipmentGripHeld = false;
    in.suppressLeftUntilRelease = in.suppressRightUntilRelease = false;
}
void updateWindowInput(GLFWwindow* window, Input& in) {
    in.firstMouse = true;
    if (!in.active()) cancelHeldInput(in);
    syncCursor(window, in);
}
void focus(GLFWwindow* window, int focused) {
    auto& in = input(window);
    in.focused = focused != 0;
    if (!in.minimized) updateWindowInput(window, in);
}
void iconify(GLFWwindow* window, int minimized) {
    auto& in = input(window);
    in.minimized = minimized != 0;
    if (in.focused) updateWindowInput(window, in);
}
#endif
struct Graphics {
    GLFWwindow* window = nullptr;
    bool ownsWindow = false;
#ifdef MP_GRAPHICS
    bool hidden = false;
    viewer::WeatherOptions weather;
    viewer::Atmosphere atmosphere;
    viewer::DarkAdaptation darkAdaptation;
    std::optional<viewer::CameraOcclusion> cameraOcclusion;
    std::optional<viewer::TerrainHorizon> terrainHorizon;
    std::optional<viewer::SceneryOcclusion> sceneryOcclusion;
    std::unique_ptr<viewer::Renderer> renderer;
    std::unique_ptr<viewer::RuntimeGraphicsSettings> settings;
    viewer::Settings preferences;
    std::unique_ptr<viewer::GpuTimer> gpuTimer;
    std::unique_ptr<viewer::BirdRenderer> birds;
    std::unique_ptr<viewer::ReticleOverlay> reticle;
    std::unique_ptr<viewer::Hud> hud;
    std::unique_ptr<viewer::replay::Recorder> replay;
    std::unique_ptr<multiplayer::BriefingView> briefing;
    float speedMetersPerSecond = 0;
    std::unique_ptr<viewer::WeaponOverlay> weapon;
    std::unique_ptr<multiplayer::ClientAudio> audio;
    std::unique_ptr<multiplayer::ClientVoice> voice;
    multiplayer::WeaponFeedbackPrediction weaponFeedback;
    multiplayer::RemoteSoundCues remoteEvents;
    viewer::BloodMist localBloodMist;
    viewer::MuzzleFlash muzzleFlash;
    std::size_t muzzleSlot = 0;
    glm::vec3 muzzleModelPosition{0};
    std::unique_ptr<multiplayer::PlayerRenderer> players;
    std::unique_ptr<viewer::PlayerBodyRenderer> body;
    ~Graphics() {
        replay.reset();
        briefing.reset();
        gpuTimer.reset();
        voice.reset();
        audio.reset(); birds.reset(); body.reset(); players.reset(); weapon.reset(); hud.reset(); reticle.reset(); renderer.reset();
        if (window) {
            glfwSetWindowUserPointer(window, nullptr);
            glfwSetKeyCallback(window, nullptr); glfwSetCursorPosCallback(window, nullptr);
            glfwSetCharCallback(window, nullptr);
            glfwSetScrollCallback(window, nullptr);
            glfwSetMouseButtonCallback(window, nullptr); glfwSetWindowFocusCallback(window, nullptr);
            glfwSetWindowIconifyCallback(window, nullptr);
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        }
        if (ownsWindow) { glfwDestroyWindow(window); glfwTerminate(); }
    }
    void initialize(multiplayer::Scene& scene, Input& in, const multiplayer::Options& options, GLFWwindow* sharedWindow,
                    viewer::PlayerInventory& inventory, const std::optional<viewer::CharacterOutfit>& clothes) {
        in.actions = viewer::actionShortcuts(inventory);
        hidden = options.hidden;
        window = sharedWindow;
        if (!window) {
            window = multiplayer::createClientWindow(options);
            ownsWindow = true;
        }
        glfwMakeContextCurrent(window); glfwSwapInterval(1);
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << std::endl;
        int width = 0, height = 0; glfwGetFramebufferSize(window, &width, &height);
        const auto renderSize = options.graphics.renderSize();
        in.renderSize = renderSize;
        std::cout << viewer::windowModeNames.at(static_cast<int>(options.graphics.windowMode)) << "; render resolution "
                  << renderSize.x << 'x' << renderSize.y << "; GUI resolution " << width << 'x' << height << '\n';
        bindInput(in);
        if (!options.hidden) viewer::enableRawMouseMotion(window);
        const auto shaders = multiplayer::resourceRoot() / "shaders";
        weather = options.weather;
        if (options.arenaMode)
            weather.changing = weather.rain = weather.fogPatches = weather.windDebris = false;
        viewer::prepareBuildingAppearance(scene.model);
        renderer = std::make_unique<viewer::Renderer>(scene.model, shaders, scene.trees ? &*scene.trees : nullptr,
            &scene.zombies, scene.forests ? &*scene.forests : nullptr, &scene.dogs, weather.changing || weather.treeWind,
            viewer::WindowGeometry::Procedural, options.graphics.sunShadowResolution);
        renderer->configureWeather(weather, *scene.collision, true, options.rainEffects);
        auto mapLayers = viewer::prepareMapLayers(scene.model, scene.forests ? &*scene.forests : nullptr,
                                                  scene.crops ? &*scene.crops : nullptr);
        if (scene.crops) {
            viewer::CropRenderOptions cover;
            cover.scrubClumps = true;
            renderer->loadCrops(std::move(*scene.crops), cover);
            scene.crops.reset();
            std::cout << "Loaded mapped plant cover for " << scene.mapSource.path() << '\n';
        }
        if (options.streetlights && !scene.mapSource.path().empty())
            renderer->setStreetlights(scene.mapSource.path().parent_path() / "poles.instances.json");
        renderer->setFlashlightDust(true);
        if (options.indoorWallOcclusion)
            renderer->setCameraOcclusion(&cameraOcclusion.emplace(scene.model));
        if (options.terrainHorizon)
            renderer->setTerrainHorizon(&terrainHorizon.emplace(scene.model));
        if (options.sceneryOcclusion)
            renderer->setSceneryOcclusion(&sceneryOcclusion.emplace(scene.model,options.scalarScenery),
                                           viewer::SceneryStage::Adaptive);
        renderer->setSunReceiverCulling(options.sunReceiverCulling);
        renderer->setAdaptiveScenery(true);
        renderer->setEarlyCrowd(true);
        renderer->setCrowdShading(viewer::CrowdShading::OpaqueForward);
        // The first target prepares combat and crowd shaders before we connect.
        // The first visible frame uses the server's actual attributes.
        renderer->setPlayerAttributes(viewer::PlayerAttributes{});
        if (options.arenaMode) {
            atmosphere.density = atmosphere.groundFog.density = 0;
        } else if (options.proceduralRace) {
            // Generated terrain has its own local height datum. Keep a fixed
            // valley fog layer whose top reaches the starting grid's eye level.
            atmosphere.groundFog.baseHeight = scene.spawnEye.y - atmosphere.groundFog.height;
        }
        renderer->setAtmosphere(atmosphere);
        renderer->setVehicleAssets(multiplayer::resourceRoot() / "assets/vehicles/models", scene.collision.get());
        renderer->setGroundItems(*scene.groundItems, scene.groundModels);
        birds = std::make_unique<viewer::BirdRenderer>(shaders, multiplayer::resourceRoot() / "assets/pigeon/flock.json");
        const auto* lamps = viewer::initializeRendererSettings(*renderer, scene.model, options.graphics, in.camera,
                                                               *scene.vehicles, birds.get());
        in.distantSceneCache = renderer->distantSceneCacheEnabled();
        settings = std::make_unique<viewer::RuntimeGraphicsSettings>(window, *renderer, scene.model, options.graphics);
        renderer->setGripModel(viewer::loadModel(multiplayer::gripModelPath()));
        reticle = std::make_unique<viewer::ReticleOverlay>(shaders);
        reticle->setClipping(true);
        hud = std::make_unique<viewer::Hud>(multiplayer::resourceRoot() / "ui", inventory, multiplayer::weaponModelDirectory());
        in.hud = hud.get();
        replay = std::make_unique<viewer::replay::Recorder>(*hud,*reticle,shaders,options.replay,!options.hidden);
        gpuTimer = std::make_unique<viewer::GpuTimer>(
            [this](auto frame, double ms) { replay->gpuTime(frame,ms); });
        in.replay = replay.get();
        briefing=std::make_unique<multiplayer::BriefingView>(multiplayer::resourceRoot()/"ui");
        in.briefingView=briefing.get();
        if (const auto minimap = viewer::findMinimapSource(scene.model)) {
            hud->setMinimap(*minimap, renderer->sceneTexture(minimap->texture), std::move(mapLayers));
            hud->setMinimapRoads(scene.model);
        }
        const viewer::FPSConfig playerConfig;
        const auto outfit = clothes ? viewer::fitOutfit(*clothes) : viewer::playerOutfit();
        weapon = std::make_unique<viewer::WeaponOverlay>(shaders, multiplayer::weaponModelDirectory(),
            viewer::WeaponViewBody{playerConfig.height, playerConfig.eyeHeight}, outfit, scene.initialWeapons.axeItem());
        renderer->loadGrenadeModel(multiplayer::weaponModelDirectory() / "he_grenade.glb");
        renderer->loadGrenadeModel(multiplayer::weaponModelDirectory() / "molotov.glb", viewer::GrenadeKind::molotov);
        players = std::make_unique<multiplayer::PlayerRenderer>(weapon.get());
        body = std::make_unique<viewer::PlayerBodyRenderer>(shaders);
        if (lamps) {
            players->prepareStreetlights(*lamps);
            body->prepareStreetlights(*lamps);
        }
        players->loadLocalRig(body.get(), outfit, options.campaignMode);
        viewer::AudioOptions audioOptions;
        audioOptions.directory = multiplayer::audioDirectory();
        audioOptions.enabled = options.audio;
        audioOptions.gain = options.audioSettings.volume;
        audioOptions.rain = weather.rain;
        if (weather.rain || weather.changing) {
            audioOptions.rainIndoors = [&scene, &in] {
                const auto eye = in.camera.position();
                return scene.collision->insideBuilding(eye - glm::vec3(0, .01f, 0), .01f, .02f);
            };
        }
        preferences = {settings->settings(), options.audioSettings};
        audio = std::make_unique<multiplayer::ClientAudio>(audioOptions);
        if (!weather.changing) audio->setWeather(weather.at(0));
        voice = std::make_unique<multiplayer::ClientVoice>(audio->enabled());
        multiplayer::releaseClientUploadMemory(scene);
    }
    void bindInput(Input& in) {
        in.hud = hud.get();
        in.replay = replay.get();
        // The menu owns the callbacks during loading and reconnection. Resample
        // when taking the window back, then follow events without polling X11.
        in.minimized = glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0;
        in.focused = hidden || glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
        in.firstMouse = true;
        glfwSetWindowUserPointer(window, &in); glfwSetKeyCallback(window, key); glfwSetCursorPosCallback(window, mouse);
        glfwSetMouseButtonCallback(window, button); glfwSetWindowFocusCallback(window, focus);
        glfwSetWindowIconifyCallback(window, iconify);
        glfwSetCharCallback(window, [](GLFWwindow* w,unsigned codepoint) {
            auto& in=input(w);
            if (in.reporting()) in.reports->character(codepoint);
            else if (in.briefing && in.briefingView) in.briefingView->character(codepoint);
        });
        glfwSetScrollCallback(window, scroll);
        syncCursor(window, in);
    }
#else
    void bindInput(Input&) {}
    void initialize(multiplayer::Scene&, Input&, const multiplayer::Options&, GLFWwindow*, viewer::PlayerInventory&,
                    const std::optional<viewer::CharacterOutfit>&) { throw std::runtime_error("This build supports --headless clients only"); }
#endif
    bool closed() const {
#ifdef MP_GRAPHICS
        return window && glfwWindowShouldClose(window);
#else
        return false;
#endif
    }
};
multiplayer::Command command(Input& in, GLFWwindow* window, bool bot, double seconds, float swayScale = 1, const viewer::Camera* firingCamera = nullptr) {
    multiplayer::Command c;
    const auto releasePointer = multiplayer::takeInventoryActions(c,in.inventoryActions);
    // Send the requested change once. Later movement packets must not
    // reselect an old slot when equipment changes on the authority.
    c.preserveEquippedSlot = !in.slotRequestQueued || in.groundSlotRequest.has_value() || std::any_of(c.inventoryActions.begin(), c.inventoryActions.end(),
        [](const auto& action) { return action.kind == viewer::InventoryDragActionKind::PickUpBackpack ||
            action.kind == viewer::InventoryDragActionKind::EquipGround ||
            action.kind == viewer::InventoryDragActionKind::DiscardEquipped; });
    if (!c.preserveEquippedSlot) c.switchItem = in.requestedItem;
    c.sleepAction = std::exchange(in.sleepAction, std::nullopt);
    c.removeMapMark = std::exchange(in.removeMapMark, 0);
    const auto aim = in.weaponMotion.aimCamera(firingCamera ? *firingCamera : in.camera, in.equippedSlot, seconds, !in.driver.occupied() && !in.handling(), swayScale);
    c.movement.yawDegrees = aim.yawDegrees(); c.pitch = aim.pitchDegrees(); c.slot = in.slot;
    c.objectHandling = in.temporaryHandling();
    c.crafting = in.crafting() || in.craftingExitPending;
    if (in.inventoryActions.empty()) in.craftingExitPending = false;
#ifdef MP_GRAPHICS
    if (in.handling() && window && (c.crafting || c.objectHandling || c.slot == viewer::handlingSlot) &&
        (c.crafting || in.equipmentCursor || in.freehandCursor())) {
        int width = 0, height = 0; glfwGetFramebufferSize(window,&width,&height);
        // The HUD may have processed mouse-up a frame before this command is sent.
        if (releasePointer)
            c.interactionDirection = viewer::cursorInteractionDirection(in.camera,*releasePointer,in.renderSize,{width,height});
        else c.interactionDirection = in.capture && !in.freehandCursor() ? std::optional<glm::vec3>(in.camera.direction()) :
            viewer::cursorInteractionDirection(in.camera,in.cursorFraction,in.renderSize,{width,height});
    }
#else
    (void)releasePointer;
#endif
    c.flashlight = in.flashlight;
    if (in.inSleepSession) { in.contextAction = in.toggleRadio = in.hornPressed = false; c.cancelInteraction = true; return c; }
    if (bot) { c.movement.forward = 1; c.movement.yawDegrees = 0; c.pitch = 0; return c; }
    c.cancelInteraction = true;
    if (!window) return c;
#ifdef MP_GRAPHICS
    if (!in.active()) return c;
    if (viewer::hudShowsGameplay(in.hudScreen) && (in.capture || in.crafting())) {
        const auto held = [&](int code) { return glfwGetKey(window, code) == GLFW_PRESS ? 1.0f : 0.0f; };
        c.movement.forward = held(GLFW_KEY_W) - held(GLFW_KEY_S); c.movement.right = held(GLFW_KEY_D) - held(GLFW_KEY_A);
        c.movement.run = held(GLFW_KEY_LEFT_SHIFT); c.movement.jump = held(GLFW_KEY_SPACE);
        c.movement.crouch = held(GLFW_KEY_LEFT_CONTROL) || held(GLFW_KEY_RIGHT_CONTROL);
        c.movement.toggleProne = in.prone; in.prone = false;
        c.movement.curl = held(GLFW_KEY_X);
        if (in.capture && !in.wheelOpen && !in.actionSelection.open())
            c.movement.lean = held(GLFW_KEY_E) - held(GLFW_KEY_Q);
        c.guard = in.capture && !in.wheelOpen && !in.actionSelection.open() && !in.handling() &&
            !in.weaponSwitching && !in.driver.occupied() && in.equippedSlot == viewer::punchSlot &&
            in.selectionReady() && held(GLFW_KEY_B);
    }
#endif
    c.gripScroll = std::exchange(in.gripScroll, 0);
    if (!in.capture) {
        if (in.equipmentCursor) {
            c.cancelInteraction = in.cancelInteraction; in.cancelInteraction = false;
            // Preserve a pre-existing world grip until the drawer has routed
            // its release to storage or ground on the rendering thread.
            c.left = in.equipmentGripHeld; c.drag = in.drag; in.drag = {};
            const bool handling = in.handling() && !c.cancelInteraction && !in.weaponSwitching &&
                !in.weaponReloading && in.selectionReady();
            c.right = handling && in.rightHeld && !in.suppressRightUntilRelease;
            c.throwHeld = handling && !in.suppressThrowUntilRelease && (in.throwPressed || in.throwHeld);
            in.throwPressed = false;
        }
        return c;
    }
#ifdef MP_GRAPHICS
    if (!viewer::hudShowsGameplay(in.hudScreen)) return c;
    c.cancelInteraction = in.cancelInteraction || in.wheelOpen || in.signalMouseSuppressed;
    in.cancelInteraction = false;
    c.contextAction = std::exchange(in.contextAction,false) && !in.wheelOpen && !in.actionSelection.open();
    c.punchWindow = std::exchange(in.punchWindow,false) && !c.cancelInteraction && in.driver.occupied();
    c.toggleRadio = std::exchange(in.toggleRadio,false) && !c.cancelInteraction && in.driver.cabinCar();
    c.horn = (std::exchange(in.hornPressed, false) || glfwGetKey(window, GLFW_KEY_K) == GLFW_PRESS) &&
        !c.cancelInteraction && !in.actionSelection.open() && in.hudScreen == viewer::HudScreen::Gameplay &&
        in.driver.occupied() && in.driver.seat() == 0 && !in.driver.busy();
    c.reload = in.reload; in.reload = false; c.drag = in.drag; in.drag = {};
    c.signal = in.pendingSignal; in.pendingSignal = multiplayer::SignalKind::None;
    if (!in.wheelOpen && !in.leftHeld && !in.rightHeld) in.signalMouseSuppressed = false;
    c.left = !c.punchWindow && !in.driver.busy() && (!in.driver.occupied() || in.seatedFirearm) && !c.cancelInteraction && !in.wheelOpen && !in.signalMouseSuppressed && !in.actionSelection.open() && !in.suppressLeftUntilRelease && !in.weaponSwitching && !in.weaponReloading && in.selectionReady() &&
        (in.freehandCursor() ? in.equipmentGripHeld : in.handling() ? in.leftHeld : (in.leftPressed || in.leftHeld));
    c.right = !in.driver.occupied() && !c.cancelInteraction && !in.suppressRightUntilRelease && !in.wheelOpen && !in.signalMouseSuppressed &&
        !in.weaponSwitching && !in.weaponReloading && in.selectionReady() &&
        (in.aiming() || in.handling() || in.canThrowGrenade || viewer::directionalMeleeSlot(in.equippedSlot) ||
         (in.equippedSlot == viewer::punchSlot && !in.actionSelection.open())) &&
        (in.rightPressed || in.rightHeld);
    c.throwHeld = in.handling() && !in.driver.occupied() && !c.cancelInteraction && !in.suppressThrowUntilRelease &&
        !in.weaponSwitching && !in.weaponReloading && in.selectionReady() && (in.throwPressed || in.throwHeld);
    if (!in.driver.canReachDoor() || !in.leftHeld || !(in.altHeld[0] || in.altHeld[1]))
        in.seatDoorHeld = false;
    if (in.seatDoorHeld && !c.cancelInteraction) {
        c.objectHandling = c.left = true;
        c.punchWindow = c.reload = false;
    }
    in.throwPressed = false;
    in.leftPressed = in.rightPressed = false;
#endif
    return c;
}
}
int multiplayer::runClientSession(const Options& requestedOptions, GLFWwindow* window,
                                  const SessionFeedback& feedback, const std::function<void()>& checkServer,
                                  const std::function<std::optional<double>()>& serverSimulationMilliseconds,
                                  ScenePreload* preload, LocalSession local) {
#ifndef MP_GRAPHICS
    (void)serverSimulationMilliseconds;
#endif
    const auto cancelJoin = [&] {
        if (local.rejoiningHost) throw ConnectionLost("Rejoin cancelled");
        return 0;
    };
    const auto configured = discoverSession(requestedOptions, feedback, checkServer);
    if (!configured) return cancelJoin();
    const auto& options = *configured;
#ifdef MP_GRAPHICS
    auto* log = local.diagnostics;
    if (log) log->record("loading scene");
#endif
    const auto load = [&] {
        return std::make_unique<Scene>(options, ZombiePopulationLoader{}, std::nullopt, SceneRole::Replica,
            DogPopulationLoader{}, std::nullopt, preload);
    };
    std::unique_ptr<Scene> loaded;
    if (feedback) {
        auto loading = std::async(std::launch::async, load);
        bool cancelled = false;
        while (loading.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) {
            if (!feedback(cancelled ? "Cancelling - finishing scene preparation..." : "Loading scene...")) cancelled = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        loaded = loading.get();
        if (cancelled) return cancelJoin();
    } else loaded = load();
    auto& scene = *loaded;
    for (auto& instance : scene.zombies.instances) instance.removed = true;
    multiplayer::Prediction prediction;
    prediction.setDayLengthSeconds(scene.dayNight.dayLengthSeconds);
    multiplayer::Snapshots snapshots;
    multiplayer::SprayPrediction spray;
    viewer::boid::Replica birds;
#ifdef MP_GRAPHICS
    viewer::BirdFeedback birdFeedback;
#endif
    bool birdCheckpointRequested=false;
    std::size_t receivedBirdFrames=0;
    Input in; in.camera.setPosition(scene.spawnEye); in.camera.setOrientation(options.look.x, options.look.y);
    in.arenaMode = options.arenaMode;
    std::optional<viewer::PlayerInventory> inventory;
    Graphics graphics;
    float playerSpeed = 0;
    const auto swayScale = [&] {
        const auto& controller = prediction.controller();
        return viewer::sniperSwayScale(playerSpeed, controller.movementState().posture, controller.config());
    };
    // A hidden graphics capture has no one to press Ready. Use the same
    // unattended deployment as a headless client on both sides of the link.
    const bool interactiveBriefing = !options.headless && !options.hidden;
    CharacterSelection selection;
    CharacterAppearance localAppearance;
    std::optional<viewer::CharacterOutfit> clothes;
    std::string characterName;
    try {
        selection = characterSelection(characterProfilePath(), interactiveBriefing);
        localAppearance = loadSavedCharacterAppearance(resourceRoot(), selection.profile, &characterName, &clothes);
    } catch (const std::exception& error) {
        if (interactiveBriefing && selection.libraryId.empty()) throw;
        localAppearance = defaultCharacterAppearance();
        selection.activeId.clear();
        selection.profile.reset();
        characterName.clear();
        std::cerr << "Character appearance: " << error.what() << "; using the default character\n";
#ifdef MP_GRAPHICS
        if (log) log->record("default character fallback");
#endif
    }
    if (!options.headless) {
        inventory.emplace(scene.initialInventory);
        graphics.initialize(scene, in, options, window, *inventory, clothes);
#ifdef MP_GRAPHICS
        graphics.briefing->setEditor(local.menu,local.characters);
#endif
    }
    multiplayer::Network network(options.fakeLagMs, options.fakeLossPercent);
    multiplayer::CharacterAppearanceOutbox appearanceUpload;
    multiplayer::ClientCharacterAppearances appearances;
    auto localAppearanceBytes = std::make_shared<const std::vector<std::uint8_t>>(multiplayer::encodeCharacterAppearance(localAppearance));
    Hello hello{scene.fingerprint, characterName, interactiveBriefing};
    hello.ownerKey=local.ownerKey;
    if (interactiveBriefing) {
        hello.libraryId=selection.libraryId; hello.operatorId=selection.activeId;
    }
    ClientConnection link(network, options.address, std::move(hello), local.hostRejoin);
#ifdef MP_GRAPHICS
    if (log) log->record("scene ready, connecting");
    std::unique_ptr<ReportView> reports;
    const auto openReport = [&] {
        in.talkHeld = in.mouseTalkHeld = in.leftHeld = in.rightHeld = in.throwHeld = false;
        if (reports) reports->open();
    };
#endif
    auto appearanceConnection = link.handle();
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now(); auto previous = start;
    double accumulator = 0, lastSnapshot = 0, lastCommandProgress = 0, lastResend = 0;
    std::uint32_t self = 0;
    multiplayer::MissionStatus missionStatus;
    missionStatus.briefing = interactiveBriefing;
    double lastBriefingHeartbeat=-1;
    std::uint32_t missionAttempt=0;
    multiplayer::VoiceRoster voiceRoster;
    double facedGuardAlertAt = -1;
    std::size_t received = 0, mostPlayers = 0;
    std::map<std::uint32_t, glm::vec3> remoteOrigins;
    float remoteTravel = 0;
    glm::vec3 visualOffset(0);
    multiplayer::PlayerState ownState;
    std::unique_ptr<multiplayer::ArenaRecord> arenaRecord;
    if (options.arenaMode) {
        try {
            arenaRecord=std::make_unique<multiplayer::ArenaRecord>(selection.profile.value_or(characterProfilePath()));
        } catch (const std::exception& error) { std::cerr << "Arena record: " << error.what() << '\n'; }
    }
    double ownStateReceivedAt = 0;
    std::uint64_t localMeleeCommand = 0;
#ifdef MP_GRAPHICS
    std::shared_ptr<const viewer::PhysicalPlayerPose> previousPhysical;
    double physicalInterval = 0;
    PunchPrediction localPunch;
    bool inputWasPaused = false;
    bool showingBriefingTitle = false;
    bool waitForTick = false;
    double lastDamageSeconds = -1;
    viewer::FrameInterval interval;
    std::optional<Clock::time_point> previousPresentation;
    const auto reportInterval = [&] {
        const auto gpu = graphics.gpuTimer->takeInterval();
        const auto server = serverSimulationMilliseconds ? serverSimulationMilliseconds() : std::nullopt;
        if (log) log->performance(interval,gpu,server);
        return std::make_pair(gpu.average(),server);
    };
    const auto pauseTimings = [&] {
        if (interval.frames) reportInterval();
        interval = {};
        previousPresentation.reset();
    };
#endif
    std::uint64_t lastInventoryCommand = 0;
    auto weaponDefinitions = scene.initialWeapons;
    auto inventoryWeapons = scene.initialWeapons;
#ifdef MP_GRAPHICS
    viewer::WeaponAim weaponAim;
    viewer::FirearmSight firearmSight;
    if (in.hud) in.hud->setGroundItems(*scene.groundItems, inventoryWeapons, *scene.collision);
#endif
    bool hostEndedSession=false;
    while (!graphics.closed() && !in.leave) {
#ifdef MP_GRAPHICS
        // Without a buffer swap there is no VSync wait. Count the work done
        // since the previous iteration toward the 60 Hz client interval.
        if (waitForTick) std::this_thread::sleep_until(previous + std::chrono::duration<double>(tickSeconds));
#endif
        if (checkServer) checkServer();
        const auto clockNow = Clock::now();
        const double now = std::chrono::duration<double>(clockNow - start).count();
        if (options.seconds && now >= options.seconds) {
            if (link.recovering()) throw ConnectionLost("Connection lost: server stopped responding before the timed session ended");
            break;
        }
        link.update(now);
        const auto connection = link.handle();
        if (connection != k_HSteamNetConnection_Invalid && connection != appearanceConnection) {
#ifdef MP_GRAPHICS
            if (log) log->record("reconnect attempt");
#endif
            appearanceConnection = connection;
            appearances = {};
            appearanceUpload = {};
            snapshots.resetConnection(scene);
            spray={};
            birds = {};
            birdCheckpointRequested = false;
#ifdef MP_GRAPHICS
            birdFeedback = {};
            localPunch = {};
            if (graphics.players) {
                graphics.players->resetLocomotion();
                graphics.players->clearAppearances();
            }
#endif
            voiceRoster = {};
        }
        const double dt = std::min(.1, std::chrono::duration<double>(clockNow - previous).count()); previous = clockNow;
        const bool inputPaused = prediction.outstanding() >= Prediction::commandLimit;
        const bool waiting = !prediction.ready() || link.recovering() || inputPaused;
#ifdef MP_GRAPHICS
        if (waiting && graphics.replay) {
            graphics.replay->pause(clockNow);
            pauseTimings();
        }
        if (waiting && graphics.audio) {
            graphics.audio->setCarRadios({}, now);
            graphics.audio->setHorns({}); graphics.audio->setSprayers({});
        }
        if (graphics.window && inputPaused && !inputWasPaused && !link.recovering()) {
            graphics.bindInput(in);
            cancelHeldInput(in);
            in.inventoryActions.clear();
            graphics.hud->resetMissionInteraction();
        }
        inputWasPaused = inputPaused;
        if (graphics.window && !link.recovering() && !inputPaused) {
            for (const auto action : graphics.hud->takeVoiceActions()) graphics.voice->action(action);
            bool settingsChanged = false;
            if (const auto changed = graphics.hud->takeSettingsRequest()) {
                graphics.settings->apply(changed->graphics);
                graphics.audio->setGain(changed->audio.volume);
                graphics.preferences = *changed;
                settingsChanged = true;
                in.distantSceneCache = changed->graphics.distantScenery != viewer::distantSceneryDisabledIndex;
                in.firstMouse = true;
            }
            syncCursor(graphics.window, in);
            glfwPollEvents();
            const auto previousDistance = graphics.settings->settings().distantScenery;
            graphics.settings->syncDistantScenery(in.distantSceneCache);
            graphics.preferences.graphics = graphics.settings->settings();
            if (settingsChanged || previousDistance != graphics.preferences.graphics.distantScenery)
                viewer::writeSettings(options.settingsFile, graphics.preferences);
            graphics.hud->setSettings(graphics.preferences);
            in.renderSize = graphics.settings->renderSize();
        } else if (graphics.window && !feedback) glfwPollEvents();
        if (in.hud && !link.recovering() && !inputPaused) {
            if (const auto action = in.hud->takeSleepAction()) in.sleepAction = *action;
            auto actions = in.hud->takeInventoryActions();
            if (!actions.empty()) in.actions = viewer::actionShortcuts(*inventory);
            for (const auto& action : actions) {
                if (action.kind == viewer::InventoryDragActionKind::HandGrabWorld)
                    in.equipmentGripHeld = true;
                if (action.kind == viewer::InventoryDragActionKind::HandStore || action.kind == viewer::InventoryDragActionKind::HandRelease ||
                    action.kind == viewer::InventoryDragActionKind::HandEndDrag)
                    in.equipmentGripHeld = false;
            }
            in.inventoryActions.insert(in.inventoryActions.end(), actions.begin(), actions.end());
        }
#endif
        if (waiting && feedback) {
            auto status = link.recovering() ? link.progress(now) : inputPaused ? "Connection interrupted - waiting for input acknowledgement..." :
                "Connecting - waiting for player state...";
            if (!feedback(status)) {
                if (link.recovering() || inputPaused) throw ConnectionLost("Reconnection cancelled");
                break;
            }
        }
#ifdef MP_GRAPHICS
        const auto simulationStart = Clock::now();
#endif
        const auto messages = network.receive();
#ifdef MP_GRAPHICS
        const auto sendReport = [&](std::string_view packet) { return network.sendReport(connection, packet); };
        const auto failure = [&](const std::string& reason) {
            if (!log) return;
            const auto context = reason + " tick=" + std::to_string(snapshots.empty() ? 0 : snapshots.latest().tick) +
                " outstanding=" + std::to_string(prediction.outstanding()) + network.failureStats(connection);
            if (reports) log->failure(context, now, sendReport);
            else log->record(context);
        };
        if (reports && link.welcomed()) {
            for (const auto& [c, packet] : network.reportPackets)
                if (c == connection) log->outbox.acknowledge(packet);
        }
#endif
        for (const auto& event : network.events) {
            if (event.connection==connection && event.state==k_ESteamNetworkingConnectionState_ClosedByPeer &&
                event.endReason==campaignSaved) {
                if (local.endMessage) *local.endMessage="Campaign saved. The host ended the session for everyone.";
                hostEndedSession=true;
                break;
            }
#ifdef MP_GRAPHICS
            if (log && event.connection == connection && (event.state == k_ESteamNetworkingConnectionState_ClosedByPeer ||
                event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally)) {
                const auto code = "connection ended code=" + std::to_string(event.endReason);
                if (link.welcomed() && (canReconnect(event.endReason) || event.endReason == malformedMessage ||
                    event.endReason == outgoingSizeLimit || event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally))
                    failure(code);
                else log->record(code);
            }
#endif
            link.event(event, now);
        }
        if (hostEndedSession) break;
        for (const auto& [c, message] : messages) try {
            if (c != link.handle()) continue;
            if (const auto* welcome = std::get_if<multiplayer::Welcome>(&message)) {
                link.accept(*welcome, now);
#ifdef MP_GRAPHICS
                reports.reset();
                if (log && graphics.window && welcome->acceptsReports && local.ownerKey == ResumeToken{}) {
                    log->welcome(options.address);
                    try { reports = std::make_unique<ReportView>(resourceRoot() / "ui", *log, graphics.preferences, options.address); }
                    catch (const std::exception&) { log->record("report window unavailable"); }
                } else if (log) log->record("welcome");
                if (log && interactiveBriefing) log->record("briefing");
                in.reports = reports.get();
                if (graphics.briefing) graphics.briefing->enableReports(bool(reports));
#endif
                if (link.recovering()) {
                    // The server starts a new input sequence on the replacement socket.
                    // Discard local gestures and predicted actions from the lost connection.
                    prediction = {};
                    prediction.setDayLengthSeconds(scene.dayNight.dayLengthSeconds);
                    lastInventoryCommand = localMeleeCommand = 0;
                    accumulator = 0;
                    Input fresh;
                    fresh.arenaMode = in.arenaMode;
                    fresh.camera = in.camera;
                    fresh.flashlight = in.flashlight;
#ifdef MP_GRAPHICS
                    fresh.focused = in.focused;
                    fresh.minimized = in.minimized;
                    fresh.distantSceneCache = in.distantSceneCache;
                    fresh.briefingView = graphics.briefing.get();
                    fresh.reports = reports.get();
                    fresh.hud = graphics.hud.get();
                    fresh.replay = graphics.replay.get();
                    if (graphics.hud) graphics.hud->resetMissionInteraction();
                    graphics.weaponFeedback = {};
#endif
                    in = std::move(fresh);
                }
                self = welcome->player;
                appearanceUpload.push(0, localAppearanceBytes);
                if (!link.recovering()) std::cout << "Connected as player " << self << std::endl;
            } else if (const auto* roster = std::get_if<multiplayer::VoiceRoster>(&message)) {
                voiceRoster = *roster;
#ifdef MP_GRAPHICS
                if (graphics.voice) {
                    std::vector<std::uint32_t> players;
                    for (const auto& player : roster->players) players.push_back(player.player);
                    graphics.voice->retainPlayers(players);
                }
#endif
            } else if (const auto* voice = std::get_if<multiplayer::VoicePacket>(&message)) {
#ifdef MP_GRAPHICS
                const auto known = std::find_if(voiceRoster.players.begin(), voiceRoster.players.end(),
                    [&](const auto& player) { return player.player == voice->player && player.player != self; });
                if (graphics.voice && known != voiceRoster.players.end()) graphics.voice->receive(*voice, now);
#else
                (void)voice;
#endif
            } else if (const auto* appearance = std::get_if<multiplayer::CharacterAppearanceChunk>(&message)) {
                const bool complete = appearances.receive(*appearance);
#ifdef MP_GRAPHICS
                if (graphics.players) {
                    if (!appearance->totalBytes) graphics.players->removeAppearance(appearance->player);
                    else if (complete) graphics.players->setAppearance(appearance->player, appearances.get(appearance->player));
                }
#endif
                if (complete) std::cout << "Character appearance received for player " << appearance->player << std::endl;
            } else if (const auto* snapshot = std::get_if<multiplayer::Snapshot>(&message)) {
                if (!link.welcomed() || snapshot->missionRevision<missionStatus.revision ||
                    !snapshots.push(*snapshot, now, network.estimatedOneWaySeconds(connection))) continue;
                if (snapshot->missionAttempt!=missionAttempt) {
                    missionAttempt=snapshot->missionAttempt;
                    spray={};
                    prediction.discardPending();
                    in.slotRequestQueued = false;
                    in.slotRequest.reset();
                    in.groundSlotRequest.reset();
                    in.requestedItem = 0;
                    in.inventoryActions.clear();
                    in.craftingExitPending = in.craftingHandling = in.equipmentGripHeld = false;
                    in.craftingExitSequence = 0;
                    lastInventoryCommand = localMeleeCommand = 0;
                    scene.doors->reset();
                    if (scene.campaignMode) while (scene.boxes->count()) scene.boxes->remove(scene.boxes->count()-1);
#ifdef MP_GRAPHICS
                    in.combatCamera={};
                    graphics.darkAdaptation = {};
                    graphics.weaponFeedback = {};
                    localPunch = {};
                    if (graphics.players) graphics.players->resetLocomotion();
                    if (graphics.hud) graphics.hud->resetMissionInteraction();
#endif
                }
                scene.groundItems->setGripPreviews(snapshot->gripPreviews);
                scene.groundItems->setLiquidEffects(snapshot->liquidDrops,snapshot->liquidStains);
                lastSnapshot = now; ++received; mostPlayers = std::max(mostPlayers, snapshot->players.size());
                const bool wasResting = in.inSleepSession;
                in.inSleepSession = snapshot->sleepPlan.inSleepSession(self);
                in.sleepRevision = snapshot->sleepPlan.revision;
#ifdef MP_GRAPHICS
                if (in.inSleepSession && !wasResting) {
                    in.equipmentGripHeld = false; in.cancelInteraction = true; in.drag = {};
                    in.suppressLeftUntilRelease |= in.leftHeld; in.suppressRightUntilRelease |= in.rightHeld;
                    in.suppressThrowUntilRelease |= in.throwHeld; in.throwPressed = false;
                    in.firstMouse = true;
                }
                if (in.inSleepSession) {
                    if (in.hudScreen != viewer::HudScreen::MissionMenu && in.hudScreen != viewer::HudScreen::Gameplay)
                        showHudScreen(graphics.window, in, viewer::HudScreen::Gameplay);
                    in.cancelSignal(); in.actionSelection.close(); in.altHeld.fill(false);
                }
#else
                (void)wasResting;
#endif
                for (const auto& p : snapshot->players) if (p.id != self) {
                    const auto origin = remoteOrigins.emplace(p.id, p.movement.feet).first->second;
                    remoteTravel = std::max(remoteTravel, glm::length(p.movement.feet - origin));
                }
                snapshots.apply(scene, now);
                bool found = false;
                for (const auto& p : snapshot->players) if (p.id == self) {
                    const bool ready = prediction.ready(); const auto before = prediction.eye();
                    if (!ready || !prediction.outstanding() || p.resolved > ownState.resolved) lastCommandProgress = now;
#ifdef MP_GRAPHICS
                    // Only accepted, newer snapshots reach here. The first one
                    // establishes a baseline; repeats cannot restart the flash.
                    if (ready && p.damageEvents > ownState.damageEvents) {
                        lastDamageSeconds = now;
                        if (graphics.audio) graphics.audio->damage(ownState, p);
                    }
                    in.combatCamera.reconcile(p.combatFeedback, now);
#endif
                    spray.acknowledge(p.resolved);
                    snapshots.bulletHoles().acknowledge(p.resolved);
                    const auto crafted = p.equippedCrafted ?
                        std::optional<viewer::Item>(viewer::restoreCraftedItem(*p.equippedCrafted)) : std::nullopt;
                    weaponDefinitions.synchronizeCrafted(crafted);
                    inventoryWeapons.synchronizeCrafted(crafted);
                    if (viewer::spraySlot(p.slot)) {
                        const auto* can=scene.initialInventory.definition(viewer::sprayColors[p.slot-viewer::firstSpraySlot].id);
                        if (!can || !weaponDefinitions.equipSpray(*can))
                            throw std::runtime_error("Unknown spray can");
                    }
                    if (p.slot<viewer::weaponIds.size() && !weaponDefinitions.state(p.slot).owned) {
                        const auto* item=scene.initialInventory.definition(viewer::weaponIds[p.slot]);
                        if (!item || !weaponDefinitions.storeWeapon(item->withId(p.equippedItem),
                                {p.slot,static_cast<int>(p.loaded),0}))
                            throw std::runtime_error("Invalid equipped weapon");
                    }
                    if (!ready || p.slot != ownState.slot || p.equippedItem != ownState.equippedItem ||
                        p.vehicle != ownState.vehicle || p.seat != ownState.seat) {
                        in.sword.cancel(); localMeleeCommand = 0;
                        if (ready && (p.slot != ownState.slot || p.equippedItem != ownState.equippedItem)) {
                            in.suppressLeftUntilRelease |= in.leftHeld;
                            in.suppressRightUntilRelease |= in.rightHeld;
                            in.suppressThrowUntilRelease |= in.throwHeld; in.throwPressed = false;
                        }
                        if (!weaponDefinitions.equip(p.slot))
                            throw std::runtime_error("Server equipped an unavailable weapon");
                        while (in.camera.viewMode() != viewer::Camera::ViewMode::original)
                            in.camera.cycleViewMode();
                    }
                    weaponDefinitions.setMeleeStrength(p.attributes.upperBodyMuscleMass());
                    in.sword.copyPlaybackRatesFrom(weaponDefinitions.directionalMelee());
                    in.canScope = weaponDefinitions.equipped().config.hasScope;
                    in.seatedFirearm = p.slot < 4 && !weaponDefinitions.equipped().config.grenade && !weaponDefinitions.equipped().config.melee;
                    in.canThrowGrenade = p.vehicle == multiplayer::noVehicle && weaponDefinitions.equipped().config.grenade.has_value();
                    if (inventory) in.reconcileSelection(p);
                    else in.equippedSlot = p.slot;
                    in.holdingProp = p.holdingProp;
                    in.handInventoryActive = p.handInventoryActive;
#ifdef MP_GRAPHICS
                    const bool craftingExitAcknowledged = in.craftingExitSequence && p.resolved >= in.craftingExitSequence;
                    if (in.hudScreen != viewer::HudScreen::Crafting && !in.holdingProp && !in.handInventoryActive &&
                        (!in.equipmentGripHeld || craftingExitAcknowledged) && !in.leftHeld && !in.craftingExitPending &&
                        (!in.craftingExitSequence || craftingExitAcknowledged)) {
                        in.craftingHandling = false;
                        in.equipmentGripHeld = false;
                        in.craftingExitSequence = 0;
                    }
#endif
                    in.weaponSwitching = p.weaponSwitchRemaining > 0;
                    in.weaponReloading = p.reloadRemaining > 0;
                    if (in.weaponSwitching || in.weaponReloading || p.vehicle != multiplayer::noVehicle ||
                        (localMeleeCommand && p.resolved >= localMeleeCommand && p.sword.elapsed < 0 &&
                         in.sword.pose(now).elapsed >= 0)) in.sword.cancel();
                    if (in.weaponSwitching) while (in.camera.viewMode() != viewer::Camera::ViewMode::original)
                        in.camera.cycleViewMode();
                    // Commands mask firing while busy. A synthetic false is
                    // not a physical release and must not rearm a held click.
                    if ((in.weaponSwitching || in.weaponReloading) && in.leftHeld)
                        in.suppressLeftUntilRelease = true;
                    if ((in.weaponSwitching || in.weaponReloading) && in.rightHeld)
                        in.suppressRightUntilRelease = true;
                    if ((in.weaponSwitching || in.weaponReloading) && in.throwHeld) {
                        in.suppressThrowUntilRelease = true; in.throwPressed = false;
                    }
#ifdef MP_GRAPHICS
                    graphics.weaponFeedback.reconcile(p);
                    localPunch.reconcile(p, snapshot->tick, now);
                    previousPhysical = ownState.physical;
                    physicalInterval = std::clamp(now - ownStateReceivedAt, .01, .10);
#endif
                    ownStateReceivedAt = now;
                    prediction.reconcile(p,*scene.collision);
                    const bool walking=p.vehicle==multiplayer::noVehicle && ownState.vehicle==multiplayer::noVehicle;
                    in.driver.followCar(p.vehicle==multiplayer::noVehicle?std::optional<std::size_t>{}:p.vehicle,
                                        *scene.vehicles,in.camera,p.seat==multiplayer::noVehicleSeat?0:p.seat,p.vehicleClimb,p.driving,p.vehicleStrike);
                    if (in.driver.occupied()) {
                        in.cancelSignal();
                        in.suppressThrowUntilRelease |= in.throwHeld; in.throwPressed = false;
                    }
                    ownState=p; found=true;
                    if (arenaRecord && p.arena && p.health>0) {
                        try { arenaRecord->reached(p.arena->wave); }
                        catch (const std::exception& error) {
                            std::cerr << "Arena record: " << error.what() << '\n';
                            arenaRecord.reset();
                        }
                    }
                    bool inventoryIdle = !p.inventoryDragging && in.inventoryActions.empty() && p.resolved >= lastInventoryCommand;
#ifdef MP_GRAPHICS
                    inventoryIdle = inventoryIdle && (!in.hud || !in.hud->inventoryDragging());
#endif
                    if (inventory && inventoryIdle && p.inventoryState) {
                        bool layoutChanged = false;
                        if (!multiplayer::applyInventory(*inventory, scene.initialInventory, *p.inventoryState, &layoutChanged))
                            throw std::runtime_error("Invalid authoritative inventory");
                        multiplayer::applyGround(*scene.groundItems, scene.initialInventory, snapshot->groundItems);
                        multiplayer::applyCarriedWeapons(inventoryWeapons, *inventory, p);
#ifdef MP_GRAPHICS
                        in.actions = viewer::actionShortcuts(*inventory);
                        if (layoutChanged && in.hud) in.hud->refreshInventoryLayout();
#endif
                    } else if (inventory && !p.ammoQuantities.empty()) {
                        // IDs keep live quantities attached to the correct
                        // stacks while ownership changes await acknowledgement.
                        if (p.ammoItemIds.size() != p.ammoQuantities.size()) throw std::runtime_error("Invalid authoritative ammo IDs");
                        for (std::size_t index=0; index<p.ammoItemIds.size(); ++index) {
                            const auto& itemId=p.ammoItemIds[index];
                            if (inventory->owns(itemId) && !inventory->setQuantity(itemId,static_cast<int>(p.ammoQuantities[index])))
                                throw std::runtime_error("Invalid authoritative ammo quantity");
                        }
                    }
                    if (!ready) {
#ifdef MP_GRAPHICS
                        if (log) log->record("first player state tick=" + std::to_string(snapshot->tick));
#endif
                        in.slot = p.slot;
                        if (!options.explicitLook) in.camera.setOrientation(p.yaw, p.pitch);
                        if (options.raceMode && in.driver.occupied())
                            in.driver.toggleThirdPerson(*scene.vehicles, in.camera, *scene.collision);
                        std::cout << (link.recovering() ? "Resumed as player " : "Spawned as player ") << self << std::endl;
                    }
                    const auto& sleep = snapshot->sleepPlan;
                    if (sleep.wakeReason == viewer::SleepWakeReason::GuardSpotted && sleep.guardAlert.guard == self &&
                        facedGuardAlertAt != sleep.endedAt) {
                        const auto angles = viewer::sleepGuardLookAngles(prediction.eye(), sleep.guardAlert.target);
                        in.camera.setOrientation(angles.x, angles.y);
                        in.firstMouse = true;
                        facedGuardAlertAt = sleep.endedAt;
                    }
                    const auto correction = before - prediction.eye();
                    if (ready && walking && glm::length(correction) < 2) visualOffset += correction; else visualOffset = {};
                }
                if (!found) throw std::runtime_error("Server omitted local player state");
                link.receivedPlayerState();
            } else if (const auto* dogs = std::get_if<multiplayer::DogFrame>(&message)) {
                snapshots.pushDogs(*dogs,now);
            } else if (const auto* setups = std::get_if<multiplayer::ZombieSetups>(&message)) {
                // Bulk setup delivery can precede Welcome on the other lane.
                // The loaded scene is sufficient to validate and retain it.
                snapshots.pushSetups(scene, *setups);
                multiplayer::ZombieSetupAck ack;
                for (const auto& setup : setups->zombies) ack.zombies.push_back({setup.id, setup.version});
                if (!network.send(connection, ack, true)) link.interrupt("Cannot acknowledge zombie setup", now);
            } else if (const auto* pose = std::get_if<multiplayer::CorpsePose>(&message)) {
                snapshots.pushPose(scene, *pose, now, network.estimatedOneWaySeconds(connection));
                if (!network.send(connection, multiplayer::PoseAck{pose->id, pose->version}, true))
                    link.interrupt("Cannot acknowledge corpse pose", now);
            } else if (const auto* frame=std::get_if<multiplayer::BirdFrame>(&message)) {
                if (!self) throw std::runtime_error("Bird frame before welcome");
                if (birds.receive(*frame)) {
                    ++receivedBirdFrames;
                    if (frame->hasCheckpoint) birdCheckpointRequested=false;
                } else if (!birdCheckpointRequested) {
                    if (!network.send(connection,multiplayer::BirdResync{},true)) link.interrupt("Cannot request boid checkpoint", now);
                    birdCheckpointRequested=true;
                }
            } else if (const auto* status=std::get_if<multiplayer::MissionStatus>(&message)) {
                if (status->revision<missionStatus.revision) continue;
                if (status->buildings!=missionStatus.buildings) {
                    scene.floorplans->pinBuildings(status->buildings);
                    scene.floorplans->update({in.camera.position()});
                }
#ifdef MP_GRAPHICS
                if (graphics.window && status->operatorRevision!=missionStatus.operatorRevision) {
                    selection=characterSelection(characterProfilePath());
                    localAppearance=loadSavedCharacterAppearance(resourceRoot(),selection.profile,&characterName,&clothes);
                    localAppearanceBytes=std::make_shared<const std::vector<std::uint8_t>>(encodeCharacterAppearance(localAppearance));
                    appearanceUpload={};
                    appearanceUpload.push(0,localAppearanceBytes);
                    const auto outfit=clothes ? viewer::fitOutfit(*clothes) : viewer::playerOutfit();
                    graphics.weapon->setOutfit(outfit);
                    graphics.players->loadLocalRig(graphics.body.get(),outfit);
                }
                if (graphics.window && status->campaign && status->briefing && !missionStatus.briefing) {
                    for (const auto& member:status->members) if (member.id==self && member.dead) {
                        in.deathNotice=true;
                        in.wonBeforeDeath=missionStatus.victory || status->victory;
                    }
                }
#endif
                missionStatus=*status;
            } else throw std::runtime_error("Unexpected server message");
#ifdef MP_GRAPHICS
            if (link.handle() != c && reports) failure("reliable response failed");
#endif
        } catch (const std::exception& error) {
#ifdef MP_GRAPHICS
            failure(diagnostics::rejectedMessage(message.index(), error.what()));
#endif
            throw;
        }
#ifdef MP_GRAPHICS
        if (reports && link.welcomed()) log->outbox.pump(now, sendReport);
#endif
        if (link.recovering()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        const bool commandStall = prediction.outstanding() >= Prediction::commandLimit;
        if (now - lastSnapshot > (prediction.ready() ? 5 : 15) || (commandStall && now - lastCommandProgress > 5)) {
#ifdef MP_GRAPHICS
            failure(!prediction.ready() ? "initial state timeout" :
                now - lastSnapshot > 5 ? "snapshot timeout" : "command acknowledgement timeout");
#endif
            link.interrupt(!prediction.ready() ? "Could not join: server did not provide player state within 15 seconds" :
                now - lastSnapshot > 5 ? "Connection lost: server stopped responding (snapshot timeout)" :
                                         "Connection lost: server stopped responding (command acknowledgement timeout)", now);
            continue;
        }
        if (commandStall) {
            accumulator = 0;
            if (now - lastResend >= .1) {
                auto pending = prediction.commandsToSend();
                pending.snapshotTick = snapshots.latest().tick;
                pending.missionAttempt = missionAttempt;
                network.send(connection, pending, false);
                lastResend = now;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        if (waiting && feedback && graphics.window && prediction.ready()) graphics.bindInput(in);
#ifdef MP_GRAPHICS
        const bool waitingForMissionState=(!in.deathNotice && missionStatus.briefing) || snapshots.empty() ||
            (in.briefing && snapshots.latest().missionRevision<missionStatus.revision);
        if (graphics.window && in.briefing!=waitingForMissionState) {
            if (in.reporting()) reports->close();
            if (log) log->record(waitingForMissionState ? "briefing" : "mission entered");
            in.briefing=waitingForMissionState; in.firstMouse=true;
            if (in.briefing) {
                graphics.audio->setCarRadios({}, now);
                graphics.audio->setHorns({}); graphics.audio->setSprayers({});
            }
            in.leftHeld=in.rightHeld=in.leftPressed=in.rightPressed=false;
            in.throwHeld=in.throwPressed=false; in.drag={}; in.altHeld.fill(false);
            in.cancelSignal(); in.actionSelection.close(); in.cancelInteraction=true;
            in.inventoryActions.clear();
            graphics.hud->resetMissionInteraction();
            showHudScreen(graphics.window, in, viewer::HudScreen::Gameplay);
            in.capture=!in.briefing;
            graphics.bindInput(in);
        }
        if (graphics.window && !in.briefing) {
            if (in.deathNotice || (missionStatus.choosingVictory && !in.choosingVictory)) {
                if (in.hudScreen!=viewer::HudScreen::MissionMenu)
                    showHudScreen(graphics.window,in,viewer::HudScreen::MissionMenu);
            }
            in.choosingVictory=missionStatus.choosingVictory;
            if (std::exchange(in.dismissedVictory,false) && in.choosingVictory)
                network.send(connection,MissionControl{MissionAction::KeepPlaying,missionStatus.revision},true);
        } else in.choosingVictory=false;
#endif
        if (self) appearanceUpload.pump([&](auto chunk) {
            chunk.operatorRevision=missionStatus.operatorRevision;
            return network.send(connection,chunk,true);
        });
#ifdef MP_GRAPHICS
        if (graphics.voice) {
            const bool focused = glfwGetWindowAttrib(graphics.window, GLFW_FOCUSED) != 0;
            const auto packets = graphics.voice->update(graphics.preferences.audio.voice, now, self != 0,
                focused && !in.reporting(), in.talkHeld || in.mouseTalkHeld,
                in.hudScreen == viewer::HudScreen::Settings && graphics.hud->testingMicrophone());
            for (const auto& packet : packets) network.send(connection, packet, false);
        }
#endif
#ifdef MP_GRAPHICS
        int width = 0, height = 0;
        if (graphics.window && !in.minimized) glfwGetFramebufferSize(graphics.window, &width, &height);
        const bool drawFrame = width > 0 && height > 0;
        waitForTick = graphics.window && !drawFrame;
        if (waitForTick) {
            graphics.replay->pause();
            pauseTimings();
        }
        if (graphics.window && in.briefing && prediction.ready()) {
            pauseTimings();
            accumulator=0;
            if (now-lastBriefingHeartbeat>.1) {
                Commands heartbeat; heartbeat.snapshotTick=snapshots.latest().tick; heartbeat.missionAttempt=missionAttempt;
                network.send(connection,heartbeat,false); lastBriefingHeartbeat=now;
            }
            if (drawFrame) {
                graphics.renderer->frameQueue().waitForSlot();
                glBindFramebuffer(GL_FRAMEBUFFER,0); glViewport(0,0,width,height);
                glClearColor(.13f,.14f,.15f,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                graphics.briefing->draw(missionStatus,self,width,height);
                if (graphics.briefing->takeReport()) openReport();
                if (in.reporting()) reports->draw(width, height);
                graphics.renderer->frameQueue().markSubmitted();
                glfwSwapBuffers(graphics.window);
                if (missionStatus.revision && !showingBriefingTitle) {
                    glfwSetWindowTitle(graphics.window, "Godollo | Mission briefing");
                    showingBriefingTitle = true;
                }
            }
            if (const auto control=graphics.briefing->takeControl()) network.send(connection,*control,true);
            if (graphics.briefing->takeLeave()) in.leave=true;
            if (drawFrame) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        showingBriefingTitle = false;
#else
        (void)lastBriefingHeartbeat;
#endif
        if (prediction.ready()) {
            accumulator += dt;
#ifdef MP_GRAPHICS
            std::optional<multiplayer::FirearmShot> frameFirearmShot;
            std::vector<multiplayer::FirearmImpact> frameFirearmImpacts;
            // All catch-up commands for this rendered frame share its visible sight.
            const auto& controller = prediction.controller();
            const bool canAim = in.active() && in.capture && !in.driver.occupied() && !in.handling() &&
                !in.weaponSwitching && !in.inSleepSession && !controller.movementState().vault && ownState.health > 0;
            weaponAim.update(float(dt), canAim ? in.equippedSlot : viewer::handlingSlot,
                in.aiming(), in.weaponReloading, playerSpeed);
            firearmSight = weaponAim.sight(weaponDefinitions.equipped().config, playerSpeed,
                controller.movementState().posture, controller.config(), controller.exertion(),
                ownState.medical ? &*ownState.medical : nullptr, in.camera.viewMode() != viewer::Camera::ViewMode::original);
#endif
            while (accumulator >= 1.0 / 60 && prediction.outstanding() < Prediction::commandLimit) {
                float targetDistance = 2048;
#ifdef MP_GRAPHICS
                if (in.driver.occupied() && in.driver.thirdPerson() && graphics.renderer && (in.leftPressed || in.leftHeld)) {
                    if (const auto hit = graphics.renderer->traceZombieShot(in.camera.position(),in.camera.direction(),*scene.collision))
                        targetDistance = std::min(targetDistance,hit->distance);
                    if (const auto hit = graphics.renderer->traceDogShot(in.camera.position(),in.camera.direction(),*scene.collision))
                        targetDistance = std::min(targetDistance,hit->distance);
                }
#endif
                const auto firingCamera = in.driver.firingCamera(*scene.vehicles, in.camera, *scene.collision, targetDistance);
                auto nextCommand = command(in, graphics.window, options.bot, now, swayScale(), &firingCamera);
                const auto water = viewer::waterExposure(*scene.collision,
                    in.driver.occupied() ? in.driver.eyePosition(*scene.vehicles) : prediction.eye(),in.driver.car());
                if (water.submerged()) {
                    nextCommand.reload = false;
                    if (!nextCommand.objectHandling && !nextCommand.crafting && nextCommand.slot != viewer::handlingSlot &&
                        !viewer::directionalMeleeSlot(in.equippedSlot) && in.equippedSlot != viewer::punchSlot) {
                        in.suppressLeftUntilRelease |= in.leftHeld;
                        in.suppressRightUntilRelease |= in.rightHeld;
                        nextCommand.left = nextCommand.right = false;
                    }
                }
                if (!prediction.controller().grounded() || prediction.controller().stance() == viewer::PlayerStance::Prone)
                    nextCommand.guard = false;
#ifdef MP_GRAPHICS
                if (ownState.physical || (!in.driver.occupied() && nextCommand.movement.curl) ||
                    prediction.controller().movementState().vault) {
                    nextCommand.cancelInteraction = true;
                    nextCommand.reload = false;
                    in.suppressLeftUntilRelease |= in.leftHeld;
                    in.suppressRightUntilRelease |= in.rightHeld;
                    nextCommand.left = nextCommand.right = false;
                }
#endif
                if (ownState.arena) constrainArenaCommand(nextCommand,ownState.health>0 && !ownState.arena->finished);
                if (nextCommand.crafting && !in.crafting()) in.craftingExitSequence = prediction.nextSequence();
                const bool directional = viewer::directionalMeleeSlot(in.equippedSlot);
                float craftedCost = 0;
                const auto confirmedSwing = viewer::advanceMeleePose(ownState.sword, now - ownStateReceivedAt, ownState.sword.playbackRate);
                const auto movementSwing = !localMeleeCommand ? confirmedSwing : in.sword.pose(now);
                // The server moves before starting this command's new cut.
                // Keep this derived value in the pending input for reconciliation;
                // the wire omits it and the server computes its own value.
                nextCommand.movement.swingMovementScale = in.weaponSwitching || in.weaponReloading || in.driver.occupied() ?
                    1.f : weaponDefinitions.swingMovementScale(movementSwing);
                if (nextCommand.right && in.equippedSlot < 3 && !nextCommand.objectHandling && !nextCommand.crafting) {
                    nextCommand.movement.run = false;
                    nextCommand.movement.swingMovementScale = viewer::aimingMovementScale;
                }
                in.sword.trigger(directional && nextCommand.slot == in.equippedSlot &&
                    nextCommand.left && !nextCommand.objectHandling && !nextCommand.crafting);
                const bool predictingMelee = localMeleeCommand || confirmedSwing.elapsed < 0;
                if (directional && !predictingMelee && nextCommand.right) in.suppressRightUntilRelease |= in.rightHeld;
                in.sword.thrust(directional && nextCommand.slot == in.equippedSlot &&
                    nextCommand.right && predictingMelee && !nextCommand.objectHandling && !nextCommand.crafting,
                    viewer::isKnife(weaponDefinitions.meleeItem()));
                if (!directional || nextCommand.slot != in.equippedSlot || nextCommand.cancelInteraction ||
                    nextCommand.objectHandling || nextCommand.crafting || nextCommand.reload ||
                    in.weaponSwitching || in.weaponReloading || in.driver.occupied()) {
                    in.sword.cancel(); localMeleeCommand = prediction.nextSequence();
                } else if (localMeleeCommand || confirmedSwing.elapsed < 0) {
                    in.sword.drag(nextCommand.drag);
                    if (in.equippedSlot == viewer::craftedSlot) {
                        craftedCost = weaponDefinitions.updateCraftedAttack(in.sword, now, water.meleeSpeed(),
                            prediction.controller().exertion(), std::uint32_t(prediction.nextSequence()));
                        if (craftedCost > 0) localMeleeCommand = prediction.nextSequence();
                    } else if (in.sword.update(now,water.meleeSpeed())) localMeleeCommand = prediction.nextSequence();
                }
#ifdef MP_GRAPHICS
                const auto& equipped = weaponDefinitions.equipped();
                if (nextCommand.slot == in.equippedSlot && in.equippedSlot < 3)
                    nextCommand.firearm = firearmSight.pose;
                if (graphics.renderer && nextCommand.left && !nextCommand.objectHandling && nextCommand.slot != viewer::handlingSlot && !nextCommand.reload &&
                    in.equippedSlot < 4 && !equipped.config.grenade && !equipped.config.melee) {
                    auto aim = firingCamera;
                    aim.setOrientation(nextCommand.movement.yawDegrees, nextCommand.pitch);
                    // The renderer retains its last displayed transforms/frames,
                    // even when newly received state has already moved replicas.
                    if (!frameFirearmShot)
                        frameFirearmShot = reportFirearmHits(static_cast<std::uint8_t>(in.equippedSlot),
                            equipped.config, aim.position(), aim.direction(), [&](glm::vec3 origin, glm::vec3 direction) {
                                return graphics.renderer->traceZombieShot(origin, direction, *scene.collision);
                            }, &frameFirearmImpacts, [&](glm::vec3 origin, glm::vec3 direction) {
                                return graphics.renderer->traceDogShot(origin,direction,*scene.collision);
                            }, firearmSight.shotOffset(aim, in.shotInaccuracy.sample(firearmSight.spread)));
                    frameFirearmShot->scope=std::uint8_t(aim.viewMode());
                    nextCommand.firearmShot = frameFirearmShot;
                }
                // Predict presentation before enqueueing so its mist marker is
                // retained in the same numbered command and all retransmits.
                nextCommand.sequence = prediction.nextSequence();
                localPunch.advance(nextCommand, now, prediction.eye(), *scene.collision);
                if (std::exchange(in.slotRequestQueued, false)) in.slotRequest = nextCommand.sequence;
                multiplayer::WeaponFeedback feedback;
                if (inventory) {
                    feedback = graphics.weaponFeedback.advance(nextCommand, now, weaponDefinitions, *inventory);
                    if (feedback.firearmSlot) {
                        const auto slot = *feedback.firearmSlot;
                        if (nextCommand.firearmShot) {
                            auto aim=firingCamera;
                            aim.setOrientation(nextCommand.movement.yawDegrees,nextCommand.pitch);
                            const auto& shot=*nextCommand.firearmShot;
                            const auto pellets=viewer::weaponShotDirections(equipped.config,
                                viewer::inaccurateShotDirection(aim.direction(),shot.aimOffsetDegrees));
                            tracePelletImpacts(*scene.collision,aim.position(),pellets,shot,{},
                                [&](viewer::BuildingHit hit) {
                                    snapshots.bulletHoles().previews.push_back({hit,nextCommand.sequence});
                                });
                        }
                        // The hit trace above used the displayed pre-shot aim.
                        // Recoil now changes presentation and the actual muzzle
                        // sent to observers, without changing that shot's ray.
                        in.weaponMotion.fire(slot, now);
                        graphics.muzzleSlot = slot;
                        graphics.muzzleModelPosition = weaponDefinitions.state(slot).config.muzzlePosition;
                        graphics.muzzleFlash.fire(now, {});
                    }
                    if (nextCommand.firearmShot && graphics.weapon) {
                        const auto slot = nextCommand.firearmShot->slot;
                        const auto eye = in.weaponMotion.aimCamera(firingCamera, slot, now, !in.driver.occupied(), swayScale());
                        nextCommand.firearmShot->muzzlePosition = glm::vec3(glm::inverse(eye.view()) *
                            glm::vec4(graphics.weapon->muzzlePosition(slot, weaponDefinitions.state(slot).config.muzzlePosition,
                                in.weaponMotion.pose(slot, now, false, firearmSight.pose)), 1));
                    }
                    if (feedback.firearmSlot && nextCommand.firearmShot && !frameFirearmImpacts.empty()) {
                        for (const auto& impact : frameFirearmImpacts)
                            graphics.localBloodMist.emit(impact.position, impact.size, now);
                        nextCommand.firearmShot->predictedMist = true;
                    }
                }
                const viewer::UndergrowthMotion shrubBefore{controller.feet(), controller.bodyHeight(),
                    controller.config().radius, controller.grounded(), false};
#endif
                scene.floorplans->update({prediction.eye()});
                const auto previousFeet = prediction.controller().feet();
                const auto predicted = prediction.advance(nextCommand, *scene.collision, craftedCost);
                const auto movement = prediction.controller().feet() - previousFeet;
                playerSpeed = glm::length(glm::vec2(movement.x, movement.z)) / multiplayer::tickSeconds;
                if (!predicted.inventoryActions.empty()) lastInventoryCommand = predicted.sequence;
                for (const auto& action : predicted.inventoryActions)
                    if (action.kind == viewer::InventoryDragActionKind::PickUpBackpack ||
                        action.kind == viewer::InventoryDragActionKind::EquipGround ||
                        action.kind == viewer::InventoryDragActionKind::DiscardEquipped)
                        in.groundSlotRequest = {{predicted.sequence, predicted.slot}};
#ifdef MP_GRAPHICS
                if (graphics.renderer && inventory)
                    spray.advance(predicted,ownState,*inventory,*scene.collision,prediction.eye());
                graphics.speedMetersPerSecond = playerSpeed;
                if (graphics.renderer && !in.driver.occupied())
                    for (const auto& noise : controller.noises())
                        if (noise.kind == viewer::NoiseEvent::Kind::splash)
                            graphics.renderer->splash(noise.position, now, noise.decibels > 60 ? 1.5f : 1.f);
                // Fresh prediction only: reconciliation replays must stay silent.
                if (graphics.audio) {
                    const bool running = nextCommand.movement.run && controller.stance() == viewer::PlayerStance::Standing;
                    graphics.audio->playWeapon(feedback.sounds);
                    if (!in.driver.occupied()) {
                        graphics.audio->localMovement(controller, shrubBefore, scene.undergrowth, running, self);
                        auto soundCamera = in.camera;
                        soundCamera.setPosition(controller.eyePosition());
                        graphics.audio->localDoor(predicted, soundCamera, scene);
                    }
                }
#endif
                auto outgoing = prediction.commandsToSend(); outgoing.snapshotTick = snapshots.latest().tick;
                multiplayer::ReplicationView view;
                view.eye = prediction.eye();
                view.yaw = nextCommand.movement.yawDegrees;
                view.pitch = nextCommand.pitch;
                // Send the unscoped eyesight limit; server interest selection
                // already scales it using this view's actual field of view.
                view.maxDistance = viewer::eyesightRenderSettings(ownState.attributes, std::sqrt(3.f)).invisibleDistance;
#ifdef MP_GRAPHICS
                if (graphics.window) {
                    const auto camera = in.weaponMotion.aimCamera(in.camera, in.equippedSlot, now,
                        !in.driver.occupied() && !in.handling(), swayScale());
                    // Keep the same replication view while the window has no drawable surface.
                    const auto renderSize = graphics.settings->renderSize();
                    view.aspect = std::clamp(float(renderSize.x) / float(renderSize.y), .2f, 8.f);
                    view.verticalFov = glm::degrees(2.f * std::atan(1.f / camera.projection(view.aspect)[1][1]));
                    view.eye = camera.position();
                    view.yaw = camera.yawDegrees();
                    view.pitch = camera.pitchDegrees();
                }
#endif
                outgoing.view = view;
                outgoing.missionAttempt=missionAttempt;
                network.send(connection, outgoing, false);
                accumulator -= 1.0 / 60;
            }
        }
        if (auto* windows=scene.collision->windows()) {
            const auto eye=prediction.ready()?prediction.eye():scene.spawnEye;
            windows->setObservers({{eye,in.camera.projection(1)[1][1]}});
        }
        scene.floorplans->update({prediction.ready() ? prediction.eye() : scene.spawnEye});
        snapshots.apply(scene, now);
#ifdef MP_GRAPHICS
        if (graphics.window && !snapshots.empty()) {
            // Shots share one event decision for sound, remote recoil and flash.
            // Check every frame so an event held for buffered playback can become
            // due even when no newer network snapshot arrives.
            std::vector<multiplayer::SoundEvent> shots;
            const auto cues = graphics.remoteEvents.receive(snapshots.latest(), self, &shots,
                                                            snapshots.animationSeconds());
            graphics.audio->queueRemote(cues);
            for (const auto& cue : cues)
                if (cue.effect == viewer::AudioEffect::splash) graphics.renderer->splash(cue.position, now);
            graphics.players->receiveShots(shots, snapshots.players(), snapshots.animationSeconds());
            if (drawFrame)
                graphics.players->updateLocomotion(snapshots.players(), self, snapshots.playerSeconds(), *scene.collision,
                    {scene.vehicles.get(), scene.boxes.get(), scene.groundItems.get(), &scene.floorplans->stairs(),
                     snapshots.animationSeconds()});
        }
#endif
        visualOffset *= static_cast<float>(std::exp(-15 * dt));
        if (prediction.ready()) {
            if (in.toggleDrivingCamera) {
                in.driver.toggleThirdPerson(*scene.vehicles, in.camera, *scene.collision);
                in.toggleDrivingCamera = false;
            }
            in.camera.setRollDegrees(8.f * prediction.controller().lean());
            if (in.driver.occupied()) {
                in.driver.predictClimb(static_cast<float>(dt));
                in.driver.setLean(in.driver.busy() || in.driver.seat()==viewer::vehicleTrunk ? 0.f : prediction.controller().lean());
                in.driver.updateCamera(*scene.vehicles, in.camera, *scene.collision);
            }
            else in.camera.setPosition(prediction.presentedEye(static_cast<float>(accumulator * 60)) + visualOffset);
        }
        if (options.bot) in.camera.setOrientation(0, 0);
#ifdef MP_GRAPHICS
        if (graphics.window && (!feedback || prediction.ready())) {
            const double worldSeconds = snapshots.worldSeconds();
            auto lighting = viewer::dayNightLighting(scene.dayNight.hourAt(worldSeconds));
            if (lighting.sun.direction.y < 0) lighting.moonPhase = scene.dayNight.moonPhaseAt(worldSeconds);
            const auto weather = graphics.weather.at(worldSeconds);
            weather.applyLighting(lighting, worldSeconds, options.lightning);
            graphics.renderer->setWeather(weather, worldSeconds);
            if (graphics.weather.changing) {
                graphics.renderer->setAtmosphere(weather.atmosphere(graphics.atmosphere));
                graphics.audio->setWeather(weather);
            }
            if (lighting.lightning.brightness > 0) graphics.audio->lightning(lighting.lightning);
            viewer::applyMoonlight(lighting, weather, worldSeconds);
            const auto listener = in.driver.occupied() ? in.driver.eyePosition(*scene.vehicles) : prediction.eye();
            graphics.audio->setUnderwater(viewer::waterExposure(*scene.collision,listener,in.driver.car()).submerged());
            const auto radio = ownState.health > 0 && !in.inSleepSession
                ? viewer::carRadioMix(*scene.vehicles, in.camera.position(), in.driver.cabinCar(), graphics.audio->enabled())
                : viewer::CarRadioMix{};
            graphics.audio->setCarRadios(radio, snapshots.estimatedServerSeconds(now));
            if (graphics.audio->enabled()) {
                graphics.audio->setHorns(scene.vehicles->hornMix(in.camera.position()));
                std::vector<viewer::AudioEmitter> sprayers;
                if (spray.active) sprayers.push_back({self,listener});
                if (!snapshots.empty()) {
                    for (const auto& p:snapshots.latest().players) if (p.id!=self && p.spraying)
                        sprayers.push_back({p.id,p.movement.feet+glm::vec3(0,1.3f,0)});
                }
                graphics.audio->setSprayers(sprayers);
            }
            graphics.audio->update(in.camera, scene, snapshots, self, static_cast<float>(dt), now);
            auto viewCamera = in.combatCamera.camera(in.weaponMotion.aimCamera(in.camera, in.equippedSlot, now,
                !in.driver.occupied() && !in.handling(), swayScale()), now);
            std::optional<viewer::PhysicalPlayerPose> physical;
            if (ownState.physical) {
                physical = previousPhysical ? viewer::interpolatePhysicalPose(*previousPhysical,*ownState.physical,
                    float(std::clamp((now - ownStateReceivedAt)/physicalInterval,0.,1.))) : *ownState.physical;
                physical->applyCamera(viewCamera);
            }
            viewer::BirdAlert birdAlert;
            if (birds.ready() && prediction.ready() && !in.driver.occupied() && ownState.health > 0) {
                const auto& player = prediction.controller();
                birdAlert = birdFeedback.update(birds.simulation().state(), self, player.feet(),
                    viewCamera.direction(), player.bodyHeight());
                graphics.audio->bird(birdAlert);
            }
            if (drawFrame) {
                const auto renderSize = graphics.settings->renderSize();
                const int renderWidth = renderSize.x, renderHeight = renderSize.y;
                const float renderAspect = float(renderWidth) / renderHeight;
                auto& renderer = *graphics.renderer;
                const auto queueStart = Clock::now();
                renderer.frameQueue().waitForSlot();
                const auto preparationStart = Clock::now();
                renderer.setPlayerAttributes(ownState.attributes);
                graphics.birds->setPlayerAttributes(ownState.attributes);
                renderer.setFlashlight(in.flashlight);
                renderer.setRemoteFlashlights(multiplayer::remoteFlashlights(snapshots.players(), self));
                renderer.setLocalBloodMist(graphics.localBloodMist.sample(now, &scene.collision->water()));
                renderer.setBloodEffectSeconds(now);
                renderer.setWaterEffects(scene.collision->water(), now);
                renderer.setFireEffects(snapshots.fireEffects(),now);
                renderer.setSprayPaint(*scene.collision,snapshots.paint(),&spray.strokes);
                renderer.updateGrenades(snapshots.grenades());
                renderer.updateVegetationBlasts(snapshots.explosions(now));
                auto pointLights = snapshots.explosionLights(now);
                const bool handsVisible = !physical && prediction.ready() && !in.inSleepSession && !in.weaponSwitching &&
                    viewCamera.viewMode() == viewer::Camera::ViewMode::original && ownState.health > 0;
                const auto movement = prediction.controller().movementState();
                const bool showHandling = handsVisible && in.handling() && !in.driver.occupied() && !movement.vault;
                const auto contacts = showHandling ? viewer::handlingContacts(
                    ownState.grip, viewCamera, *scene.boxes, *scene.groundItems) : viewer::HandContacts{};
                bool showWeapon = handsVisible && !contacts.right &&
                    in.equippedSlot != viewer::handlingSlot && !viewer::unarmedSlot(in.equippedSlot) &&
                    (!in.driver.occupied() || (!in.driver.busy() && !in.driver.thirdPerson() && in.seatedFirearm)) &&
                    viewer::weaponViewVisible(weaponDefinitions.equipped().config, ownState.loaded, ownState.weaponCoolingDown);
                auto heldMotion=(ownState.slot==viewer::axeSlot || ownState.slot==viewer::craftedSlot ||
                    (ownState.slot==viewer::swordSlot && ownState.sword.attack==viewer::MeleeAttack::Thrust)) && !in.temporaryHandling() ?
                    viewer::swordMotion(viewer::advanceMeleePose(ownState.sword,now-ownStateReceivedAt,ownState.sword.playbackRate),
                        viewer::meleeGuard(ownState.slot,weaponDefinitions.meleeItem())) :
                    ownState.slot==viewer::swordSlot && !in.temporaryHandling() ? viewer::swordMotion(in.sword.pose(now)) :
                    in.weaponMotion.pose(ownState.slot,now,in.temporaryHandling(),firearmSight.pose);
                if (showWeapon && movement.vault) showWeapon = heldMotion.lowerForTraversal(movement.vault->progress);
                const auto escape = in.driver.traversalPose(*scene.vehicles);
                if (physical) graphics.body->updatePhysical(viewer::physicalPalette(physical->parts));
                else graphics.body->updateTraversal(escape ? *escape : movement,
                    {*scene.collision, &scene.floorplans->stairs()}, float(dt), viewCamera.position(),
                    handsVisible && !showWeapon && (escape || (!in.driver.occupied() &&
                    (movement.vault || (!in.handling() && viewer::unarmedSlot(in.equippedSlot))))),
                    ownState.kick.advanced(now - ownStateReceivedAt));
                const auto* localTorch=inventory && !movement.vault && !in.driver.occupied() && !in.weaponSwitching && !contacts.right ?
                    viewer::equippedTorchItem(ownState.slot < viewer::weaponIds.size() ? inventoryWeapons : weaponDefinitions,
                                              *inventory) : nullptr;
                renderer.setFlashlight(in.flashlight && !localTorch);
                const bool heldLight = !in.driver.occupied() && (in.flashlight || localTorch);
                if (!in.inSleepSession)
                    graphics.darkAdaptation.apply(lighting, static_cast<float>(dt), heldLight, viewCamera.position(), pointLights);
                if (showWeapon && ownState.slot == viewer::swordSlot)
                    pointLights.push_back(graphics.weapon->swordLight(heldMotion, glm::inverse(viewCamera.view())));
                auto remoteEffects = graphics.players->weaponEffects(snapshots.players(), self, snapshots.animationSeconds());
                pointLights.insert(pointLights.end(), remoteEffects.lights.begin(), remoteEffects.lights.end());
                auto& flames = remoteEffects.flames;
                renderer.setTorchFlames(flames,now);
                const auto heldFlames=graphics.weapon->torchFlames(ownState.slot,localTorch,heldMotion,glm::inverse(viewCamera.view()));
                flames.insert(flames.begin(),heldFlames.begin(),heldFlames.end());
                const auto torchLights=viewer::torchLights(flames,now);
                pointLights.insert(pointLights.end(),torchLights.begin(),torchLights.end());
                renderer.setExplosionLights(pointLights);
                auto flash = graphics.muzzleFlash.light(now);
                flash.position = graphics.weapon->muzzlePosition(graphics.muzzleSlot, graphics.muzzleModelPosition,
                    graphics.muzzleSlot == ownState.slot ? heldMotion : in.weaponMotion.pose(graphics.muzzleSlot, now));
                renderer.setMuzzleFlash(flash.transformed(glm::inverse(in.driver.occupied() ?
                    in.driver.firingCamera(*scene.vehicles, in.camera, *scene.collision).view() : viewCamera.view())));
                renderer.resize(renderWidth, renderHeight); renderer.updateDoors(*scene.doors); renderer.updateBoxes(*scene.boxes);
                renderer.updateVehicles(*scene.vehicles, in.driver.car(),
                    multiplayer::remoteHeadlightVehicles(snapshots.players(), self), in.driver.thirdPerson());
                renderer.setCabinWaterDepth(in.driver.cameraWaterDepth(*scene.vehicles));
                const auto dayNightTint = viewer::dayNightDisplayTint(lighting);
                graphics.weapon->setLighting(lighting, viewCamera);
                renderer.setDayNightLighting(lighting);
                if (!in.inSleepSession) renderer.updateZombies(scene.zombies);
                viewer::PlayerBodyPose ownBody;
                if (prediction.ready() && !in.driver.occupied() && !in.handling() && !in.inSleepSession &&
                    !prediction.controller().movementState().vault && in.slot == viewer::punchSlot && ownState.slot == viewer::punchSlot)
                    ownBody = localPunch.sample(now, in.camera.position());
                graphics.body->capturePose(ownBody,static_cast<float>(dt));
                const auto timingFrame = graphics.gpuTimer->begin();
                const auto renderStart = Clock::now();
                renderer.updateFloorplans(*scene.floorplans);
                renderer.updateWindows(*scene.collision,snapshots.animationSeconds());
                const auto& birdPoses = birds.sample(snapshots.animationSeconds());
                if (in.inSleepSession) renderer.renderBlack();
                else renderer.render(viewCamera, snapshots.animationSeconds(), [&] {
                    graphics.players->draw(viewCamera, snapshots.players(), self, renderWidth, renderHeight,
                                           snapshots.animationSeconds(), dayNightTint, renderer.streetlightFrame(),snapshots.fallen());
                    if (showHandling)
                        graphics.weapon->drawHandling(viewCamera,renderAspect,contacts,showWeapon);
                    if (in.driver.occupied() && handsVisible && !showWeapon)
                        graphics.body->drawDriver(in.driver,*scene.vehicles,renderer.drivingSeat(),viewCamera,
                                                  renderWidth,renderHeight,renderer.streetlightFrame(),dayNightTint);
                    else
                        graphics.body->drawPose(ownBody, viewCamera.projection(renderAspect) * viewCamera.view(),
                                                renderWidth, renderHeight, 0, renderer.streetlightFrame(), viewCamera.direction(), dayNightTint);
                    const auto cameraAtmosphere = renderer.cameraAtmosphere();
                    graphics.birds->draw(viewCamera,renderAspect,snapshots.animationSeconds(),birdPoses,
                                         dayNightTint, &cameraAtmosphere);
                }, std::nullopt, [&](const glm::mat4& light) {
                    graphics.birds->drawDiveShadows(light, snapshots.animationSeconds(),
                                                    birdPoses, birds.simulation().state());
                });
                if (showWeapon)
                    graphics.weapon->draw(ownState.slot, renderWidth, renderHeight, flash,
                                          heldMotion,localTorch ? localTorch : weaponDefinitions.craftedItem(),now,
                                          glm::vec3(viewCamera.view()*glm::vec4(0,1,0,0)),
                                          showHandling ? viewer::WeaponHold::Lowered : viewer::WeaponHold::Equipped);
                if (!in.inSleepSession)
                    renderer.applyTunnelVision(ownState.medical ? ownState.medical->bloodLoss() : 0.f);
                const auto overlayViewport = renderer.beginOverlay(width, height);
                const bool aimAtGlass = in.driver.occupied() && !in.driver.thirdPerson() &&
                    !in.driver.driving() && !in.driver.busy() && in.driver.seat() != viewer::vehicleTrunk;
                std::optional<viewer::replay::Reticle> sight;
                if (!in.inSleepSession && !in.handPointer() && (!in.driver.occupied() || in.seatedFirearm || aimAtGlass) &&
                    in.hudScreen != viewer::HudScreen::Crafting)
                    sight = viewer::replay::Reticle{in.camera.viewMode(),
                        viewer::inaccuracyCrosshairRadius(firearmSight.spread, viewCamera.projection(renderAspect)[1][1]),
                        firearmSight.pose.slope * viewCamera.projection(renderAspect)[1][1]};
                graphics.replay->begin(renderer.sceneColorTexture(), overlayViewport, sight);
                viewer::HudState hudState;
                hudState.seconds = now;
                hudState.gameSeconds = snapshots.animationSeconds();
                hudState.calendarOffsetSeconds = worldSeconds - hudState.gameSeconds;
                hudState.dayNight = scene.dayNight;
                hudState.localPlayer = self;
                hudState.voiceChat = self != 0 && voiceRoster.players.size() > 1;
                hudState.voice = graphics.voice->status();
                for (const auto speaker : graphics.voice->speakers(now)) {
                    const auto found = std::find_if(voiceRoster.players.begin(), voiceRoster.players.end(),
                        [&](const auto& player) { return player.player == speaker; });
                    if (found != voiceRoster.players.end()) hudState.voiceSpeakers.push_back(found->name);
                }
                if (!snapshots.empty()) hudState.sleepPlan = snapshots.latest().sleepPlan;
                hudState.screen = in.hudScreen;
                hudState.feet = prediction.controller().feet();
                hudState.forward = in.camera.direction();
                hudState.position = in.driver.occupied() ? in.driver.eyePosition(*scene.vehicles) : in.camera.position();
                hudState.yawDegrees = viewCamera.yawDegrees();
                hudState.vehicleMapHeading = in.driver.mapHeading();
                hudState.carRadio = radio.cabinPower;
                hudState.showLocalMapPlayer = prediction.ready();
                hudState.raceCheckpoints.assign(options.raceCheckpoints.begin(), options.raceCheckpoints.end());
                if (!snapshots.empty()) hudState.mapMarks = snapshots.latest().mapMarks;
                for (const auto& player : snapshots.players()) {
                    if (player.id == self) continue;
                    const auto position = player.movement.feet;
                    hudState.mapPlayers.push_back({{position.x, position.z}, player.yaw,
                        "PLAYER " + std::to_string(player.id), false});
                }
                hudState.movement = physical ? "FALLEN" : in.driver.occupied() && prediction.controller().water().breath == viewer::PlayerWater::fullBreath ?
                    in.driver.status() :
                    viewer::movementStatus(prediction.controller());
                hudState.mode = in.handling() ? "OBJECT HANDLING" : in.equippedSlot >= viewer::punchSlot && !viewer::spraySlot(in.equippedSlot) ? "SKILL" : "ITEM";
                if (const auto car = in.driver.car()) {
                    const auto velocity = scene.vehicles->velocity(*car);
                    hudState.speedMetersPerSecond = glm::length(glm::vec2(velocity.x, velocity.z));
                } else hudState.speedMetersPerSecond = graphics.speedMetersPerSecond;
                if (in.showHandIcon()) hudState.freehandPointer = in.cursorFraction;
                hudState.mouseCaptured = in.active() && in.capture && !in.freehandCursor();
                hudState.objectHandling = in.handling() && !in.driver.occupied();
                hudState.handInventoryActive = ownState.handInventoryActive;
                hudState.handAccessRemaining = ownState.handAccessRemaining;
                hudState.handStoreRejections = ownState.handStoreRejections;
                hudState.selectionSlot = in.actionSelection.selected();
                hudState.commandWheelOpen = in.wheelOpen;
                hudState.commandWheelOffset = in.wheelOffset;
                if (!snapshots.empty()) {
                    const float scale = std::min(float(width) / 1280, float(height) / 720);
                    const auto matrix = viewCamera.projection(renderAspect) * viewCamera.view();
                    for (const auto& signal : snapshots.latest().signals) {
                        const auto placement = multiplayer::signalPlacement(viewCamera, signal.position + glm::vec3(0, 1, 0),
                            overlayViewport.width, overlayViewport.height, 56 * scale);
                        const auto clip = matrix * glm::vec4(placement.position, 1);
                        const glm::vec2 point{clip.x / clip.w * .5f + .5f, .5f - clip.y / clip.w * .5f};
                        hudState.signals.push_back({signal.kind,
                            {(overlayViewport.x + point.x * overlayViewport.width) / width,
                             (overlayViewport.y + point.y * overlayViewport.height) / height}, placement.atEdge});
                    }
                }
                hudState.weaponSwitchRemaining = ownState.weaponSwitchRemaining;
                hudState.weaponSwitchDuration = ownState.weaponSwitchDuration;
                hudState.reloadRemaining = ownState.reloadRemaining;
                hudState.reloadDuration = ownState.reloadDuration;
                if (prediction.ready()) {
                    hudState.health = ownState.health;
                    if (in.hudScreen == viewer::HudScreen::Health || in.deathNotice ||
                        (in.hudScreen == viewer::HudScreen::Gameplay && !hudState.mouseCaptured))
                        hudState.medical = ownState.medical;
                    hudState.stamina = prediction.controller().exertion().stamina;
                    hudState.strain = prediction.controller().exertion().strain;
                    hudState.lastDamageSeconds = lastDamageSeconds;
                    hudState.equipment = weaponDefinitions.equipped().config.name;
                    if (viewer::spraySlot(ownState.slot) && inventory)
                        if (const auto* can=inventory->find(ownState.equippedItem))
                            hudState.equipment=viewer::sprayLabel(*can);
                    hudState.slot = ownState.slot;
                    if (ownState.slot < viewer::weaponIds.size()) {
                        hudState.loaded = static_cast<int>(ownState.loaded);
                        hudState.reserve = static_cast<int>(ownState.reserve);
                    }
                }
                if (missionStatus.campaign && scene.campaignMode) {
                    hudState.mode="CAMPAIGN";
                    hudState.missionObjective=missionStatus.objective;
                    hudState.missionHint=missionStatus.hint;
                    hudState.missionName=missionStatus.missionName;
                    hudState.missionMode=viewer::MissionMenuMode::Campaign;
                    hudState.canSaveAndExit=self && self==missionStatus.owner;
                    hudState.missionNotice="Retreat sends you to briefing. If everyone retreats, the team retries from the mission start.";
                    if (missionStatus.victory) {
                        hudState.missionMode=viewer::MissionMenuMode::Victory;
                        // Deployed players still see the mission they won while others brief for the next one.
                        if (missionStatus.completed<campaignMissionCount)
                            hudState.missionDebriefing=campaignConfig().missions[missionStatus.completed].debriefing;
                        hudState.missionHint="Esc  /  Accept victory";
                        hudState.missionNotice="Accept victory to return to briefing. Stay in the field and all loot, injuries and deaths still count.";
                        if (missionStatus.recallSeconds) {
                            const auto seconds=missionStatus.recallSeconds;
                            const auto countdown="Returning to briefing in 0"+std::to_string(seconds/60)+
                                (seconds%60<10?":0":":")+std::to_string(seconds%60);
                            hudState.missionHint=countdown+"  /  Esc to accept now";
                            hudState.missionNotice=countdown+". Accept victory to return now.";
                        }
                    }
                    if (in.deathNotice) {
                        hudState.missionMode=viewer::MissionMenuMode::Death;
                        for (const auto& member:missionStatus.members) if (member.id==self) hudState.missionName=member.name;
                        hudState.missionNotice=in.wonBeforeDeath?"Victory stands. Your equipment was left where you fell. Choose another operator in briefing.":
                            "Mission on hold. Your equipment was left where you fell. Choose another operator to retry.";
                    }
                    if (in.hudScreen==viewer::HudScreen::Map) {
                        hudState.mapObjectives=missionStatus.locations;
                        if (missionStatus.completed==1 || missionStatus.completed==2) {
                            const auto& road=missionStatus.completed==1 ? campaignConfig().road : campaignConfig().basilicaRoad;
                            hudState.mapRoute.assign(road.begin(),road.end());
                        }
                    }
                }
                if (ownState.race) {
                    hudState.equipment = raceProgressLabel(*ownState.race);
                    hudState.mode = "RACING";
                    hudState.prompt = in.driver.occupied() ? in.driver.exitPrompt(*scene.vehicles,in.camera,*scene.collision) :
                        "Return to your race car to continue";
                }
                else if (ownState.arena) {
                    hudState.equipment = multiplayer::arenaProgressLabel(*ownState.arena,arenaRecord ? arenaRecord->best() : 0);
                    hudState.mode = "ARENA";
                    hudState.prompt = ownState.arena->finished ? "Run ended / Esc: mission menu" :
                        ownState.health<=0 ? "You are down / Team still fighting / Esc: mission menu" : "Reference axe / Left-drag: chop / Right click: thrust";
                }
                else if (in.driver.occupied()) hudState.prompt = in.driver.exitPrompt(*scene.vehicles,in.camera,*scene.collision);
                else hudState.prompt = viewer::ContextAction::prompt(in.camera,*scene.doors,*scene.collision,
                    glfwGetKey(graphics.window,GLFW_KEY_LEFT_CONTROL)==GLFW_PRESS ||
                    glfwGetKey(graphics.window,GLFW_KEY_RIGHT_CONTROL)==GLFW_PRESS,
                    [&](std::size_t car, std::size_t seat) {
                        for (const auto& other : snapshots.latest().players)
                            if (other.vehicle==car && other.seat==seat) return false;
                        return true;
                    });
                if (hudState.prompt.empty() && in.handling())
                    hudState.prompt = "Hold left: drag; right-drag: rotate; F: throw; G: pick up; H: equip";
                hudState.birdWarning = birdAlert.warning;
                if (hudState.prompt.empty() && ownState.slot == viewer::punchSlot && !in.handling())
                    hudState.prompt = viewer::punchStatus(ownState.melee.guard,ownState.movement.exertion.stamina);
                if (hudState.prompt.empty() && ownState.slot == viewer::kickSlot && !in.handling())
                    hudState.prompt = viewer::kickPrompt(movement, ownState.weaponCoolingDown);
                if (hudState.prompt.empty() && viewer::directionalMeleeSlot(ownState.slot))
                    hudState.prompt = "Left click + drag: swing / Right click: thrust";
                if (now - lastSnapshot > 1 || (prediction.outstanding() && now - lastCommandProgress > 1))
                    hudState.prompt = "Connection interrupted";
                hudState.reportsEnabled = bool(reports);
                graphics.replay->drawHud(hudState, width, height);
                if (const auto mark = graphics.hud->takeMapMarkRemoval()) in.removeMapMark = *mark;
                if (const auto action = graphics.hud->takeMissionMenuAction()) {
                    if (*action == viewer::MissionMenuAction::Report) openReport();
                    else if (in.deathNotice) in.deathNotice=false;
                    else if (*action==viewer::MissionMenuAction::SaveAndExit)
                        network.send(connection,MissionControl{MissionAction::SaveAndExit,missionStatus.revision},true);
                    else if (*action==viewer::MissionMenuAction::Abandon) {
                        const auto decision=missionStatus.victory ? MissionAction::AcceptVictory :
                            missionStatus.campaign ? MissionAction::Retreat : MissionAction::Abandon;
                        network.send(connection,MissionControl{decision,missionStatus.revision},true);
                    } else {
                        if (missionStatus.choosingVictory)
                            network.send(connection,MissionControl{MissionAction::KeepPlaying,missionStatus.revision},true);
                        showHudScreen(graphics.window,in,viewer::HudScreen::Gameplay);
                    }
                }
                if (const auto requested = graphics.hud->takeScreenRequest()) showHudScreen(graphics.window, in, *requested);
                const auto renderEnd = Clock::now();
                graphics.gpuTimer->end();
                // Presentation and VSync waits stay outside the render timers.
                const auto presentationStart = Clock::now();
                renderer.present(width, height);
                if (in.reporting()) reports->draw(width, height);
                renderer.frameQueue().markSubmitted();
                glfwSwapBuffers(graphics.window);
                const auto completed = Clock::now();
                viewer::Renderer::checkErrors("multiplayer frame");
                const auto ms = [](Clock::duration d) { return std::chrono::duration<double,std::milli>(d).count(); };
                const viewer::FrameTiming timing{timingFrame, ms(completed - previousPresentation.value_or(clockNow)),
                    ms(queueStart - simulationStart), ms(renderStart - preparationStart), ms(renderEnd - renderStart),
                    ms(preparationStart - queueStart), ms(completed - presentationStart)};
                previousPresentation = completed;
                graphics.replay->endFrame(timing);
                interval.add(timing);
                if (interval.elapsed >= 1000.) {
                    const auto fps = static_cast<int>(interval.fps());
                    const auto milliseconds = [](double value) {
                        std::ostringstream text;
                        text << std::fixed << std::setprecision(2) << value << " ms";
                        return text.str();
                    };
                    const auto [gpuMilliseconds,serverMilliseconds] = reportInterval();
                    const auto gpuTime = gpuMilliseconds ? milliseconds(*gpuMilliseconds) :
                        graphics.gpuTimer->supported() ? std::string("pending") : std::string("unavailable");
                    const auto entry = !in.driver.occupied() && prediction.ready() ?
                        viewer::vehicleApproach(*scene.vehicles, in.camera.position(), in.camera.yawDegrees(), false,
                            [&](std::size_t car, std::size_t seat) {
                                for (const auto& p : snapshots.latest().players)
                                    if (p.vehicle == car && p.seat == seat) return false;
                                return true;
                            }) : std::optional<viewer::VehicleSeatRef>{};
                    const auto title = "Godollo | Player " + std::to_string(self) + " | " +
                        (ownState.race ? raceProgressLabel(*ownState.race) : in.driver.occupied() ? in.driver.status() :
                         in.handling() ? "Object handling" : "Combat") + (ownState.slot==viewer::punchSlot ? " | Punch: left click or right-drag" :
                            ownState.slot==viewer::kickSlot ? " | Left click to kick" : viewer::directionalMeleeSlot(ownState.slot) ? " | Left-drag: swing, right click: thrust" :
                            " | Ammo " + std::to_string(ownState.loaded) + "/" + std::to_string(ownState.reserve))
                        + (entry ? " | " + viewer::vehicleEntryLabel(*scene.vehicles, *entry) : "")
                        + " | " + std::to_string(fps) + " FPS | GPU " + gpuTime
                        + " | CPU render " + milliseconds(interval.render / interval.frames)
                        + " | CPU sim " + milliseconds(interval.simulation / interval.frames)
                        + (serverSimulationMilliseconds ? " | Server sim " +
                            (serverMilliseconds ? milliseconds(*serverMilliseconds) + "/tick" : "pending") : "");
                    glfwSetWindowTitle(graphics.window, title.c_str());
                    interval = {};
                }
            }
        } else
#endif
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
#ifdef MP_GRAPHICS
    pauseTimings();
#endif
    if (!options.screenshot.empty()) {
#ifdef MP_GRAPHICS
        if (!graphics.renderer) throw std::runtime_error("Screenshot needs a graphical client");
        graphics.renderer->writeScreenshot(options.screenshot);
#else
        throw std::runtime_error("Screenshot needs a graphical build");
#endif
    }
    const auto feet = prediction.controller().feet();
    std::cout << "CLIENT player=" << self << " snapshots=" << received << " max_players=" << mostPlayers
        << " resolved=" << ownState.resolved << " outstanding=" << prediction.outstanding()
        << " feet=" << feet.x << ',' << feet.y << ',' << feet.z << " remote_travel=" << remoteTravel
        << " bird_frames="<<receivedBirdFrames<<" bird_tick="<<birds.simulation().state().tick
        << " zombies=" << snapshots.trackedZombieIds().size()
        << " dogs=" << std::count_if(scene.dogs.instances.begin(),scene.dogs.instances.end(),[](const auto& dog){return !dog.removed;})
        << " moving_dogs=" << std::count_if(scene.dogs.instances.begin(),scene.dogs.instances.end(),[](const auto& dog){return !dog.removed && dog.walking;});
    if (ownState.arena) std::cout << " arena_wave=" << ownState.arena->wave << " equipped_slot=" << unsigned(ownState.slot);
    std::cout << '\n';
    if (!hostEndedSession && !prediction.ready() && !feedback) throw std::runtime_error("Session ended before spawn");
#ifdef MP_GRAPHICS
    if (log) log->record("leaving session");
#endif
    if (!hostEndedSession) {
        link.leave();
        if (!prediction.ready()) return cancelJoin();
    }
#ifdef MP_GRAPHICS
    graphics.voice.reset(); // Release microphone before waiting for departure acknowledgement.
#endif
    // Give the server a bounded opportunity to acknowledge departure and release grabs.
    const auto deadline = Clock::now() + std::chrono::milliseconds(500);
    while (!hostEndedSession && Clock::now() < deadline) {
        network.receive();
        bool closed = false;
        for (const auto& event : network.events)
            closed |= event.state == k_ESteamNetworkingConnectionState_ClosedByPeer ||
                      event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally;
        if (closed) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
#ifdef MP_GRAPHICS
    if (graphics.replay) graphics.replay->finish(graphics.gpuTimer.get());
#endif
    return 0;
}
