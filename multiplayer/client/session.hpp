#pragma once
#include "scene.hpp"
#include <functional>
#include <optional>
struct GLFWwindow;
namespace multiplayer {
class MenuView;
class CharacterCreation;
namespace diagnostics { class Client; }
struct HostRejoin;
struct LocalSession {
    diagnostics::Client* diagnostics = nullptr;
    ResumeToken ownerKey{};
    MenuView* menu = nullptr;
    // Owned by the menu. Only switching operators needs the roster and editor.
    std::function<CharacterCreation&()> characters;
    HostRejoin* hostRejoin = nullptr;
    bool rejoiningHost = false;
    std::string* endMessage = nullptr; // Optional notice for the main menu on a clean server exit.
};
// Called on the window thread during startup and connection recovery. False cancels the attempt.
using SessionFeedback = std::function<bool(const std::string&)>;
int runClientSession(const Options& options, GLFWwindow* window = nullptr,
                     const SessionFeedback& feedback = {}, const std::function<void()>& checkServer = {},
                     const std::function<std::optional<double>()>& serverSimulationMilliseconds = {},
                     ScenePreload* preload = nullptr, LocalSession local = {});
}
