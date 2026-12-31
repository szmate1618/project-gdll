#include "options.hpp"
#include "session.hpp"
#include "scene_preload.hpp"
#include "hosted_session.hpp"
#include <openssl/rand.h>
#include "server/runtime.hpp"
#ifdef MP_GRAPHICS
#include "menu.hpp"
#include "application_paths.hpp"
#include "diagnostics/client.hpp"
#include "settings_file.hpp"
#include <GLFW/glfw3.h>
#endif
#include <chrono>
#include <iostream>
#include <memory>
#include <thread>

int main(int argc, char** argv) {
#ifdef MP_GRAPHICS
    std::unique_ptr<multiplayer::diagnostics::Client> diagnostics;
#endif
    try {
#ifdef MP_GRAPHICS
        const auto settingsFile = viewer::settingsPath();
        auto game = multiplayer::parseGameOptions(argc, argv, viewer::readSettings(settingsFile));
        if (!game.scene.headless) game.scene.settingsFile = settingsFile;
#else
        auto game = multiplayer::parseGameOptions(argc, argv);
#endif
#ifndef MP_GRAPHICS
        if (!game.scene.headless) throw std::runtime_error("This build supports --headless clients only");
#endif
#ifdef MP_GRAPHICS
        std::unique_ptr<multiplayer::GameMenu> menu;
        if (!game.scene.headless) {
            bool enabled = false;
            try { enabled = viewer::loadPrivacySettings(viewer::privacySettingsPath()).generateCrashDumps; }
            catch (const std::exception&) { std::cerr << "Cannot read privacy preferences. Crash capture disabled.\n"; }
            diagnostics = std::make_unique<multiplayer::diagnostics::Client>(
                viewer::userDataDirectory() / "diagnostics", viewer::executableDirectory() / GD_CRASH_HANDLER, enabled);
            menu = std::make_unique<multiplayer::GameMenu>(game.scene, enabled && !diagnostics->capturing());
            diagnostics->record("menu ready");
        }
#endif
        auto mode = game.mode;
        std::string message;
        while (true) {
            // Outlives the embedded server and the joined client loader. Only
            // the first scene gets the menu data; their worlds stay independent.
            multiplayer::ScenePreload preload;
#ifdef MP_GRAPHICS
            if (mode == multiplayer::GameMode::Menu) mode = menu->choose(message, game.scene, preload);
#endif
            if (mode == multiplayer::GameMode::Quit) break;
            std::unique_ptr<multiplayer::LocalServer> server;
            multiplayer::SessionFeedback feedback;
            GLFWwindow* window = nullptr;
#ifdef MP_GRAPHICS
            if (menu) {
                window = menu->window();
                feedback = [&](const std::string& status) { return menu->progress(status); };
            }
#endif
            const auto stopServer = [&] {
                if (!server) return;
                server->requestStop();
                while (!server->state().finished) {
                    if (feedback) feedback("Stopping local server...");
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                server.reset();
            };
            try {
                auto options = game.scene;
                multiplayer::LocalSession local;
                message = "Session ended.";
                local.endMessage = &message;
                multiplayer::HostRejoin hostRejoin;
                if (mode == multiplayer::GameMode::Host) local.hostRejoin = &hostRejoin;
#ifdef MP_GRAPHICS
                if (menu) {
                    options.address = menu->address;
                    local.diagnostics = diagnostics.get();
                    diagnostics->record(mode == multiplayer::GameMode::Join ? "join" :
                        mode == multiplayer::GameMode::Host ? "host" : "solo");
                    local.menu = menu->view();
                    if (!options.hidden) local.characters = [&]() -> multiplayer::CharacterCreation& { return *menu->characters(); };
                }
#endif
                if (mode == multiplayer::GameMode::SinglePlayer || mode == multiplayer::GameMode::Host) {
                    multiplayer::ServerOptions authoritative; authoritative.scene = options;
#ifdef MP_GRAPHICS
                    if (menu) {
                        authoritative = menu->hostOptions(); options = authoritative.scene;
                        // Setup owns world settings, never local display preferences.
                        multiplayer::applySettingsDefaults(options, {game.scene.graphics, game.scene.audioSettings});
                        options.settingsFile = game.scene.settingsFile;
                        options.replay = game.scene.replay;
                    }
#endif
                    authoritative.scene.seconds = 0;
                    const bool single = mode == multiplayer::GameMode::SinglePlayer;
                    if (RAND_bytes(local.ownerKey.data(), int(local.ownerKey.size())) != 1)
                        throw std::runtime_error("Could not create the local host key");
                    server = std::make_unique<multiplayer::LocalServer>(authoritative,
                        multiplayer::ServerSettings{single, single ? 1u : multiplayer::maxPlayers, &preload,local.ownerKey});
                    bool cancelled = false;
                    while (!server->state().port && !server->state().finished) {
                        if (feedback && !feedback(single ? "Starting private local server..." : "Starting host server...")) {
                            cancelled = true; break;
                        }
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                    const auto state = server->state();
                    if (!state.error.empty()) throw std::runtime_error(state.error);
                    if (!cancelled && !state.port) throw std::runtime_error("Local server stopped during startup");
                    if (!cancelled) options.address = "127.0.0.1:" + std::to_string(state.port);
                    else { stopServer(); mode = multiplayer::GameMode::Menu; continue; }
                }
                std::function<std::optional<double>()> serverSimulationMilliseconds;
                if (server) serverSimulationMilliseconds = [&] { return server->state().simulationMilliseconds; };
                const auto checkServer = [&] {
                    if (!server) return;
                    const auto state = server->state();
                    // A host save closes the socket normally. Let the client
                    // process that event and finish its replay before returning.
                    if (state.finished && state.exit!=multiplayer::ServerExit::CampaignSaved)
                        throw std::runtime_error(state.error.empty() ? "Local server stopped" : state.error);
                };
                const auto started = std::chrono::steady_clock::now();
                const auto play = [&] {
                    multiplayer::runClientSession(options, window, feedback, checkServer,
                        serverSimulationMilliseconds, server ? nullptr : &preload, local);
                };
                if (mode == multiplayer::GameMode::Host) multiplayer::runHostingClient(play, [&](const std::string& status) {
                    checkServer();
                    std::cerr << "Game: " << status << std::endl;
#ifdef MP_GRAPHICS
                    if (menu) {
                        local.rejoiningHost = menu->waitWhileHosting(status, checkServer);
                        return local.rejoiningHost;
                    }
#endif
                    while (!options.seconds || std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() < options.seconds) {
                        checkServer();
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                    return false;
                });
                else play();
#ifdef MP_GRAPHICS
                if (diagnostics) diagnostics->record("session ended");
#endif
                stopServer();
            } catch (const std::exception& error) {
#ifdef MP_GRAPHICS
                if (diagnostics) diagnostics->record("session ended with error");
#endif
                message = error.what();
                std::cerr << "Game: " << message << std::endl;
                stopServer();
                if (game.scene.headless || game.scene.seconds) return 1;
            }
            if (game.scene.headless || game.scene.seconds) break;
#ifdef MP_GRAPHICS
            if (!game.scene.settingsFile.empty())
                if (const auto saved = viewer::readSettings(game.scene.settingsFile))
                    multiplayer::applySettingsDefaults(game.scene, *saved);
            if (menu->closed()) break;
#endif
            mode = multiplayer::GameMode::Menu;
        }
        return 0;
    } catch (const std::exception& error) {
#ifdef MP_GRAPHICS
        if (diagnostics) diagnostics->record("application error");
#endif
        std::cerr << "Game: " << error.what() << '\n';
        return 1;
    }
}
