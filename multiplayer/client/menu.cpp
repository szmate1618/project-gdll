#include "menu.hpp"
#include "scene_preload.hpp"
#include "menu_view.hpp"
#include "character_creation.hpp"
#include "window.hpp"
#include "resources.hpp"
#include "opengl.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <iostream>

namespace multiplayer {
namespace {
GameMenu& menu(GLFWwindow* window) { return *static_cast<GameMenu*>(glfwGetWindowUserPointer(window)); }
}
GameMenu::GameMenu(const Options& defaults) {
    window_ = createClientWindow(defaults.display, defaults.hidden);
    try {
        glfwMakeContextCurrent(window_); glfwSwapInterval(1); viewer::initializeOpenGL();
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
    case MenuCommand::Character:
        creating_ = true;
        glfwSetWindowTitle(window_, "Godollo | Characters");
        break;
    case MenuCommand::Back:
        if (creating_) leaveCharacterCreation();
        else { setupMode_ = GameMode::Menu; status_.clear(); glfwSetWindowTitle(window_, "Godollo | Choose a game mode"); }
        break;
    case MenuCommand::Cancel: cancelled_ = true; break;
    case MenuCommand::None: break;
    }
}
bool GameMenu::prepareCharacter() {
    try {
        if (!characterCreation_) characterCreation_ = std::make_unique<CharacterCreation>();
        view_->editCharacter(*characterCreation_);
        if (!characterCreation_->library().activeId().empty()) return true;
        status_ = "Create or choose a character before playing.";
        creating_ = true; glfwSetWindowTitle(window_, "Godollo | Characters");
    } catch (const std::exception& error) { status_ = error.what(); }
    return false;
}
void GameMenu::leaveCharacterCreation() {
    creating_ = false;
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
    glfwSetWindowTitle(window_, setupMode_ == GameMode::SinglePlayer ? "Godollo | Single player" :
        setupMode_ == GameMode::Host ? "Godollo | Host game" : "Godollo | Choose a game mode");
    while (!closed() && choice_ == GameMode::Menu) {
        glfwPollEvents();
        if (creating_) {
            try {
                if (!characterCreation_) characterCreation_ = std::make_unique<CharacterCreation>();
                view_->editCharacter(*characterCreation_);
            }
            catch (const std::exception& error) {
                status_ = error.what(); std::cerr << "Characters: " << status_ << '\n';
                leaveCharacterCreation();
            }
        }
        draw(status_);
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
void GameMenu::draw(const std::string& message, std::optional<MenuScreen> screen) {
    int width = 0, height = 0; glfwGetFramebufferSize(window_, &width, &height);
    if (width <= 0 || height <= 0) return;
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
    if (!screen) screen = creating_ ? MenuScreen::Character : setupMode_ == GameMode::SinglePlayer ?
        MenuScreen::SinglePlayer : setupMode_ == GameMode::Host ? MenuScreen::Host : MenuScreen::Choose;
    view_->draw(*screen, message, characterCreation_ ? characterCreation_->faceName() : "", width, height);
    port = view_->port(); address = view_->address();
    glfwSwapBuffers(window_);
    if (depth) glEnable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE);
    if (blend) glEnable(GL_BLEND);
}
} // namespace multiplayer
