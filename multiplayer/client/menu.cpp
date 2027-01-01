#include "menu.hpp"
#include "scene_preload.hpp"
#include "menu_view.hpp"
#include "character_creation.hpp"
#include "character_library.hpp"
#include "window.hpp"
#include "resources.hpp"
#include "audio.hpp"
#include "day_night.hpp"
#include "opengl.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <iostream>

namespace multiplayer {
namespace {
GameMenu& menu(GLFWwindow* window) { return *static_cast<GameMenu*>(glfwGetWindowUserPointer(window)); }
}
GameMenu::GameMenu(const Options& defaults, bool captureUnavailable) : captureUnavailable_(captureUnavailable) {
    window_ = createClientWindow(defaults);
    try {
        glfwSwapInterval(1);
        view_ = std::make_unique<MenuView>(resourceRoot() / "ui");
        view_->configureHost(defaults, {resourceRoot() / "scenarios", defaults.map.parent_path() / "scenarios",
            defaults.map.parent_path().parent_path() / "scenarios"});
        port = std::to_string(defaults.port); address = defaults.address;
    } catch (...) {
        glfwDestroyWindow(window_); glfwTerminate(); throw;
    }
}
GameMenu::~GameMenu() {
    view_.reset();
    characterCreation_.reset();
    glfwDestroyWindow(window_); glfwTerminate();
}
void GameMenu::handleCommand() {
    const auto command = view_->takeCommand();
    // Keep an error visible even if the player toggled and pressed Back together.
    if (subpage_ == MenuScreen::Settings && !savePrivacyChange()) return;
    switch (command) {
    case MenuCommand::SinglePlayer:
    case MenuCommand::Host:
    case MenuCommand::ContinueSinglePlayer:
    case MenuCommand::ContinueHost:
        setupMode_ = command == MenuCommand::SinglePlayer || command == MenuCommand::ContinueSinglePlayer ?
            GameMode::SinglePlayer : GameMode::Host;
        launchOptions_.reset();
        status_.clear();
        glfwSetWindowTitle(window_, setupMode_ == GameMode::SinglePlayer ? "Godollo | Single player" : "Godollo | Host game");
        break;
    case MenuCommand::StartHost:
        try {
            launchOptions_.reset();
            status_ = "Preparing scenario...";
            draw(status_);
            auto options = view_->hostOptions(setupMode_ == GameMode::SinglePlayer);
            status_.clear();
            if (prepareCharacter()) {
                launchOptions_ = std::move(options);
                choice_ = setupMode_;
            }
        } catch (const std::exception& error) { status_ = error.what(); }
        break;
    case MenuCommand::Join: if (prepareCharacter()) choice_ = GameMode::Join; break;
    case MenuCommand::Quit: choice_ = GameMode::Quit; break;
    case MenuCommand::Settings: openSettings(); break;
    case MenuCommand::Character:
        subpage_ = MenuScreen::Character;
        glfwSetWindowTitle(window_, "Godollo | Characters");
        break;
    case MenuCommand::Back:
        if (subpage_ == MenuScreen::Character) leaveCharacterCreation();
        else {
            subpage_.reset();
            setupMode_ = GameMode::Menu;
            status_.clear();
            glfwSetWindowTitle(window_, "Godollo | Choose a game mode");
        }
        break;
    case MenuCommand::Cancel: cancelled_ = true; break;
    case MenuCommand::None: break;
    }
}
void GameMenu::openSettings() {
    subpage_ = MenuScreen::Settings;
    glfwSetWindowTitle(window_, "Godollo | Settings");
    status_.clear();
    try {
        privacy_ = viewer::loadPrivacySettings(viewer::privacySettingsPath());
        view_->setGenerateCrashDumps(privacy_.generateCrashDumps);
        if (captureUnavailable_) status_ = "Crashpad could not start. No dump will be saved this session.";
    } catch (const std::exception& error) {
        std::cerr << "Privacy settings: " << error.what() << '\n';
        privacy_.generateCrashDumps = false;
        view_->setGenerateCrashDumps(false, false);
        status_ = "Could not read userdata/privacy.toml. Crash dumps are disabled.";
    }
}
bool GameMenu::savePrivacyChange() {
    const bool enabled = view_->generateCrashDumps();
    if (enabled == privacy_.generateCrashDumps) return true;
    try {
        viewer::savePrivacySettings(viewer::privacySettingsPath(), {enabled});
        privacy_.generateCrashDumps = enabled;
        status_.clear();
        return true;
    } catch (const std::exception& error) {
        std::cerr << "Privacy settings: " << error.what() << '\n';
        view_->setGenerateCrashDumps(privacy_.generateCrashDumps);
        status_ = "Could not save your privacy setting. The previous choice is still in effect.";
        return false;
    }
}
CharacterCreation* GameMenu::characters() {
    if (!characterCreation_) characterCreation_=std::make_unique<CharacterCreation>();
    return characterCreation_.get();
}
bool GameMenu::prepareCharacter() {
    try {
        const auto selected = characterSelection(characterProfilePath());
        if (selected.profile) {
            try {
                readCharacterProfileInfo(*selected.profile);
                return true;
            } catch (const std::exception& error) {
                std::cerr << "Active character unavailable. " << error.what() << '\n';
            }
        }
        view_->editCharacter(*characters());
        status_ = "Create or choose a character before playing.";
        subpage_ = MenuScreen::Character; glfwSetWindowTitle(window_, "Godollo | Characters");
    } catch (const std::exception& error) { status_ = error.what(); }
    return false;
}
void GameMenu::leaveCharacterCreation() {
    subpage_.reset();
    if (characterCreation_) characterCreation_->releasePointer();
    glfwSetWindowTitle(window_, setupMode_ == GameMode::SinglePlayer ? "Godollo | Single player" :
        setupMode_ == GameMode::Host ? "Godollo | Host game" : "Godollo | Choose a game mode");
}
bool GameMenu::closed() const { return glfwWindowShouldClose(window_); }
ServerOptions GameMenu::hostOptions() {
    // A generated course is prepared once when Start is activated, then handed to the server.
    if (launchOptions_) return *launchOptions_;
    return view_->hostOptions(setupMode_ == GameMode::SinglePlayer);
}
void GameMenu::callbacks() {
    glfwSetWindowIconifyCallback(window_, nullptr);
    glfwSetWindowUserPointer(window_, this); glfwSetKeyCallback(window_, key);
    glfwSetCharCallback(window_, character); glfwSetMouseButtonCallback(window_, click);
    glfwSetCursorPosCallback(window_, pointer); glfwSetWindowFocusCallback(window_, focus);
    glfwSetScrollCallback(window_, scroll);
    glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    double x = 0, y = 0; glfwGetCursorPos(window_, &x, &y); pointer(window_, x, y);
}
void GameMenu::key(GLFWwindow* window, int code, int, int action, int mods) { menu(window).view_->key(code, action, mods); }
void GameMenu::character(GLFWwindow* window, unsigned int c) { menu(window).view_->character(c); }
void GameMenu::scroll(GLFWwindow* window, double, double y) { menu(window).view_->wheel(float(y)); }
void GameMenu::click(GLFWwindow* window, int button, int action, int mods) {
    if (button != GLFW_MOUSE_BUTTON_LEFT && button != GLFW_MOUSE_BUTTON_RIGHT) return;
    double x = 0, y = 0; glfwGetCursorPos(window, &x, &y); pointer(window, x, y);
    menu(window).view_->button(button == GLFW_MOUSE_BUTTON_LEFT ? 0 : 1, action == GLFW_PRESS, mods);
}
void GameMenu::pointer(GLFWwindow* window, double x, double y) {
    int width = 0, height = 0; glfwGetWindowSize(window, &width, &height);
    if (width > 0 && height > 0) menu(window).view_->pointer(float(x) / width, float(y) / height);
}
void GameMenu::focus(GLFWwindow* window, int focused) {
    if (!focused) {
        auto& self = menu(window);
        self.view_->focusLost();
        if (self.characterCreation_) self.characterCreation_->releasePointer();
    }
}
GameMode GameMenu::choose(const std::string& message, const Options& defaults, ScenePreload& preload) {
    choice_ = GameMode::Menu; cancelled_ = false;
    view_->connection(port, address); callbacks();
    status_ = message;
    // Keep the title's OpenAL context strictly inside this visit. A session
    // creates its own audio and can still ask us for loading-screen draws.
    std::unique_ptr<viewer::AudioSystem> ambience;
    std::uint32_t strike = 0;
    glfwSetWindowTitle(window_, setupMode_ == GameMode::SinglePlayer ? "Godollo | Single player" :
        setupMode_ == GameMode::Host ? "Godollo | Host game" : "Godollo | Choose a game mode");
    while (!closed() && choice_ == GameMode::Menu) {
        glfwPollEvents();
        if (subpage_ == MenuScreen::Character) {
            try {
                view_->editCharacter(*characters());
            }
            catch (const std::exception& error) {
                status_ = error.what(); std::cerr << "Characters: " << status_ << '\n';
                leaveCharacterCreation();
            }
        }
        const auto weather = draw(status_);
        if (weather == MenuWeather::Silent) ambience.reset();
        else if (weather == MenuWeather::NoFrame) {
            // A minimized window keeps the context and the rain playhead.
            if (ambience) ambience->updateWindow(glfwGetWindowAttrib(window_, GLFW_ICONIFIED) != 0);
        } else if (defaults.audio && defaults.audioSettings.volume > 0) {
            if (!ambience) {
                viewer::AudioOptions options;
                options.directory = audioDirectory();
                options.rain = true;
                options.gain = defaults.audioSettings.volume;
                options.sessionLocked = viewer::desktopSessionLock();
                options.effectVoices = options.zombieVoices = 0;
                ambience = std::make_unique<viewer::AudioSystem>(options);
            }
            ambience->updateWindow(false);
            // Distant thunder arrives about 3.5 s after the displayed strike.
            if (weather == MenuWeather::Lightning)
                ambience->lightning({0x80000000u | (++strike & 0xffffu), 1.f});
            ambience->update();
        }
        handleCommand();
        if (choice_ == GameMode::Menu && !closed()) {
            // The first frame is already on screen. Never resolve a host draft
            // by launching it (that could create a save or generate a race).
            const auto map = setupMode_ == GameMode::Menu ? defaults.map : view_->preloadMap();
            const auto trees = !map.empty() && defaults.trees ?
                viewer::vegetationPaths(defaults.vegetation, map, resourceRoot() / "forest_patches.json").trees :
                std::filesystem::path{};
            preload.request(map, trees);
        }
        glfwWaitEventsTimeout(.016);
    }
    view_->stopBackground();
    return closed() ? GameMode::Quit : choice_;
}
bool GameMenu::progress(const std::string& message) {
    callbacks(); glfwPollEvents(); draw(message, MenuScreen::Loading); handleCommand();
    return !closed() && !cancelled_;
}
bool GameMenu::waitWhileHosting(const std::string& message, const std::function<void()>& checkServer) {
    cancelled_ = false;
    callbacks();
    glfwSetWindowTitle(window_, "Godollo | Server running");
    while (!closed()) {
        checkServer();
        draw(message, MenuScreen::HostingOnly);
        const auto action = view_->takeCommand();
        if (action == MenuCommand::Join) return true;
        if (action == MenuCommand::Cancel) return false;
        glfwWaitEventsTimeout(.05);
    }
    return false;
}
MenuWeather GameMenu::draw(const std::string& message, std::optional<MenuScreen> screen) {
    int width = 0, height = 0;
    if (!glfwGetWindowAttrib(window_, GLFW_ICONIFIED)) glfwGetFramebufferSize(window_, &width, &height);
    if (width <= 0 || height <= 0) {
        // The menu and hosting loops already wait for events between draws.
        if (screen == MenuScreen::Loading) glfwWaitEventsTimeout(1.0 / 60);
        return MenuWeather::NoFrame;
    }
    const bool depth = glIsEnabled(GL_DEPTH_TEST), cull = glIsEnabled(GL_CULL_FACE), blend = glIsEnabled(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // A session may have deleted its still-current shader. Unbind it before
    // the UI backend saves/restores GL state, so it never restores a dead name.
    glUseProgram(0); glBindVertexArray(0); glBindBuffer(GL_ARRAY_BUFFER, 0);
    glViewport(0, 0, width, height);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
    glDepthMask(GL_TRUE); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearDepth(1);
    glClearColor(.025f,.04f,.055f,1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!screen) screen = subpage_.value_or(setupMode_ == GameMode::SinglePlayer ? MenuScreen::SinglePlayer :
        setupMode_ == GameMode::Host ? MenuScreen::Host : MenuScreen::Choose);
    const auto weather = view_->draw(*screen, message, characterCreation_ ? characterCreation_->faceName() : "", width, height);
    port = view_->port(); address = view_->address();
    glfwSwapBuffers(window_);
    if (depth) glEnable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE);
    if (blend) glEnable(GL_BLEND);
    return weather;
}
} // namespace multiplayer
