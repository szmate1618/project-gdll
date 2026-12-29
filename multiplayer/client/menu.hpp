#pragma once
#include "options.hpp"
#include "server/options.hpp"
#include <memory>
#include <functional>
#include <optional>
#include <string>
struct GLFWwindow;
namespace multiplayer {
class CharacterCreation;
class MenuView;
enum class MenuScreen;
enum class MenuWeather;
// Owns the application window and RmlUi menu. Gameplay borrows
// its context; all GLFW and GL work remains on the application thread.
class GameMenu {
public:
    explicit GameMenu(const Options& defaults);
    ~GameMenu();
    GameMenu(const GameMenu&) = delete;
    GameMenu& operator=(const GameMenu&) = delete;
    GLFWwindow* window() const { return window_; }
    MenuView* view() const { return view_.get(); }
    CharacterCreation* characters();
    GameMode choose(const std::string& message, const Options& defaults, ScenePreload& preload);
    bool progress(const std::string& message);
    bool waitWhileHosting(const std::string& message, const std::function<void()>& checkServer);
    bool closed() const;
    ServerOptions hostOptions();
    std::string address = "127.0.0.1:27020";
    std::string port = "27020";
private:
    void callbacks();
    void handleCommand();
    bool prepareCharacter();
    void leaveCharacterCreation();
    MenuWeather draw(const std::string& message, std::optional<MenuScreen> screen = {});
    static void key(GLFWwindow*, int, int, int, int);
    static void character(GLFWwindow*, unsigned int);
    static void click(GLFWwindow*, int, int, int);
    static void pointer(GLFWwindow*, double, double);
    static void focus(GLFWwindow*, int);
    static void scroll(GLFWwindow*, double, double);
    GLFWwindow* window_ = nullptr;
    std::unique_ptr<MenuView> view_;
    bool cancelled_ = false;
    bool creating_ = false;
    GameMode setupMode_ = GameMode::Menu;
    std::unique_ptr<CharacterCreation> characterCreation_;
    GameMode choice_ = GameMode::Menu;
    std::optional<ServerOptions> launchOptions_;
    std::string status_;
};
}
