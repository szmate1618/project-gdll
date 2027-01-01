// Run the real graphical client loop against scripted authoritative snapshots.
#include "../client/session.cpp"
#include <fstream>
#include "player_body.hpp"

namespace {
std::filesystem::path fixture;
std::map<std::string, viewer::ItemId> fixtureIds;
multiplayer::PlayerState authoritative;
std::optional<multiplayer::VehicleState> car;
std::vector<std::vector<unsigned char>> frames;
int frame = 0;
bool departed = false;
viewer::PlayerBodyPose punchPose, idleFists;
viewer::FPSState onFootAfterExit;
glm::vec3 punchEye{0};
constexpr HSteamNetConnection testConnection = 1;
constexpr int frameWidth = 1280;
int frameHeight = 720;
bool scaledDisplay = false;
std::chrono::steady_clock::time_point sessionOrigin;
std::uint64_t latestCommand = 0, localFireCommand = 0, shotsBeforeLocalFire = 0;
std::uint64_t gripPickupCommand = 0;
double localFireSeconds = 0;
std::uint8_t localFireSlot = 1;
bool holdFireAcknowledgement = false;
bool stakeClickSent = false;
std::optional<multiplayer::Command> aimedShot;

double sessionSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - sessionOrigin).count();
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void checkSavedSettings(const Input& in, int meters, int queueLimit) {
    const auto saved = viewer::loadSettings(fixture / "live-settings.toml");
    require(saved && viewer::distantSceneryDistances.at(saved->graphics.distantScenery) == meters &&
            in.distantSceneCache == (meters != 0),
            "The live scenery shortcut and saved distance disagree");
    require(saved->graphics.gpuQueueLimit == queueLimit && saved->audio.volume == .35f,
            "Changing scenery lost the frame queue or audio setting");
    require(saved->graphics.windowMode == (scaledDisplay ? viewer::WindowMode::Fullscreen : viewer::WindowMode::Windowed) &&
            saved->graphics.openGLVersion == viewer::OpenGLVersion::Auto,
            "A live edit lost the display mode or saved a hardware-specific OpenGL version");
}
void selectionAcknowledgements(GLFWwindow* window) {
    auto& in = input(window);
    multiplayer::PlayerState state;
    state.slot = viewer::punchSlot;
    state.inventoryDragging = true; // No complete inventory snapshot will arrive.
    in.reconcileSelection(state);
    const auto select = [&](int code) {
        key(window, code, 0, GLFW_PRESS, 0);
        button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        const auto request = command(in, window, false, 0);
        require(in.slotRequestQueued && !request.preserveEquippedSlot && !request.left,
                "Confirmation must request exactly one switch and consume the click");
        in.slotRequestQueued = false;
        in.slotRequest = state.resolved + 1;
        return request;
    };
    const auto attack = [&] {
        button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        return command(in, window, false, 0);
    };
    require(select(GLFW_KEY_7).slot == viewer::kickSlot, "Missing kick request");
    in.reconcileSelection(state);
    require(!in.selectionReady() && !attack().left, "An old snapshot rearmed an unacknowledged switch");
    ++state.resolved;
    in.reconcileSelection(state);
    require(in.selectionReady() && in.slot == viewer::punchSlot && attack().left,
            "A rejected switch during a storage drag permanently blocked punches");
    select(GLFW_KEY_7);
    ++state.resolved;
    state.slot = viewer::kickSlot;
    in.reconcileSelection(state);
    require(in.selectionReady() && attack().left, "An acknowledged kick still suppressed fresh presses");

    state.slot = 0;
    state.equippedItem = fixtureIds.at("pistol");
    in.reconcileSelection(state);
    require(select(GLFW_KEY_3).switchItem == fixtureIds.at("submachine_gun"), "SMG selection lost its inventory identity");
    ++state.resolved;
    state.weaponSwitchRemaining = .25f;
    in.reconcileSelection(state);
    require(!in.selectionReady() && command(in, window, false, 0).preserveEquippedSlot,
            "Movement replayed an acknowledged draw while the timer was running");
    state.weaponSwitchRemaining = 0;
    in.reconcileSelection(state);
    require(in.selectionReady() && attack().left, "An interrupted draw disabled further input");
    constexpr viewer::ItemId spareId = 2;
    in.actions[8] = {"Pistol", false, 0, spareId};
    const auto spare = select(GLFW_KEY_8);
    require(spare.slot == 0 && spare.switchItem == spareId && !attack().left,
            "A same-type switch must target its specific copy and suppress fire while unacknowledged");
    state.equippedItem = spareId;
    ++state.resolved;
    in.reconcileSelection(state);
    require(in.selectionReady() && attack().left, "Drawing a spare pistol never released the selector");
}
std::size_t differences(std::size_t a, std::size_t b, int left=0, int right=frameWidth) {
    std::size_t count = 0;
    // Compare the world/held-weapon area. The HUD intentionally differs between
    // connection, equipment, cooldown, interaction and vehicle states.
    for (int y = 0; y < frameHeight; ++y)
        for (int x = left; x < right; ++x) {
            const bool hud = (x > 410 && x < 870 && y > 630) || (x > 1000 && y > 550) ||
                (x < 310 && y < 145) || (x > 425 && x < 910 && y < 95) || (x > 1030 && y < 115) ||
                (x > 310 && x < 970 && y > 95 && y < 135);
            // Inventory and Sleep drawers place tabs along the right edge.
            const bool drawerTabs = x >= frameWidth - 36;
            // Equipment comparisons isolate the held model; each firearm now
            // has its own legitimate hip-fire crosshair expansion.
            const bool reticle = std::abs(x - frameWidth / 2) < 60 && std::abs(y - frameHeight / 2) < 60;
            // The live voice controls appear only after the session starts.
            const bool voiceControls = x > 1120 && y > 480 && y < 560;
            if (hud || voiceControls || drawerTabs || reticle) continue;
            const auto i = static_cast<std::size_t>(y * frameWidth + x) * 3;
            if (std::abs(int(frames[a][i]) - int(frames[b][i])) > 8 ||
                std::abs(int(frames[a][i+1]) - int(frames[b][i+1])) > 8 ||
                std::abs(int(frames[a][i+2]) - int(frames[b][i+2])) > 8) ++count;
        }
    return count;
}
std::size_t brightenedWorldPixels(std::size_t before, std::size_t after) {
    std::size_t count = 0;
    // The fixture's nearby pillar, above the held weapon and away from the HUD.
    // Recoil does not move the hip camera; illumination here proves that the
    // muzzle light reached scene rendering, independently of weapon motion.
    for (int y = frameHeight / 2; y < frameHeight * 13 / 20; ++y)
        for (int x = frameWidth * 13 / 20; x < frameWidth * 3 / 4; ++x) {
            const auto i = static_cast<std::size_t>(y * frameWidth + x) * 3;
            if (int(frames[after][i]) - int(frames[before][i]) > 12 &&
                int(frames[after][i+1]) - int(frames[before][i+1]) > 6) ++count;
        }
    return count;
}
void capture(const char* name) {
    std::ofstream file(fixture / (std::string(name) + ".ppm"), std::ios::binary);
    file << "P6\n" << frameWidth << ' ' << frameHeight << "\n255\n";
    const auto& pixels = frames.back();
    for (int y = frameHeight - 1; y >= 0; --y)
        file.write(reinterpret_cast<const char*>(pixels.data() + y * frameWidth * 3), frameWidth * 3);
    require(bool(file), "Cannot save multiplayer weapon capture");
}

// Drive the installed callbacks on the hidden fixture. Its framebuffer stays
// full-sized, as it can on a minimized desktop window.
bool checkMinimizedLoop(GLFWwindow* window) {
    static int step = 0;
    static GLuint query = 0;
    static std::uint64_t before = 0;
    static double start = 0;
    const auto minimize = glfwSetWindowIconifyCallback(window, nullptr);
    require(minimize, "Missing minimize callback");
    glfwSetWindowIconifyCallback(window, minimize);
    switch (step++) {
    case 0:
        minimize(window, GLFW_TRUE);
        require(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL,
                "Minimizing before focus loss must release the pointer");
        focus(window, GLFW_FALSE);
        before = latestCommand;
        start = sessionSeconds();
        glGenQueries(1, &query);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        break;
    case 4: {
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint primitives = 0;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &primitives);
        require(!primitives, "Minimized game still drew geometry");
        require(sessionSeconds() - start >= .04 && latestCommand >= before + 2,
                "Minimized gameplay must pace the client and continue to send commands");
        minimize(window, GLFW_FALSE);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        break;
    }
    case 5: {
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint primitives = 0;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &primitives);
        glDeleteQueries(1, &query);
        require(primitives > 0 && glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL,
                "A restored window must draw before regaining input focus");
        focus(window, GLFW_TRUE);
        focus(window, GLFW_FALSE);
        minimize(window, GLFW_TRUE);
        focus(window, GLFW_TRUE);
        require(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL,
                "Gaining focus before restore must leave the pointer free");
        minimize(window, GLFW_FALSE);
        require(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_DISABLED,
                "Restoring a focused window must resume mouse look");
        return false;
    }
    }
    return true;
}
} // namespace

namespace multiplayer {
const std::filesystem::path& resourceRoot() { return fixture; }
std::filesystem::path weaponModelDirectory() { return VIEWER_WEAPON_ASSETS; }
std::filesystem::path gripModelPath() { return VIEWER_GRIP_MODEL; }
std::filesystem::path audioDirectory() { return VIEWER_AUDIO_DIR; }
Network::Network(float, float) {}
// The frame script begins after discovery; transport startup has its own integration test.
std::optional<Options> discoverSession(const Options& local, const SessionFeedback&, const std::function<void()>&) { return local; }
Network::~Network() = default;
bool Network::sendReport(HSteamNetConnection, std::string_view) { return false; }
std::string Network::failureStats(HSteamNetConnection) const { return {}; }
void Network::close(HSteamNetConnection, const std::string&, int) {}
HSteamNetConnection Network::connect(const std::string&) {
    sessionOrigin = std::chrono::steady_clock::now();
    return testConnection;
}
double Network::estimatedOneWaySeconds(HSteamNetConnection) const { return 0; }
bool Network::send(HSteamNetConnection, const Message& message, bool) {
    if (std::holds_alternative<Goodbye>(message)) departed = true;
    if (const auto* commands = std::get_if<Commands>(&message)) {
        for (const auto& command : commands->commands) {
            latestCommand = std::max(latestCommand, command.sequence);
            if (frame >= 74 && command.slot == 0 && command.right && command.left && command.firearmShot)
                aimedShot = command;
            if (command.slot == viewer::stakeSlot && command.left) {
                require(!command.firearmShot, "Clicking the stake must not create a firearm report");
                encode(Commands{{command}});
                stakeClickSent = true;
            }
            if (!gripPickupCommand && std::any_of(command.inventoryActions.begin(), command.inventoryActions.end(),
                    [](const auto& action) { return action.kind==viewer::InventoryDragActionKind::PickUpBackpack; })) {
                const auto& in=input(glfwGetCurrentContext());
                require(command.preserveEquippedSlot && in.groundSlotRequest &&
                        in.groundSlotRequest->first==command.sequence && in.groundSlotRequest->second==command.slot,
                        "A real predicted G command must register its authoritative equipment acknowledgement");
                gripPickupCommand=command.sequence;
            }
            if (holdFireAcknowledgement && !localFireCommand && command.left && command.slot == localFireSlot) {
                localFireCommand = command.sequence;
                localFireSeconds = sessionSeconds();
            }
        }
        if (scaledDisplay && commands->view) require(std::abs(commands->view->aspect - 16.f/9) < .0001f,
                "Replication used the letterboxed window aspect instead of the rendered camera aspect");
    }
    return true;
}
std::vector<std::pair<HSteamNetConnection, Message>> Network::receive() {
    events.clear();
    if (departed) {
        events.push_back({testConnection, k_ESteamNetworkingConnectionState_ClosedByPeer, {}});
        return {};
    }
    if (frame == 0) { ++frame; return {}; } // A connecting client has no weapon yet.
    if (frame == 68 && checkMinimizedLoop(glfwGetCurrentContext())) return {};
    frames.emplace_back(frameWidth * frameHeight * 3);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, frameWidth, frameHeight, GL_RGB, GL_UNSIGNED_BYTE, frames.back().data());
    auto* window = glfwGetCurrentContext();
    auto& in = input(window);
    const auto clickHud = [&](float designX, float designY) {
        int width, height, windowWidth, windowHeight;
        glfwGetFramebufferSize(window, &width, &height);
        glfwGetWindowSize(window, &windowWidth, &windowHeight);
        const float scale = std::min(width / 1280.f, height / 720.f);
        // Hidden windows cannot warp the OS cursor. Use the real move callback
        // and enqueue button transitions at the HUD boundary instead.
        mouse(window, ((width - 1280 * scale) / 2 + designX * scale) * windowWidth / width,
                      ((height - 720 * scale) / 2 + designY * scale) * windowHeight / height);
        in.hud->pointerButton(0, true);
        in.hud->pointerButton(0, false);
    };
    const auto clickTab = [&](float designX) { clickHud(designX, 53); };
    switch (frame) {
        case 2:
            require(differences(0, 1) > 500, "Confirmed pistol did not appear after spawn");
            capture("pistol");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            key(window, GLFW_KEY_3, 0, GLFW_PRESS, 0); // Preview hotbar 3 (SMG).
            break;
        case 3:
            require(in.equippedSlot == 0 && in.slot == 0 && in.actionSelection.selected() == 3,
                    "Holding fire while opening the selector replaced the server-confirmed pistol");
            require(in.leftHeld && !command(in, window, false, 0).left && in.actionSelection.open(),
                    "Held fire must leave the selector open without firing or confirming");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            require(in.slot == 0 && in.actionSelection.open(), "Releasing held fire must not confirm the selector");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            require(in.slot == 1 && !command(in, window, false, 0).left,
                    "Selection confirmation must request SMG and consume the click");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            authoritative.slot = 1;
            break;
        case 4: capture("submachine_gun"); authoritative.slot = 2; break;
        case 5: capture("shotgun"); authoritative.slot = 3; break;
        case 6: capture("sniper"); authoritative.slot = viewer::handlingSlot; break;
        case 7: {
            capture("object-handling");
            require(differences(0,6,0,frameWidth/2)>500 && differences(0,6,frameWidth/2)>500,
                    "Object handling must show both free hands");
            require(differences(0,6,frameWidth/2-85,frameWidth/2+85)<100 &&
                    differences(5,6)>500, "Weapon remained visible between the open hands");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            // Hidden windows do not warp the OS pointer; drive its callback.
            in.firstMouse=true;
            mouse(window,frameWidth*.5,frameHeight*.5);
            const auto handlingCommand=command(in, window, false, 0);
            require(handlingCommand.interactionDirection && !handlingCommand.left,
                "Freehand clicks must aim through the pointer and wait for HUD routing before grabbing");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            require(!command(in, window, false, 0).left, "Object handling must not latch left input after release");
            const auto handlingSlot=in.slot;
            in.slot=0;
            auto switching=command(in, window, false, 0); switching.sequence=1;
            require(!switching.interactionDirection,
                "Switching away from Object handling must remove its interaction ray before serialization");
            (void)encode(Commands{{switching}});
            in.slot=handlingSlot;
            in.cursorFraction = {.8f,.1f};
            key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
            require(in.cursorFraction == glm::vec2(.5f), "Tab must center the detached hand");
            require(!in.capture && in.equipmentCursor && in.handling() && !command(in, window, false, 0).cancelInteraction,
                "Tab must free the cursor while preserving the object-handling session");
            in.equipmentGripHeld = true;
            focus(window, GLFW_FALSE);
            focus(window, GLFW_TRUE);
            require(!in.capture && in.equipmentCursor && !in.equipmentGripHeld &&
                    glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_HIDDEN && !command(in,window,false,0).left,
                    "Refocusing must restore the detached hand without restarting a grip");
            key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
            require(in.capture && !in.equipmentCursor, "Tab must recapture the client cursor");
            const auto freehandCamera=in.camera;
            const auto checkLook=[&](const PlayerState& state,bool held,bool fixedPitch) {
                in.syncHand(state);
                in.leftHeld=held;
                in.camera=freehandCamera; in.drag={}; in.firstMouse=true;
                mouse(window,100,100); mouse(window,160,125);
                auto expected=freehandCamera;
                expected.look(30, fixedPitch ? 0.f : -12.5f);
                require(std::abs(in.camera.yawDegrees()-expected.yawDegrees())<.001f &&
                        std::abs(in.camera.pitchDegrees()-expected.pitchDegrees())<.001f &&
                        in.cursorFraction.x>0 && in.cursorFraction.y>0 && in.drag==glm::vec2(60,-25),
                    "Freehand must send full drag, use half-speed look and lock pitch only while holding a panel");
            };
            auto panel=authoritative;
            panel.holdingProp=true;
            panel.grip=PlayerGrip{PlayerGrip::Space::WorldPanel,0,{0,1,0}};
            checkLook(panel,true,true);
            checkLook(panel,false,false); // The release can precede the next snapshot.
            auto prop=panel;
            prop.grip->space=PlayerGrip::Space::World;
            checkLook(prop,true,false);
            prop.grip->space=PlayerGrip::Space::GroundItem;
            prop.grip->id=1;
            checkLook(prop,true,false);
            checkLook(authoritative,false,false);
            in.camera=freehandCamera; in.drag={}; in.firstMouse=true;
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            auto rotate = command(in, window, false, 0);
            require(rotate.right && !rotate.throwHeld, "Right press must rotate independently of throwing");
            require(in.showHandIcon(), "Freehand must show the icon before a confirmed grab");
            in.holdingProp = true; in.firstMouse = false; in.lastX = in.lastY = 0;
            require(in.freehandCursor() && !in.showHandIcon(), "A grip must hide only the freehand icon");
            const auto yawBeforeRotation = in.camera.yawDegrees(), pitchBeforeRotation = in.camera.pitchDegrees();
            mouse(window, 80, 40);
            rotate = command(in, window, false, 0);
            require(rotate.drag == glm::vec2(80, -40) && in.camera.yawDegrees() == yawBeforeRotation &&
                in.camera.pitchDegrees() == pitchBeforeRotation,
                "Rotating a held prop must send drag without rotating the local camera");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            in.holdingProp = false; in.firstMouse = true;
            require(in.showHandIcon(), "Releasing the grip must restore the freehand icon");
            key(window, GLFW_KEY_G, 0, GLFW_PRESS, 0); key(window, GLFW_KEY_G, 0, GLFW_REPEAT, 0);
            const auto gripPickup=command(in, window, false, 0);
            require(gripPickup.inventoryActions.size()==1 && gripPickup.preserveEquippedSlot &&
                    gripPickup.inventoryActions.front().kind==viewer::InventoryDragActionKind::PickUpBackpack,
                    "G alone must preserve the authoritative slot while a crafted-item pickup is pending");
            in.groundSlotRequest={{101,in.slot}};
            auto crafted=authoritative; crafted.slot=viewer::craftedSlot; crafted.resolved=100;
            in.acknowledgeGroundSlot(crafted);
            require(in.slot==viewer::handlingSlot && in.groundSlotRequest,
                    "An unacknowledged G pickup must retain its requested slot");
            crafted.resolved=101; crafted.inventoryDragging=true;
            in.acknowledgeGroundSlot(crafted);
            require(in.slot==viewer::handlingSlot && in.groundSlotRequest &&
                    command(in,window,false,0).preserveEquippedSlot,
                    "G must await completion of a timed inventory transfer before accepting its slot");
            crafted.inventoryDragging=false; in.acknowledgeGroundSlot(crafted);
            require(in.slot==viewer::craftedSlot && !in.groundSlotRequest,
                    "G acknowledgement must retain the newly equipped crafted item");
            in.slot=viewer::handlingSlot;
            key(window, GLFW_KEY_G, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_H, 0, GLFW_PRESS, 0);
            const auto pickup = command(in, window, false, 0);
            require(pickup.inventoryActions.size() == 2 &&
                pickup.preserveEquippedSlot &&
                pickup.inventoryActions[0].kind == viewer::InventoryDragActionKind::PickUpBackpack &&
                pickup.inventoryActions[1].kind == viewer::InventoryDragActionKind::EquipGround,
                "G/H must queue distinct backpack/equip actions and ignore key repeats");
            in.groundSlotRequest = {{100, in.slot}};
            require(command(in, window, false, 0).preserveEquippedSlot,
                "Commands awaiting H acknowledgement must retain the authoritative equipped slot");
            auto equipped = authoritative; equipped.resolved = 99; equipped.slot = 0;
            in.acknowledgeGroundSlot(equipped);
            require(in.slot == viewer::handlingSlot, "An unacknowledged H request changed the requested slot");
            equipped.resolved = 100; in.acknowledgeGroundSlot(equipped);
            require(in.slot == 0 && !in.groundSlotRequest, "H acknowledgement must settle the requested slot");
            in.slot = viewer::handlingSlot;
            key(window, GLFW_KEY_F, 0, GLFW_PRESS, 0);
            require(command(in, window, false, 0).throwHeld, "F press did not start a skill throw");
            key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F, 0, GLFW_RELEASE, 0);
            key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
            const auto cancelled = command(in, window, false, 0);
            require(cancelled.cancelInteraction && !cancelled.throwHeld,
                    "Opening and closing a menu between commands lost throw cancellation");
            // Let the real prediction/send path process one G request rather
            // than consuming every shortcut through the direct callback checks.
            key(window, GLFW_KEY_G, 0, GLFW_PRESS, 0);
            require(in.inventoryActions.size()==1 &&
                    in.inventoryActions.front().kind==viewer::InventoryDragActionKind::PickUpBackpack,
                    "The scripted G shortcut must reach the next prediction step");
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            authoritative.slot = 3;
            break;
        }
        case 8:
            require(differences(5, 7) < 100, "Switching back did not restore the equipped sniper");
            authoritative.slot = 3;
            break;
        case 9:
            // receive() runs before prediction. The delay in frame 7 enters
            // frame 8's timestep, whose command is sent after that receive.
            require(gripPickupCommand!=0, "The client never sent the predicted G equipment request");
            require(in.canScope, "Confirmed sniper did not enable scope");
            in.capture = true;
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            require(in.camera.viewMode() == viewer::Camera::ViewMode::zoom10, "Sniper scope did not activate");
            {
                // The sent aim and the rendered camera must share the sway;
                // the mouse orientation must retain its original values.
                const auto aim = in.weaponMotion.aimCamera(in.camera, in.equippedSlot, 1, true);
                const auto outgoing = command(in, window, false, 1);
                require(outgoing.pitch == aim.pitchDegrees() && outgoing.movement.yawDegrees == aim.yawDegrees(),
                        "Multiplayer sent a different aim direction from the scoped view");
                require(aim.view() != in.camera.view(), "Multiplayer scope has no sway");
                for (const float scale : {0.f, .5f, 2.f, 4.f}) {
                    const auto scaled = in.weaponMotion.aimCamera(in.camera, in.equippedSlot, 1, true, scale);
                    const auto sent = command(in, window, false, 1, scale);
                    require(sent.pitch == scaled.pitchDegrees() && sent.movement.yawDegrees == scaled.yawDegrees(),
                            "Movement-scaled scope rendering and outgoing shot aim must use the same amplitude");
                }
            }
            // The scoped sniper must hide its weapon without changing action.
            break;
        case 10: authoritative.slot = 3; break;
        case 11:
            require(differences(9, 10) < 100, "Weapon appeared over the scope view");
            key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            require(in.camera.viewMode() == viewer::Camera::ViewMode::zoom1 && in.actionSelection.open() && in.slot == 3,
                    "Scope clicks must work without confirming or closing the hotbar selector");
            key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_5, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            require(in.camera.viewMode() == viewer::Camera::ViewMode::zoom1 && in.slot == 3,
                    "Confirming the equipped action must preserve the scope");
            key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            require(in.camera.viewMode() == viewer::Camera::ViewMode::original && in.slot == 0 && in.equippedSlot == 3,
                    "Switch request must immediately drop the scope before server acknowledgement");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            authoritative.slot = 0;
            break;
        case 12:
            require(differences(1, 11) < 100, "Confirmed weapon change did not restore normal pistol view");
            require(!in.canScope, "Unscoped pistol enabled scope");
            in.capture = true;
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            require(in.camera.viewMode() == viewer::Camera::ViewMode::original, "Pistol entered scope view");
            require(in.aiming() && command(in, window, false, 0).right, "Pistol aim did not reach the server");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            require(!in.aiming() && !command(in, window, false, 0).right, "Pistol aim persisted after release");
            authoritative.slot = 4; authoritative.loaded = 1;
            break;
        case 13:
            require(differences(0, 12) > 500, "Ready grenade did not appear in the hand");
            capture("he_grenade");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            require(command(in, window, false, 0).right && in.actionSelection.open() && in.slot == 4,
                    "Grenade right press must reach the server while the selector stays open");
            require(command(in, window, false, 0).right, "Grenade right hold must continue charging through the selector");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            require(!command(in, window, false, 0).right, "Grenade right release must reach the server");
            key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            require(command(in, window, false, 0).right && !command(in, window, false, 0).right,
                    "A quick grenade tap between commands must preserve press then release");
            authoritative.loaded = 0; authoritative.weaponCoolingDown = true; ++authoritative.shots;
            break;
        case 14:
            require(differences(0, 13) < 100, "Thrown grenade remained in the hand during cooldown");
            capture("grenade-cooldown");
            authoritative.slot = 0;
            break;
        case 15:
            require(differences(1, 14) < 100, "Grenade cooldown hid the pistol after switching weapons");
            authoritative.slot = 4;
            break;
        case 16:
            require(differences(0, 15) < 100, "Re-equipping a cooling grenade restored its held model too soon");
            authoritative.weaponCoolingDown = false; authoritative.loaded = 1;
            break;
        case 17:
            require(differences(12, 16) < 100, "Grenade did not return when the server confirmed cooldown expiry");
            authoritative.loaded = 0;
            break;
        case 18:
            require(differences(0, 17) < 100, "Empty grenade inventory must leave the hand empty");
            authoritative.slot = 1; authoritative.loaded = 2;
            // The following loop must accrue a fixed step after its local press.
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            break;
        case 19:
            capture("smg-before-shot");
            shotsBeforeLocalFire = authoritative.shots;
            holdFireAcknowledgement = true;
            in.capture = true;
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            break;
        case 20:
            require(localFireCommand && authoritative.shots == shotsBeforeLocalFire,
                    "Local firearm feedback did not precede the server shot acknowledgement");
            require(in.weaponMotion.pose(1, localFireSeconds).offset.z > 0 && differences(18,19) > 500,
                    "Local firing input did not immediately animate the held weapon");
            require(brightenedWorldPixels(18,19) > 500,
                    "Local firing input did not immediately illuminate the scene with muzzle flash");
            capture("smg-recoil");
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            break;
        case 21:
            require(in.weaponMotion.pose(1, sessionSeconds()).offset.z == 0,
                    "Local recoil did not recover while its acknowledgement was delayed");
            ++authoritative.shots; --authoritative.loaded;
            holdFireAcknowledgement = false;
            break;
        case 22:
            require(authoritative.resolved >= localFireCommand && differences(18,21) < 100,
                    "Delayed shot acknowledgement replayed local recoil or muzzle flash");
            capture("smg-recovered");
            ++authoritative.shots; --authoritative.loaded;
            break;
        case 23: {
            require(differences(18,22) < 100,
                    "An externally scripted shot counter triggered local recoil or muzzle flash");
            car.emplace();
            car->chassis.center = authoritative.movement.feet + glm::vec3(0, .8f, 0);
            for (std::size_t w = 0; w < 4; ++w) {
                car->wheels[w].center = car->chassis.center + glm::vec3(w % 2 ? .83f : -.83f, -.32f, w < 2 ? -1.15f : 1.15f);
                car->wheels[w].rotation = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(0, 0, 1));
            }
            authoritative.vehicle = 0; authoritative.seat = 0; authoritative.driving = true;
            break;
        }
        case 24: {
            require(in.driver.driving() && !in.driver.thirdPerson() && !in.canScope,
                    "Confirmed driving must enter first person and disable weapon scope");
            in.weaponMotion.fire(in.equippedSlot,0.0);
            const auto seatedAim=command(in,window,false,0.0);
            require(seatedAim.movement.yawDegrees==in.camera.yawDegrees() && seatedAim.pitch==in.camera.pitchDegrees(),
                    "Held-weapon recoil changed seated look controls");
            capture("driving_first_person");
            (void)command(in,window,false,0);
            key(window,GLFW_KEY_H,0,GLFW_PRESS,0);
            key(window,GLFW_KEY_H,0,GLFW_RELEASE,0);
            key(window,GLFW_KEY_M,0,GLFW_PRESS,0);
            key(window,GLFW_KEY_M,0,GLFW_RELEASE,0);
            const auto oldKeys = command(in,window,false,0);
            require(!oldKeys.horn && !oldKeys.toggleRadio && oldKeys.inventoryActions.empty(),
                    "H and M should have no effect in the driver's seat");
            key(window,GLFW_KEY_J,0,GLFW_PRESS,0);
            key(window,GLFW_KEY_J,0,GLFW_RELEASE,0);
            require(command(in,window,false,0).toggleRadio, "Driver J must toggle the radio");
            key(window,GLFW_KEY_K,0,GLFW_PRESS,0);
            key(window,GLFW_KEY_K,0,GLFW_RELEASE,0);
            const auto tap = command(in,window,false,0);
            require(tap.horn && !tap.toggleRadio && tap.inventoryActions.empty() && !command(in,window,false,0).horn,
                    "Driver K tap must honk once without toggling the radio or equipping an item");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            require(command(in,window,false,0).left, "Driver left click must request firearm shooting");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_PRESS, 0);
            require(!in.toggleDrivingCamera, "Seated Alt must leave the camera alone");
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_RELEASE, 0);
            key(window, GLFW_KEY_CAPS_LOCK, 0, GLFW_PRESS, 0);
            break;
        }
        case 25:
            require(in.driver.thirdPerson() && glm::distance(in.camera.position(), car->chassis.center) > 5,
                    "Caps Lock must select the driving chase camera");
            capture("driving_third_person");
            require(differences(23,24) > 500, "Driving camera modes produced the same view");
            key(window, GLFW_KEY_CAPS_LOCK, 0, GLFW_PRESS, 0);
            authoritative.driving = false;
            break;
        case 26: {
            require(!in.driver.thirdPerson(), "Caps Lock must return to the driver seat");
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_PRESS, 0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            in.firstMouse = false;
            mouse(window,in.lastX,in.lastY-120);
            const auto push = command(in,window,false,0);
            require(push.left && push.objectHandling && push.drag.y==120 && !push.punchWindow && !in.toggleDrivingCamera,
                    "Seated Alt drag must push the door without firing or switching cameras");
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_RELEASE, 0);
            require(!command(in,window,false,0).left, "Releasing Alt first fired a shot");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
            require(in.hudScreen == viewer::HudScreen::Inventory, "F1 must open inventory while seated");
            require(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL, "Inventory must release the cursor while seated");
            key(window, GLFW_KEY_F2, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F2, 0, GLFW_REPEAT, 0);
            require(in.hudScreen == viewer::HudScreen::Skills, "F2 must select skills without repeat toggling");
            key(window, GLFW_KEY_F3, 0, GLFW_PRESS, 0);
            require(in.hudScreen == viewer::HudScreen::Health, "F3 must select health while seated");
            key(window, GLFW_KEY_F4, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F4, 0, GLFW_REPEAT, 0);
            require(in.hudScreen == viewer::HudScreen::Map, "F4 must select map without repeat toggling");
            key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F12, 0, GLFW_REPEAT, 0);
            require(in.hudScreen == viewer::HudScreen::Settings && in.capture,
                    "F12 must open Settings without changing mouse-capture preference");
            focus(window, GLFW_FALSE);
            focus(window, GLFW_TRUE);
            require(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL,
                    "Refocusing Settings captured the pointer");
            key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
            require(in.hudScreen == viewer::HudScreen::Gameplay && in.capture &&
                    glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_DISABLED, "F12 must restore mouse look");
            key(window, GLFW_KEY_F4, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_ENTER, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            const auto previewCommand = command(in, window, false, 0.0);
            require(!previewCommand.contextAction && !previewCommand.left && !previewCommand.reload &&
                    previewCommand.movement.forward == 0, "Prototype screen passed gameplay input through");
            key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
            require(in.hudScreen == viewer::HudScreen::Gameplay && !in.leave, "Escape must close skills before leaving session");
            require(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_DISABLED, "Closing inventory screens must restore cursor capture");
            key(window, GLFW_KEY_HOME, 0, GLFW_PRESS, 0);
            require(in.capture, "Home should no longer toggle mouse capture");
            key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
            focus(window, GLFW_FALSE);
            focus(window, GLFW_TRUE);
            require(!in.capture && in.equipmentCursor && !in.driver.thirdPerson() &&
                    glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL,
                    "Refocusing must preserve the Tab cursor and driving camera");
            key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_ENTER, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_ENTER, 0, GLFW_REPEAT, 0);
            require(command(in, window, false, 0.0).contextAction && !command(in, window, false, 0.0).contextAction,
                    "Enter must queue exactly one action in the driver seat");
            authoritative.vehicle = multiplayer::noVehicle; authoritative.seat = multiplayer::noVehicleSeat; authoritative.driving = false;
            authoritative.movement = onFootAfterExit;
            break;
        }
        case 27: {
            require(!in.driver.driving() && !in.driver.thirdPerson(), "Confirmed exit must restore walking camera");
            key(window, GLFW_KEY_KP_ENTER, 0, GLFW_PRESS, 0);
            require(command(in,window,false,0).contextAction, "Keypad Enter must work on foot");
            key(window, GLFW_KEY_KP_ENTER, 0, GLFW_REPEAT, 0);
            require(!command(in,window,false,0).contextAction, "Held Enter repeated an action");
            key(window, GLFW_KEY_ENTER, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
            require(!command(in,window,false,0).contextAction, "Enter survived loss of gameplay capture");
            // Finish the map-page mouse gesture before starting a fresh drag.
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            const auto slotBeforeAlt = in.slot;
            in.cursorFraction = {.9f,.2f};
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_PRESS, 0);
            require(in.cursorFraction == glm::vec2(.5f) && glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_HIDDEN,
                    "Alt must start the HUD hand and its interaction ray in the center");
            const auto entering = command(in, window, false, 0);
            require(in.temporaryHandling() && entering.objectHandling && entering.cancelInteraction && entering.slot == slotBeforeAlt &&
                    !in.toggleDrivingCamera && in.capture, "Held Alt must enter temporary handling without switching weapons or vehicle camera");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            const auto altPointer=command(in, window, false, 0);
            require(altPointer.objectHandling && !altPointer.left,
                "Temporary freehand clicks must wait for HUD routing before grabbing");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            require(!command(in, window, false, 0).left, "Left release must immediately clear temporary drag input");
            in.cursorFraction = {.25f,.75f};
            key(window, GLFW_KEY_RIGHT_ALT, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_RELEASE, 0);
            require(in.cursorFraction == glm::vec2(.25f,.75f), "Changing Alt keys mid-grab must not recenter the hand");
            require(in.temporaryHandling(), "Releasing one Alt must retain temporary handling while the other is held");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            require(in.leftHeld && !command(in, window, false, 0).left,
                "Both Alt keys must retain pointer routing for a fresh freehand press");
            key(window, GLFW_KEY_RIGHT_ALT, 0, GLFW_RELEASE, 0);
            const auto leaving = command(in, window, false, 0);
            require(!in.temporaryHandling() && !leaving.objectHandling && leaving.cancelInteraction && !leaving.left && in.slot == slotBeforeAlt,
                    "Ending temporary handling with left held must cancel the grip without firing");
            require(!command(in, window, false, 0).left, "Held left must remain suppressed after Alt release");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            key(window, GLFW_KEY_C, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_C, 0, GLFW_REPEAT, 0);
            key(window, GLFW_KEY_C, 0, GLFW_RELEASE, 0);
            require(command(in, window, false, 0).movement.toggleProne &&
                    !command(in, window, false, 0).movement.toggleProne,
                    "C must queue one prone toggle and ignore repeat/release");
            authoritative.vehicle = 0; authoritative.seat = 1;
            break;
        }
        case 28: {
            require(in.driver.occupied() && !in.driver.driving() && in.driver.seat() == 1 && !in.canScope,
                    "Confirmed passenger seat enabled driver controls or scope");
            const auto oldSlot = in.slot;
            (void)command(in,window,false,0);
            key(window,GLFW_KEY_J,0,GLFW_PRESS,0);
            key(window,GLFW_KEY_J,0,GLFW_REPEAT,0);
            key(window,GLFW_KEY_J,0,GLFW_RELEASE,0);
            require(command(in,window,false,0).toggleRadio && !command(in,window,false,0).toggleRadio,
                    "Passenger J must send one radio request");
            for (int i = 0; i < 2; ++i) {
                key(window,GLFW_KEY_J,0,GLFW_PRESS,0);
                key(window,GLFW_KEY_J,0,GLFW_RELEASE,0);
            }
            require(!command(in,window,false,0).toggleRadio, "Two taps before the next command must cancel out");
            key(window,GLFW_KEY_K,0,GLFW_PRESS,0);
            key(window,GLFW_KEY_K,0,GLFW_RELEASE,0);
            require(!command(in,window,false,0).horn, "A passenger operated the horn");
            key(window,GLFW_KEY_F,0,GLFW_PRESS,0);
            key(window,GLFW_KEY_F,0,GLFW_REPEAT,0);
            key(window,GLFW_KEY_F,0,GLFW_RELEASE,0);
            const auto glass = command(in,window,false,0);
            require(glass.punchWindow && !glass.left && glass.inventoryActions.empty() &&
                    !command(in,window,false,0).punchWindow,"Seated F must strike once without discarding equipment");
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_LEFT_ALT, 0, GLFW_RELEASE, 0);
            key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_GRAVE_ACCENT, 0, GLFW_PRESS, 0);
            require(!in.toggleDrivingCamera && !in.temporaryHandling() && in.slot == oldSlot && in.actionSelection.open(),
                    "Passenger Alt must leave the seat camera alone while number keys preview equipment");
            key(window, GLFW_KEY_CAPS_LOCK, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
            const auto previousAction = in.actions[1];
            in.actions[1].equipment = 0;
            const auto previousEquipped = in.equippedSlot;
            in.equippedSlot = viewer::punchSlot; in.seatedFirearm = false;
            in.slot = static_cast<std::uint8_t>(viewer::punchSlot);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            const auto punch = command(in,window,false,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            require(punch.punchWindow && !punch.left,"Seated punch must target the window");
            key(window, GLFW_KEY_1, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            require(in.slot == 0 && !in.leftPressed && !in.actionSelection.open() && in.suppressLeftUntilRelease,
                    "Seated selection must draw a gun from fists without firing the confirmation click");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            in.actions[1] = previousAction;
            in.slot = oldSlot; in.equippedSlot = previousEquipped; in.seatedFirearm = true; in.slotRequestQueued = false;
            in.firstMouse = false; in.lastX = in.lastY = 100;
            mouse(window, 160, 80);
            require(std::abs(in.camera.pitchDegrees()) > 0, "Passenger mouse look was blocked");
            capture("passenger");
            break;
        }
        case 29:
            require(in.driver.occupied() && in.driver.thirdPerson(), "Passenger Caps Lock did not enable the chase camera");
            (void)command(in,window,false,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            require(command(in,window,false,0).left, "Passenger chase camera must allow firearm shooting");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            capture("passenger_third_person");
            key(window, GLFW_KEY_ENTER, 0, GLFW_PRESS, 0);
            require(command(in,window,false,0).contextAction && !in.driver.driving(),
                    "Passenger Enter must send an action without taking control");
            authoritative.vehicle = multiplayer::noVehicle; authoritative.seat = multiplayer::noVehicleSeat; authoritative.driving = false;
            authoritative.movement = onFootAfterExit;
            break;
        case 30: {
            require(!in.driver.occupied(), "Passenger exit did not restore walking controls");
            const auto oldSlot=in.slot;
            key(window, GLFW_KEY_1, 0, GLFW_PRESS, 0);
            scroll(window, 0, 1);
            require(in.actionSelection.selected() == 2, "Scrolling up must preview the next action");
            scroll(window, 0, -1);
            require(in.actionSelection.selected() == 1 && in.slot == oldSlot,
                    "Scrolling down must preview the previous action without equipping");
            in.actionSelection.close();
            const auto flashlight = in.flashlight;
            key(window, GLFW_KEY_F, 0, GLFW_PRESS, 0);
            require(in.flashlight == flashlight, "F must not toggle the flashlight");
            key(window, GLFW_KEY_L, 0, GLFW_PRESS, 0);
            require(in.flashlight != flashlight, "L must toggle the flashlight");
            key(window, GLFW_KEY_L, 0, GLFW_PRESS, 0);
            key(window,GLFW_KEY_0,0,GLFW_PRESS,0);
            require(in.slot==oldSlot,"US number-row 0 unexpectedly equipped fists");
            key(window,GLFW_KEY_GRAVE_ACCENT,0,GLFW_PRESS,0);
            require(in.slot==oldSlot && in.actionSelection.selected()==0,
                    "Physical key left of 1 must preview slot zero without equipping");
            key(window,GLFW_KEY_7,0,GLFW_PRESS,0);
            require(in.slot==oldSlot && in.actionSelection.selected()==7 && in.actions[7].equipment==viewer::kickSlot,
                    "Key 7 must preview Kick without starting an attack");
            key(window,GLFW_KEY_1,0,GLFW_PRESS,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            require(in.slot==viewer::punchSlot && command(in,window,false,0).slot==viewer::punchSlot,
                    "Confirmed Punch shortcut did not request multiplayer fists");
            in.camera.setOrientation(-90,0); authoritative.yaw=-90; authoritative.pitch=0;
            auto physics=std::make_shared<viewer::PhysicsWorld>(); viewer::PlayerBody body(physics,1.7f);
            viewer::FPSController controller; controller.restoreMovement(authoritative.movement);
            body.follow(controller.eyePosition(),{0,0,-1},true);
            idleFists=body.pose();
            body.punch({0,0,-1});
            const auto start=body.fistPosition(true);
            for (int n=0;n<20 && glm::distance(start,body.fistPosition(true))<.3f;++n)
                physics->step(1.f/60,[&](float step){body.beforeStep(step);},[&](float){body.afterStep();});
            punchPose=body.pose();
            authoritative.slot=static_cast<std::uint8_t>(viewer::punchSlot);
            authoritative.loaded=authoritative.reserve=0; authoritative.melee=punchPose; ++authoritative.shots;
            break;
        }
        case 31:
            require(!in.canScope,"Confirmed fists enabled scope"); capture("fists-punch");
            punchEye = in.camera.position();
            authoritative.melee={};
            break;
        case 32:
            require(differences(30,31)>500,"Confirmed physical hands did not render in first person");
            authoritative.melee=punchPose; ++authoritative.shots;
            break;
        case 33:
            capture("fists-punch-confirmed-again");
            require(glm::distance(in.camera.position(), punchEye) < .001f,
                    "Scripted on-foot state moved the camera between identical punch poses");
            require(differences(30,32)<100,"Confirmed punches created firearm recoil or muzzle lighting");
            authoritative.slot=viewer::handlingSlot;
            break;
        case 34: {
            require(differences(31,33,0,frameWidth/2)>500 && differences(31,33,frameWidth/2)>500 &&
                    differences(30,33)>500,
                    "Object handling must replace the physical fists with open hands");
            authoritative.slot=viewer::punchSlot; key(window,GLFW_KEY_2,0,GLFW_PRESS,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            // A render frame can be shorter than a command tick. Consume the
            // hand cancellation before the server confirms the pistol.
            const auto draw = command(in, window, false, 0);
            require(draw.cancelInteraction && !draw.left && !draw.preserveEquippedSlot && draw.slot == 0,
                    "Selecting the pistol must cancel handling without firing");
            authoritative.slot=0; authoritative.melee={};
            break;
        }
        case 35:
            capture("pistol-after-fists");
            require(differences(31,34)>500,"Equipping a firearm after fists lost its model");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            require(command(in,window,false,0).left,"A fresh physical press must produce firing input");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            authoritative.slot=4; authoritative.loaded=0;
            authoritative.reloadRemaining=.5f; authoritative.reloadDuration=1;
            break;
        case 36:
            require(in.rightHeld && in.suppressRightUntilRelease && !command(in, window, false, 0).right,
                    "Grenade autoload must suppress a physically held secondary button");
            require(in.weaponReloading && in.leftHeld && in.suppressLeftUntilRelease && !command(in,window,false,0).left,
                    "Confirmed grenade autoload must latch suppression for the physically held throw button");
            authoritative.reloadRemaining=authoritative.reloadDuration=0; authoritative.loaded=1;
            break;
        case 37:
            require(in.rightHeld && in.suppressRightUntilRelease && !command(in, window, false, 0).right,
                    "Autoload completion must require a physical secondary release");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            require(!in.weaponReloading && in.leftHeld && in.suppressLeftUntilRelease && !command(in,window,false,0).left,
                    "Autoload completion must not turn a held throw button into a fresh press");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            require(command(in,window,false,0).left,"Physical release and repress must rearm firing after autoload");
            key(window,GLFW_KEY_R,0,GLFW_PRESS,0);
            {
                const auto reloading=command(in,window,false,0);
                require(reloading.reload && !reloading.left && in.suppressLeftUntilRelease,
                        "Requesting reload while physically holding fire must require a release");
            }
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            authoritative.weaponSwitchRemaining=.5f; authoritative.weaponSwitchDuration=1;
            break;
        case 38:
            require(in.weaponSwitching && in.leftHeld && in.suppressLeftUntilRelease && !command(in,window,false,0).left,
                    "Confirmed switching must retain the physical-release requirement");
            authoritative.weaponSwitchRemaining=authoritative.weaponSwitchDuration=0;
            break;
        case 39:
            require(!in.weaponSwitching && in.leftHeld && !command(in,window,false,0).left,
                    "Switch completion must not rearm a physically held click");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);
            require(command(in,window,false,0).left,"A fresh click after switch completion must fire");
            button(window,GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);
            for (const bool wheel : {false, true}) {
                button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
                button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
                if (wheel) scroll(window, 0, 1);
                else key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
                const auto selecting = command(in, window, false, 0);
                require(in.actionSelection.open() && in.slot == in.equippedSlot && !selecting.left && selecting.right,
                        "Held fire must not confirm selection or block the secondary action");
                key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
                const auto held = command(in, window, false, 0);
                require(!held.left && held.right,
                        "Cancelling the selector must preserve the secondary action and primary release requirement");
                button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
                button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            }
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
            require(in.wheelOpen && !in.actionSelection.open(), "Middle mouse did not open the command wheel");
            break;
        case 40: {
            capture("command-wheel-center");
            const auto yaw = in.camera.yawDegrees(), pitch = in.camera.pitchDegrees();
            in.firstMouse = false; in.lastX = in.lastY = 100;
            mouse(window, 100, 0);
            require(in.camera.yawDegrees() == yaw && in.camera.pitchDegrees() == pitch &&
                    multiplayer::signalWheelSelection(in.wheelOffset) == multiplayer::SignalKind::Danger,
                    "Command wheel moved the camera or selected the wrong sector");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            key(window, GLFW_KEY_R, 0, GLFW_PRESS, 0);
            scroll(window, 0, -1);
            const auto suppressed = command(in, window, false, 0);
            require(!suppressed.left && !suppressed.right && !suppressed.reload && !in.actionSelection.open(),
                    "Wheel passed fire, scope, reload or hotbar input through");
            break;
        }
        case 41: {
            capture("command-wheel-danger");
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
            const auto sent = command(in, window, false, 0);
            require(!in.wheelOpen && sent.signal == multiplayer::SignalKind::Danger && !sent.left &&
                    command(in, window, false, 0).signal == multiplayer::SignalKind::None,
                    "Release must send one command and keep held firing suppressed");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            command(in, window, false, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            require(command(in, window, false, 0).left, "Fresh click did not rearm after the wheel closed");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
            require(command(in, window, false, 0).signal == multiplayer::SignalKind::None, "Center release sent a command");
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
            in.wheelOffset = {100, 60};
            break;
        }
        case 42:
            capture("command-wheel-move");
            key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
            require(!in.wheelOpen && !in.leave && command(in, window, false, 0).signal == multiplayer::SignalKind::None,
                    "Escape must cancel the wheel before leaving the session");
            {
                const std::array<glm::vec2, 5> pageOffsets{{{0, -190}, {181, -59}, {112, 154}, {-112, 154}, {-181, -59}}};
                int width, height; glfwGetWindowSize(window, &width, &height);
                const float scale = std::min(width / 1280.f, height / 720.f);
                for (std::size_t i = 0; i < pageOffsets.size(); ++i) {
                    button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
                    in.firstMouse = false; in.lastX = in.lastY = 0;
                    mouse(window, pageOffsets[i].x * scale, pageOffsets[i].y * scale);
                    button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
                    button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
                    button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
                    require(!in.wheelOpen && in.hudScreen == static_cast<viewer::HudScreen>(i + 1) &&
                            glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL &&
                            in.pendingSignal == multiplayer::SignalKind::None && in.firstMouse,
                            "Outer ring release must open the requested page and restore its pointer");
                    const auto pageCommand = command(in, window, false, 0);
                    require(!pageCommand.left && !pageCommand.right && !pageCommand.reload &&
                            pageCommand.signal == multiplayer::SignalKind::None && pageCommand.movement.forward == 0,
                            "Page selection leaked gameplay input or a team ping");
                    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
                    require(in.hudScreen == viewer::HudScreen::Gameplay && !in.leave &&
                            glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_DISABLED &&
                            !command(in, window, false, 0).left && !command(in, window, false, 0).right,
                            "Closing a radial page must resume gameplay with held buttons suppressed");
                    button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
                    button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
                    command(in, window, false, 0);
                }
                button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
                in.wheelOffset = {0, -1000};
                in.firstMouse = false; in.lastX = in.lastY = 0;
                mouse(window, 0, -1000 * scale);
                require(std::abs(glm::length(in.wheelOffset) - viewer::commandPageOuterRadius) < .01f,
                        "Wheel aim must clamp at the outer page ring");
                key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
                button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
                require(in.hudScreen == viewer::HudScreen::Gameplay && !in.wheelOpen && !in.leave &&
                        in.pendingSignal == multiplayer::SignalKind::None,
                        "Cancelling an outer page selection must keep gameplay open without a ping");
            }
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
            require(!in.wheelOpen && in.pendingSignal == multiplayer::SignalKind::None,
                    "Opening inventory did not cancel the wheel");
            key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_PRESS, 0);
            focus(window, GLFW_FALSE);
            button(window, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_RELEASE, 0);
            require(!in.wheelOpen && in.pendingSignal == multiplayer::SignalKind::None,
                    "Focus loss submitted a command");
            syncCursor(window, in);
            require(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL,
                    "A background frame recaptured the cursor");
            {
                const auto view = in.camera.view();
                mouse(window, 20, 25);
                focus(window, GLFW_TRUE);
                mouse(window, 800, 600);
                require(in.capture && glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_DISABLED &&
                        in.camera.view() == view, "Refocusing must resume mouse look without a camera jump");
            }
            // Drain wheel cancellation before the next scripted physical press.
            // A fast rendered frame need not contain a fixed-step command tick.
            {
                const auto afterFocus = command(in, window, false, 0);
                require(!afterFocus.left && !afterFocus.right && afterFocus.signal == multiplayer::SignalKind::None,
                        "Cancelling the wheel must deliver an idle command before scoped input resumes");
            }
            authoritative.slot = 3; authoritative.loaded = 2;
            authoritative.yaw = -90; authoritative.pitch = 0;
            in.camera.setOrientation(-90, 0);
            break;
        case 43:
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            require(in.camera.viewMode() == viewer::Camera::ViewMode::zoom10,
                    "Scoped local firing fixture did not enter sniper scope");
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            break;
        case 44:
            capture("sniper-before-local-shot");
            localFireCommand = 0; localFireSlot = 3;
            shotsBeforeLocalFire = authoritative.shots;
            holdFireAcknowledgement = true;
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            break;
        case 45: {
            require(localFireCommand && authoritative.shots == shotsBeforeLocalFire &&
                    in.weaponMotion.pose(3, localFireSeconds).offset.z > 0,
                    "Scoped recoil waited for server acknowledgement");
            require(in.camera.viewMode() == viewer::Camera::ViewMode::zoom10,
                    "Local firing left the sniper scope");
            const viewer::WeaponMotion resting;
            const auto baseline = resting.aimCamera(in.camera, 3, localFireSeconds, true);
            const auto recoiling = in.weaponMotion.aimCamera(in.camera, 3, localFireSeconds, true);
            const auto outgoing = command(in, window, false, localFireSeconds);
            require(glm::distance(baseline.direction(), recoiling.direction()) > .0001f,
                    "Immediate local recoil did not move the scoped aim beyond the same-time sway");
            require(outgoing.pitch == recoiling.pitchDegrees() && outgoing.movement.yawDegrees == recoiling.yawDegrees() &&
                    in.camera.yawDegrees() == authoritative.yaw && in.camera.pitchDegrees() == authoritative.pitch,
                    "Scoped local recoil disagreed with sent aim or accumulated into mouse orientation");
            capture("sniper-local-recoil");
            std::this_thread::sleep_for(std::chrono::milliseconds(750));
            break;
        }
        case 46:
            require(in.weaponMotion.pose(3, sessionSeconds()).offset.z == 0,
                    "Scoped recoil did not recover before its delayed acknowledgement");
            ++authoritative.shots; --authoritative.loaded;
            holdFireAcknowledgement = false;
            break;
        case 47: {
            require(authoritative.resolved >= localFireCommand && in.weaponMotion.pose(3, sessionSeconds()).offset.z == 0,
                    "Delayed sniper acknowledgement replayed local recoil");
            const double now = sessionSeconds();
            const viewer::WeaponMotion resting;
            const auto baseline = resting.aimCamera(in.camera, 3, now, true);
            const auto acknowledged = in.weaponMotion.aimCamera(in.camera, 3, now, true);
            require(glm::distance(baseline.direction(), acknowledged.direction()) < .000001f,
                    "Delayed sniper acknowledgement applied another kick to scoped aim");
            capture("sniper-local-acknowledged");
            key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
            break;
        }
        case 48: clickTab(300); break;
        case 49: require(in.hudScreen == viewer::HudScreen::Skills, "Inventory tab click did not reach the client's Skills input state"); break;
        case 50: clickTab(475); break;
        case 51: require(in.hudScreen == viewer::HudScreen::Health, "Skills page must forward tab clicks to Health"); break;
        case 52: clickTab(680); break;
        case 53: require(in.hudScreen == viewer::HudScreen::Map, "Health page must forward tab clicks to Map"); break;
        case 54: clickTab(80); break;
        case 55: require(in.hudScreen == viewer::HudScreen::Inventory, "Map tab click did not return to Inventory"); break;
        case 56: clickTab(80); break;
        case 57:
            require(in.hudScreen == viewer::HudScreen::Inventory, "Clicking the active inventory tab closed the menu");
            key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
            require(in.hudScreen == viewer::HudScreen::Gameplay && !in.leave, "Escape after tab navigation must close the menu");
            authoritative.weaponSwitchRemaining = .5f;
            authoritative.weaponSwitchDuration = 1;
            break;
        case 58:
            require(in.weaponSwitching && in.camera.viewMode() == viewer::Camera::ViewMode::original,
                    "Authoritative switch start must drop the scope before the slot changes");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            require(in.camera.viewMode() == viewer::Camera::ViewMode::original,
                    "Scope must stay down while switching weapons");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            authoritative.weaponSwitchRemaining = authoritative.weaponSwitchDuration = 0;
            authoritative.slot = viewer::stakeSlot;
            break;
        case 59:
            require(in.equippedSlot == viewer::stakeSlot && !in.weaponSwitching,
                    "Stake click regression must use the equipped, ready stake");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            break;
        case 60:
            if (!stakeClickSent) { --frame; break; }
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            // Compare a fresh equip to an empty frame from the same camera.
            // Adjacent active poses would still be blending on the first frame.
            authoritative.slot=viewer::punchSlot;
            authoritative.melee={};
            break;
        case 61:
            authoritative.melee=idleFists;
            break;
        case 62: {
            capture("fists-at-rest");
            const auto current=frames.size()-1;
            require(differences(current-1,current,0,frameWidth/2)>500 &&
                    differences(current-1,current,frameWidth/2)>500,
                    "Equipping Punch must show both fists before the first strike");
            key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
            break;
        }
        case 63: clickHud(420, 312); break; // Select 250 m.
        case 64:
            checkSavedSettings(in, 250, 0);
            key(window, GLFW_KEY_F7, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F7, 0, GLFW_RELEASE, 0);
            require(in.distantSceneCache, "F7 escaped the Settings screen");
            key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F7, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F7, 0, GLFW_REPEAT, 0);
            key(window, GLFW_KEY_F7, 0, GLFW_RELEASE, 0);
            break;
        case 65:
            checkSavedSettings(in, 0, 0);
            key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
            break;
        case 66: clickHud(1082, 187); break; // The reopened menu must retain F7's change.
        case 67:
            checkSavedSettings(in, 0, 3);
            key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
            key(window, GLFW_KEY_F7, 0, GLFW_PRESS, 0);
            break;
        case 68:
            checkSavedSettings(in, 1000, 3);
            authoritative.slot = 0; authoritative.loaded = 12; authoritative.melee = {};
            break;
        case 69:
            capture("pistol-ready");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            require(in.aiming(), "Pistol aim did not start after restoring focus");
            break;
        case 70: case 71: case 72: case 73:
            // The client caps each frame delta at 100 ms. Allow a complete raise.
            std::this_thread::sleep_for(std::chrono::milliseconds(70));
            break;
        case 74:
            capture("pistol-aimed");
            require(differences(frames.size()-6,frames.size()-1)>1500, "Held aim did not lift the pistol into view");
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            button(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            break;
        case 75:
            // Frame 74 may have issued no fixed-step command. The first
            // tick after its wait must carry the pending click.
            break;
        case 76:
            require(aimedShot && aimedShot->firearm.raise == 1 && glm::length(aimedShot->firearm.slope) > 0 &&
                    aimedShot->firearmShot->scope == 0 && aimedShot->pitch == in.camera.pitchDegrees() &&
                    aimedShot->movement.yawDegrees == in.camera.yawDegrees(),
                    "Aimed shot lost the raised sight or moved the mouse camera");
            button(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
            selectionAcknowledgements(window);
            glfwSetWindowShouldClose(window, true);
            break;
    }
    // These scripted changes can arrive before the next prediction tick.
    // Let the real selector reconcile them, including the carried instance.
    authoritative.equippedItem = authoritative.slot < viewer::weaponIds.size() ? fixtureIds.at(viewer::weaponIds[authoritative.slot]) : 0;
    if (!holdFireAcknowledgement) authoritative.resolved = latestCommand;
    Snapshot snapshot; snapshot.tick = static_cast<std::uint64_t>(frame++);
    snapshot.players.push_back(authoritative);
    if (car) snapshot.vehicles.push_back(*car);
    if (frame == 2) return {{testConnection, Welcome{1}}, {testConnection, snapshot}};
    return {{testConnection, snapshot}};
}
} // namespace multiplayer

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwTerminate();
    try {
        require(argc == 3 || (argc == 4 && std::string(argv[3]) == "--scaled"), "Expected test map and fixture directory, optionally --scaled");
        scaledDisplay = argc == 4;
        if (scaledDisplay) frameHeight = 800;
        fixture = argv[2];
        std::filesystem::create_directories(fixture);
        const std::filesystem::path source(MP_ROOT);
        const auto copy = std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing;
        std::filesystem::copy(source / "storage", fixture / "storage", copy);
        std::filesystem::copy(source / "vehicles", fixture / "vehicles", copy);
        std::filesystem::copy(source / "skills", fixture / "skills", copy);
        std::filesystem::copy_file(source / "skills.toml", fixture / "skills.toml", std::filesystem::copy_options::overwrite_existing);
        std::filesystem::copy_file(source / "doors.toml", fixture / "doors.toml", std::filesystem::copy_options::overwrite_existing);
        std::filesystem::copy(source / "shaders", fixture / "shaders", copy);
        std::filesystem::copy(source / "ui", fixture / "ui", copy);
        std::filesystem::create_directories(fixture / "assets/player");
        for (const auto* file : {"locomotion.json","seats.json"})
            std::filesystem::copy_file(source / "assets/player" / file,fixture / "assets/player" / file,
                                       std::filesystem::copy_options::overwrite_existing);
        std::filesystem::create_directories(fixture / "assets/pigeon");
        std::filesystem::copy_file(source / "assets/pigeon/flock.json", fixture / "assets/pigeon/flock.json",
                                   std::filesystem::copy_options::overwrite_existing);

        const auto icons = source / "data/assets/game-icons/hud";
        if (std::filesystem::is_directory(icons)) {
            std::filesystem::create_directories(fixture / "data/assets/game-icons");
            std::filesystem::copy(icons, fixture / "data/assets/game-icons/hud", copy);
        }
        std::filesystem::create_directories(fixture / "multiplayer/client");
        for (const auto* shader : {"players.vert", "players.frag", "character_fabric.glsl"})
            std::filesystem::copy_file(source / "multiplayer/client" / shader, fixture / "multiplayer/client" / shader,
                                       std::filesystem::copy_options::overwrite_existing);
        std::ofstream(fixture / "inventory.toml") <<
            "equipped='pistol'\n[weapons]\npistol=0\nsubmachine_gun=0\nsniper=0\nshotgun=0\nhe_grenade=1\nstake=0\n"
            "[ammo]\n"
            "[hotbar]\n0='skill:object_handling'\n1='skill:punch'\n2='pistol'\n3='submachine_gun'\n4='shotgun'\n5='sniper'\n6='he_grenade'\n7='skill:kick'\n"
            "[placements.pistol]\nstorage='body/hip_holster/holster'\nx=0\ny=0\n"
            "[placements.he_grenade]\nstorage='body/tactical_vest/lower_right'\nx=0\ny=0\n"
            "[placements.submachine_gun]\nstorage='backpack/tactical_backpack/main'\nx=0\ny=0\n"
            "[placements.shotgun]\nstorage='backpack/tactical_backpack/main'\nx=3\ny=0\n"
            "[placements.sniper]\nstorage='backpack/tactical_backpack/main'\nx=0\ny=2\n"
            "[placements.stake]\nstorage='backpack/tactical_backpack/main'\nx=7\ny=0\n";
        fixtureIds = viewer::loadoutItemIds(fixture);
        multiplayer::Options options; options.map = argv[1]; options.dayNight.dayLengthSeconds = 0;
        options.trees = options.forests = false; options.zombieCount = 0;
        multiplayer::Scene scene(options);
        viewer::FPSController controller;
        require(controller.spawn(scene.spawnEye, *scene.collision), "Cannot spawn weapon test player");
        authoritative.id = 1; authoritative.movement = controller.movementState();
        // Script the same safe exit that the authoritative server chooses.
        // Restoring the original spawn would put walking feet inside this car;
        // normal command ACKs would then repeatedly trigger local depenetration.
        scene.vehicles->add(authoritative.movement.feet + glm::vec3(0, .8f, 0));
        const auto exits = viewer::vehicleExits(*scene.vehicles, 0, *scene.collision, controller.config(), 1);
        require(!exits.empty(), "Weapon fixture car has no supported passenger exit");
        viewer::FPSController exiting;
        require(exiting.spawn(exits.front() + glm::vec3(0, exiting.eyeHeight(), 0), *scene.collision),
                "Cannot place scripted player outside the fixture car");
        onFootAfterExit = exiting.movementState();
        char program[] = "client", noTrees[] = "--no-trees", count[] = "--zombie-count", zero[] = "0";
        char hidden[] = "--hidden", dayLength[] = "--day-length", noAudio[] = "--no-audio";
        // The final scripted frame closes the window. CTest bounds the whole run,
        // including startup, so a slow renderer cannot cut the script short.
        std::vector<char*> args{program, argv[1], noTrees, count, zero, hidden, dayLength, zero};
        if (scaledDisplay) args.push_back(noAudio);
        auto clientOptions = multiplayer::parseOptions(static_cast<int>(args.size()), args.data(), false);
        require(clientOptions.audio != scaledDisplay, "Client audio option did not match its test variant");
        clientOptions.settingsFile = fixture / "live-settings.toml";
        clientOptions.audioSettings.volume = .35f;
        clientOptions.graphics.windowMode = viewer::WindowMode::Windowed; // Fixed 1280x720 for unscaled captures.
        const auto releaseWindow = [](GLFWwindow* window) { if (window) { glfwDestroyWindow(window); glfwTerminate(); } };
        std::unique_ptr<GLFWwindow, decltype(releaseWindow)> sharedWindow(nullptr, releaseWindow);
        int expectedGLSL = 330;
        if (scaledDisplay) {
            clientOptions.graphics.windowMode = viewer::WindowMode::Fullscreen;
            clientOptions.graphics.resolution = 0;
            sharedWindow.reset(multiplayer::createClientWindow(clientOptions));
            require(glfwGetWindowMonitor(sharedWindow.get()) == nullptr, "Hidden fullscreen capture occupied the monitor");
            const int major = glfwGetWindowAttrib(sharedWindow.get(), GLFW_CONTEXT_VERSION_MAJOR);
            const int minor = glfwGetWindowAttrib(sharedWindow.get(), GLFW_CONTEXT_VERSION_MINOR);
            const auto* glsl = reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION));
            if ((major > 4 || (major == 4 && minor >= 3)) && glsl && std::stof(glsl) >= 4.30f) expectedGLSL = 430;
            glfwSetWindowSize(sharedWindow.get(), frameWidth, frameHeight);
            glfwPollEvents();
            clientOptions.screenshot = fixture / "scaled-window.ppm";
        } else clientOptions.openGLOverride = viewer::OpenGLVersion::GL33;
        // Check what the driver actually compiles for auto and the 3.3 override,
        // even on drivers that supply a newer Core context for both requests.
        std::ofstream(fixture / "ui/hud.vert", std::ios::app)
            << "\n#if __VERSION__ != " << expectedGLSL << "\n#error Wrong HUD shader target\n#endif\n";
        viewer::saveSettings(clientOptions.settingsFile, {clientOptions.graphics, clientOptions.audioSettings});
        require(multiplayer::runClientSession(clientOptions, sharedWindow.get()) == 0 && frame == 77 && stakeClickSent,
                "Graphical client did not finish all weapon, command wheel, page-tab and live settings checks");
        if (scaledDisplay) {
            std::ifstream screenshot(clientOptions.screenshot);
            std::string magic; int width = 0, height = 0;
            screenshot >> magic >> width >> height;
            require(magic == "P6" && width == frameWidth && height == frameHeight,
                    "Upscaled screenshot did not preserve native GUI resolution");
            const auto& pixels = frames.front();
            require(pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 0,
                    "Different scene/window aspects did not leave an undistorted fitted scene");
        }
        const std::array<std::size_t, 5> weaponFrames{1, 3, 4, 5, 12};
        for (std::size_t a = 0; a < weaponFrames.size(); ++a)
            for (std::size_t b = a+1; b < weaponFrames.size(); ++b)
                require(differences(weaponFrames[a], weaponFrames[b]) > 500,
                        "Server-confirmed weapon models must produce distinct frames");
        std::cout << "Multiplayer weapons, driving, focus, cursor and minimization checks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
