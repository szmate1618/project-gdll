#include "client/menu_view.hpp"
#include "client/briefing_view.hpp"
#include "client/report_view.hpp"
#include "diagnostics/client.hpp"
#include "campaign.hpp"
#include "client/character_creation.hpp"
#include "client/character_profile.hpp"
#include "resources.hpp"
#include "gui/hud.hpp"
#include "inventory/inventory_config.hpp"
#include "json.hpp"
#include "opengl.hpp"
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementTabSet.h>
#include <GLFW/glfw3.h>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::array<unsigned char, 3> color(int x, int y) {
    std::array<unsigned char, 3> pixel{};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, 599 - y, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, pixel.data());
    return pixel;
}
bool near(std::array<unsigned char, 3> actual, std::array<int, 3> expected) {
    for (int i = 0; i < 3; ++i) if (std::abs(int(actual[i]) - expected[i]) > 2) return false;
    return true;
}
} // namespace

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(960, 600, "Main menu regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << '\n';
        const auto ui = multiplayer::resourceRoot() / "ui";
        const auto directory = std::filesystem::path(argc > 1 ? argv[1] : "build") /
            ("editor-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory / "scenarios");
        std::ofstream(directory / "scenarios/idle.toml") <<
            "version = 9\n[zombies.residents]\ncount = 7\nextra_per_survivor = 2\ncap = 15\n";
        std::ofstream(directory / "scenarios/yards.toml") << "version = 9\n[dogs.yards]\ncount=75\n";
        std::ofstream(directory / "scenarios/z-recover.toml") << "version = 9\n[zombies.residents]\ncount = -1\n";
        std::filesystem::create_directories(directory / "scenarios/racing");
        std::ofstream(directory / "scenarios/racing/circuit.toml") <<
            "version = 9\nlevel = 'assets/test.glb'\n[race]\nvehicle = 'toyota_corolla_1999'\nlaps = 5\n"
            "start_finish = [[0,0],[8,0]]\ncheckpoints = [[[12,0],[12,8]]]\n"
            "[[race.starts]]\nposition = [2,-5]\nyaw = 0\n";
        std::unique_ptr<multiplayer::CharacterCreation> creation; // Must outlive the borrowed editor binding.
        multiplayer::MenuView menu(ui);
        multiplayer::Options hostDefaults;
        hostDefaults.map = directory / "mariabesnyo/mariabesnyo.glb";
        std::filesystem::create_directories(hostDefaults.map.parent_path());
        std::filesystem::copy_file(ui.parent_path() / "assets/test.glb", hostDefaults.map);
        std::filesystem::copy_file(ui.parent_path() / "assets/test.navmesh", hostDefaults.map.parent_path() / "mariabesnyo.navmesh");
        const auto campaignDirectory = directory / "campaigns";
        menu.configureHost(hostDefaults, {directory / "scenarios"}, campaignDirectory);
        const auto draw = [&](multiplayer::MenuScreen screen = multiplayer::MenuScreen::Choose) {
            return menu.draw(screen, "Status <&> stays literal", "TEST FACE", 960, 600);
        };
        const auto key = [&](int code, int mods = 0) {
            menu.key(code, GLFW_PRESS, mods); menu.key(code, GLFW_RELEASE, mods);
        };
        const auto type = [&](const char* text) { for (; *text; ++text) menu.character(*text); };
        const auto theme = [&](bool modern) {
            menu.pointer((modern ? 860.f : 775.f) / 960, 65.f / 600);
            menu.button(0, true, 0); menu.button(0, false, 0);
        };
        require(draw() == multiplayer::MenuWeather::Rain, "Modern title must start rain on the fallback frame");
        require(!Rml::GetContext("main-menu")->GetDocument(0)->GetElementById("continue-run")->IsVisible(true),
                "Continue must stay hidden until an incomplete run has actually been played");
        auto* menuDocument = Rml::GetContext("main-menu")->GetDocument(0);
        const auto clickElement = [&](Rml::Element& target, multiplayer::MenuScreen screen) {
            target.ScrollIntoView(); draw(screen);
            require(target.IsVisible(true), "Menu control must be visible before clicking");
            const auto low = target.GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto size = target.GetBox().GetSize(Rml::BoxArea::Border);
            require(size.x > 0 && size.y > 0, "Menu control must have a clickable area");
            menu.pointer((low.x + size.x * .5f) / 960, (low.y + size.y * .5f) / 600);
            menu.button(0, true, 0); menu.button(0, false, 0); draw(screen);
        };
        const auto ridgeVisible = [&] {
            return menuDocument->GetElementById("menu-scene")->IsVisible(true) &&
                menuDocument->GetElementById("above-town")->IsVisible(true) &&
                !near(color(5,5), {43,45,47}) && color(650,120)[2] > color(650,120)[0] + 15;
        };
        require(ridgeVisible() && !menuDocument->GetElementById("connection-panel")->IsVisible(true),
                "Modern must show the ridge with the address tucked away");
        const auto dark = color(650, 120);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (draw() != multiplayer::MenuWeather::Lightning) {
            require(std::chrono::steady_clock::now() < deadline, "Modern title never displayed the lightning frame");
            std::this_thread::sleep_for(std::chrono::milliseconds(12));
        }
        require(color(650,120)[2] > dark[2] + 38 && glGetError() == GL_NO_ERROR,
                "The RmlUi video must brighten the rendered sky in sync with thunder");
        menu.pointer(110.f/960, 278.f/600); draw();
        require(menuDocument->GetElementById("connection-panel")->IsVisible(true),
                "Hovering Join must reveal the address without connecting");
        menu.pointer(110.f/960, 160.f/600); draw();
        key(GLFW_KEY_F6); draw();
        require(ridgeVisible(), "F6 must leave the theme unchanged");
        theme(false);
        require(draw() == multiplayer::MenuWeather::Silent, "Classic must stop menu ambience");
        require(near(color(5, 5), {6, 10, 14}), "Clicking Classic must select the classic theme");
        // Original G at four pixels per cell. Validate the rendered font against
        // its visible pattern, independently of the font writer and JSON table.
        const std::array<const char*, 7> letter{".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"};
        for (int y = 0; y < 7; ++y) for (int x = 0; x < 5; ++x)
            require(near(color(62 + x * 4, 57 + y * 4), letter[y][x] == '#' ?
                         std::array<int, 3>{217, 230, 240} : std::array<int, 3>{6, 10, 14}),
                    "Classic title must retain the original pixel glyph");
        key(GLFW_KEY_UP); key(GLFW_KEY_ENTER); draw();
        require(menu.takeCommand() == multiplayer::MenuCommand::Quit, "Arrow navigation must wrap");
        key(GLFW_KEY_UP); key(GLFW_KEY_ENTER); draw();
        require(menu.takeCommand() == multiplayer::MenuCommand::Settings, "Settings must come immediately before Quit");
        key(GLFW_KEY_6); draw();
        require(menu.takeCommand() == multiplayer::MenuCommand::Quit, "6 must activate Quit");
        key(GLFW_KEY_2); draw();
        require(menu.takeCommand() == multiplayer::MenuCommand::Host, "Host action must open setup without starting a session");
        draw(multiplayer::MenuScreen::Host);
        key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        require(menu.takeCommand() == multiplayer::MenuCommand::StartHost, "Host setup Enter must activate Start hosting");
        menu.pointer(490.f / 960, 465.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::Host);
        key(GLFW_KEY_END); key(GLFW_KEY_BACKSPACE); draw(multiplayer::MenuScreen::Host);
        require(menu.port() == "2702", "Host port must support caret editing");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("34567"); draw(multiplayer::MenuScreen::Host);
        require(menu.port() == "34567", "Port input must support select-all and typing");
        require(menu.takeCommand() == multiplayer::MenuCommand::None, "Typing digits must not activate a game mode");
        theme(true); draw(multiplayer::MenuScreen::Host);
        require(near(color(5, 5), {43, 45, 47}), "Clicking Modern must select the modern theme");
        require(menu.port() == "34567", "Theme change must preserve input values");
        menu.pointer(490.f / 960, 465.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_HOME); key(GLFW_KEY_DELETE); draw(multiplayer::MenuScreen::Host);
        require(menu.port() == "4567", "Host port must retain editable text after changing themes");
        key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        menu.pointer(440.f / 960, 370.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scene.birds, "Bird switch must update authoritative host options");
        menu.pointer(740.f / 960,370.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_DOWN); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scene.dogCount==10,"Dog dropdown must update authoritative host options");
        menu.pointer(490.f / 960, 425.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_DOWN); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scene.dayNight.startHour == 18, "Starting time dropdown must update host time");
        menu.pointer(740.f / 960, 425.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_DOWN); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scene.dayNight.dayLengthSeconds == 0, "Cycle dropdown must support fixed time");
        menu.pointer(160.f / 960, 315.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scenario.filename() == "idle.toml", "Scenario selection must reach the server launch options");
        require(menuDocument->GetElementById("host-population")->GetInnerRML().find("7 to 15 zombies") != std::string::npos,
                "The host menu did not show the scaled population");
        menu.pointer(160.f / 960, 390.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scenario.filename() == "yards.toml" && menu.hostOptions().scene.dogCount == 75,
                "Selecting an authored dog scenario must display and use its fixed dog population");
        menu.pointer(740.f / 960,370.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scene.dogCount == 75,"The manual dropdown must not override authored dog packs");
        menu.pointer(160.f / 960, 315.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scene.dogCount == 10,"Leaving an authored scenario must restore the manual dog selection");
        menu.pointer(160.f / 960, 460.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        bool invalidScenario = false;
        try { (void)menu.hostOptions(); } catch (const std::exception&) { invalidScenario = true; }
        require(invalidScenario, "A broken catalog scenario must still be validated at launch");
        std::ofstream(directory / "scenarios/z-recover.toml") << "version = 9\n[zombies.residents]\ncount = 3\n";
        menu.pointer(820.f / 960, 550.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        require(menu.takeCommand() == multiplayer::MenuCommand::StartHost && menu.hostOptions().scenario.filename() == "z-recover.toml",
                "Repairing a catalog-time scenario error must allow retry without restarting the menu");
        menu.pointer(160.f / 960, 315.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        menu.pointer(380.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        const auto initialRandomRace = menu.hostOptions();
        require(initialRandomRace.scene.proceduralRace && !initialRandomRace.generatedScenario &&
                initialRandomRace.scene.proceduralRace->version == viewer::proceduralRaceVersion && initialRandomRace.scene.proceduralRace->seed == 42 &&
                initialRandomRace.scene.proceduralRace->laps == 3 && initialRandomRace.scene.proceduralRace->players == 8 &&
                initialRandomRace.scene.proceduralRace->vehicle == "toyota_corolla_1999",
                "Random races must initially select Default with a seeded terrain descriptor");
        menu.pointer(490.f / 960, 324.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("bad"); draw(multiplayer::MenuScreen::Host);
        std::string raceError;
        try { (void)menu.hostOptions(); } catch (const std::exception& error) { raceError = error.what(); }
        require(raceError.find("seed") != std::string::npos, "Random races must validate the numeric seed before generating");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("42"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        menu.pointer(740.f / 960, 381.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("0"); draw(multiplayer::MenuScreen::Host);
        raceError.clear();
        try { (void)menu.hostOptions(); } catch (const std::exception& error) { raceError = error.what(); }
        require(raceError.find("lap count") != std::string::npos, "Racing must validate the lap input before starting");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("7"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        menu.pointer(740.f / 960, 324.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_DOWN); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        menu.pointer(490.f / 960, 324.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("bad"); draw(multiplayer::MenuScreen::Host);
        raceError.clear();
        try { (void)menu.hostOptions(); } catch (const std::exception& error) { raceError = error.what(); }
        require(raceError.find("seed") != std::string::npos, "In-town races must validate the seed before reading the current map");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("42"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        menu.pointer(740.f / 960, 381.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("0"); draw(multiplayer::MenuScreen::Host);
        raceError.clear();
        try { (void)menu.hostOptions(); } catch (const std::exception& error) { raceError = error.what(); }
        require(raceError.find("lap count") != std::string::npos, "In-town races must validate laps before reading the current map");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("7"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        menu.pointer(740.f / 960, 324.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_UP); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        const auto proceduralRace = menu.hostOptions();
        require(proceduralRace.scene.proceduralRace && proceduralRace.scene.proceduralRace->laps == 7,
                "Switching back to Default must retain the race draft and use the terrain generator");
        menu.pointer(160.f / 960, 315.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        auto race = menu.hostOptions();
        require(race.scenario.filename() == "circuit.toml" && race.generatedScenario && race.generatedScenario->race &&
                race.generatedScenario->race->vehicle == "toyota_corolla_1999" && race.generatedScenario->race->laps == 5,
                "Installed races must supply their authored car, laps and level");
        menu.pointer(490.f / 960, 381.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_DOWN); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        menu.pointer(740.f / 960, 381.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("8"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        race = menu.hostOptions();
        require(race.generatedScenario->race->vehicle != "toyota_corolla_1999" && race.generatedScenario->race->laps == 8,
                "Installed race car and lap controls must override defaults for every player");
        draw(multiplayer::MenuScreen::SinglePlayer);
        const auto offlineRace = menu.hostOptions(true);
        require(offlineRace.scene.port == 0 && offlineRace.generatedScenario->race->laps == 8,
                "Single Player must share the racing draft and request an offline port");
        draw(multiplayer::MenuScreen::Host);
        menu.pointer(480.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::Host);
        bool rejected = false;
        try { (void)menu.hostOptions(); } catch (const std::exception&) { rejected = true; }
        require(rejected, "An empty category must not use the previous scenario's options");
        menu.pointer(820.f / 960, 550.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
        require(menu.takeCommand() == multiplayer::MenuCommand::None, "Empty categories must block Start clicks and Enter");
        menu.pointer(200.f / 960, 150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::Host);
        require(menu.hostOptions().scenario.filename() == "idle.toml" && menu.hostOptions().scene.dogCount == 10,
                "Returning to Test scenarios must retain the selected scenario and manual settings");
        menu.connection("invalid", menu.address());
        draw(multiplayer::MenuScreen::SinglePlayer);
        const auto offline = menu.hostOptions(true);
        require(offline.scene.port == 0 && offline.scenario.filename() == "idle.toml" && offline.scene.birds &&
                offline.scene.dogCount == 10 && offline.scene.dayNight.startHour == 18 && offline.scene.dayNight.dayLengthSeconds == 0,
                "Single Player must use selected scenario/settings with an ephemeral port despite stale hosting input");
        key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::SinglePlayer);
        require(menu.takeCommand() == multiplayer::MenuCommand::StartHost, "Single Player setup Enter must activate Start playing");
        menu.pointer(480.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::SinglePlayer);
        menu.pointer(820.f / 960, 550.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::SinglePlayer);
        require(menu.takeCommand() == multiplayer::MenuCommand::None, "Single Player must also block empty category launches");
        menu.pointer(650.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::SinglePlayer);
        const auto arena=menu.hostOptions(true);
        require(arena.scene.arenaMode && !arena.scene.raceMode && arena.scenario.empty() && !arena.scene.cars &&
                arena.scene.dogCount==0 && !arena.scene.birds && arena.scene.port==0,
                "Arena category must offer the generated axe-only stadium in Single Player");
        menu.pointer(820.f / 960,550.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::SinglePlayer);
        require(menu.takeCommand()==multiplayer::MenuCommand::StartHost,"Arena setup must allow starting a run");
        menu.pointer(200.f / 960, 150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::SinglePlayer);
        menu.connection("4567", menu.address());
        draw(multiplayer::MenuScreen::Host);
        key(GLFW_KEY_ESCAPE); draw(multiplayer::MenuScreen::Host);
        require(menu.takeCommand() == multiplayer::MenuCommand::Back, "Host setup Escape must return to the main menu");
        draw();
        glfwSetClipboardString(window, "127.0.0.1:12345");
        key(GLFW_KEY_TAB); key(GLFW_KEY_A, GLFW_MOD_CONTROL); key(GLFW_KEY_V, GLFW_MOD_CONTROL);
        draw();
        require(menu.address() == "127.0.0.1:12345", "Join address must paste from the system clipboard");
        menu.pointer(110.f/960, 160.f/600); draw();
        require(menuDocument->GetElementById("connection-panel")->IsVisible(true),
                "Moving over another mode must leave an active address edit visible");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); key(GLFW_KEY_C, GLFW_MOD_CONTROL); draw();
        require(std::string(glfwGetClipboardString(window)) == "127.0.0.1:12345", "Join address must copy to the system clipboard");
        key(GLFW_KEY_ENTER); key(GLFW_KEY_3); draw();
        require(menu.address() == "127.0.0.1:12345", "Join input must preserve address punctuation");
        require(menu.takeCommand() == multiplayer::MenuCommand::Join, "Enter must end field editing before mode shortcuts");
        // The menu context and font must survive repeated HUD creation and
        // loading feedback rendered while both contexts exist.
        auto inventory = viewer::loadPlayerInventory(ui.parent_path());
        for (int session = 0; session < 2; ++session) {
            viewer::Hud hud(ui, inventory);
            hud.draw(viewer::HudState{}, 960, 600);
            require(draw(multiplayer::MenuScreen::Loading) == multiplayer::MenuWeather::Silent,
                    "Loading must leave the session's audio context alone");
            key(GLFW_KEY_ESCAPE); draw(multiplayer::MenuScreen::Loading);
            require(menu.takeCommand() == multiplayer::MenuCommand::Cancel, "Loading must remain cancellable beside the HUD");
        }
        draw(multiplayer::MenuScreen::HostingOnly);
        menu.key(GLFW_KEY_ESCAPE, GLFW_REPEAT, 0);
        draw(multiplayer::MenuScreen::HostingOnly);
        require(menu.takeCommand() == multiplayer::MenuCommand::None, "Holding Escape after cancelling reconnect must keep hosting");
        key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::HostingOnly);
        require(menu.takeCommand() == multiplayer::MenuCommand::Join, "The host must be able to rejoin the running server");
        key(GLFW_KEY_ESCAPE); draw(multiplayer::MenuScreen::HostingOnly);
        require(menu.takeCommand() == multiplayer::MenuCommand::Cancel, "The host must be able to explicitly end hosting");
        draw();
        require(ridgeVisible(), "Returning from gameplay must retain the modern theme");
        require(menu.address() == "127.0.0.1:12345", "HUD teardown must preserve menu fields");
        menu.pointer(100.f / 960, 160.f / 600); menu.button(0, true, 0); menu.button(0, false, 0); draw();
        require(menu.takeCommand() == multiplayer::MenuCommand::SinglePlayer, "RmlUi buttons must handle pointer clicks");
        draw(multiplayer::MenuScreen::Character);
        const auto preview = menu.previewViewport();
        require(preview.x > 250 && preview.y >= 0 && preview.z > 250 && preview.w > 300 &&
                preview.x + preview.z <= 960 && preview.y + preview.w <= 600,
                "Character viewport must come from the visible layout");
        key(GLFW_KEY_ESCAPE); draw(multiplayer::MenuScreen::Character);
        require(menu.takeCommand() == multiplayer::MenuCommand::Back, "Character preview must support Escape");
        const auto profile = directory / "character.json";
        creation = std::make_unique<multiplayer::CharacterCreation>(profile);
        menu.editCharacter(*creation);
        draw(multiplayer::MenuScreen::Character);
        require(creation->faces().size() == 20, "Editor must expose all 20 face icons");
        require(!creation->hasCharacter() && creation->library().characters().empty(), "Fresh collections must show the empty roster");
        const auto click = [&](float x, float y) {
            menu.pointer(x / 960, y / 600); menu.button(0, true, 0); menu.button(0, false, 0);
            draw(multiplayer::MenuScreen::Character);
        };
        const auto capture = [&](const char* suffix, multiplayer::MenuScreen screen = multiplayer::MenuScreen::Character,
                                 int captureWidth = 960, int captureHeight = 600) {
                if (argc <= 2) return;
                glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                const char* message = screen == multiplayer::MenuScreen::HostingOnly ?
                    "Your reconnect window expired. The server is still running." :
                    screen == multiplayer::MenuScreen::Choose || screen == multiplayer::MenuScreen::Settings ? "" : "Status <&> stays literal";
                menu.draw(screen, message, "TEST FACE", captureWidth, captureHeight);
                std::vector<unsigned char> image(captureWidth * captureHeight * 3);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, captureWidth, captureHeight, GL_RGB, GL_UNSIGNED_BYTE, image.data());
                std::ofstream output(std::string(argv[2]) + suffix + ".ppm", std::ios::binary);
                output << "P6\n" << captureWidth << ' ' << captureHeight << "\n255\n";
                for (int y = captureHeight - 1; y >= 0; --y)
                    output.write(reinterpret_cast<const char*>(image.data() + y * captureWidth * 3), captureWidth * 3);
                require(bool(output), "Cannot save editor QA capture");
                if (captureWidth != 960 || captureHeight != 600) draw(screen);
            };
        const auto disabledRetire = color(80,472);
        click(145,480);
        require(!creation->hasCharacter() && color(80,472) == disabledRetire && near(color(450,410), {36,38,40}),
                "Retire without a saved selection must stay disabled and must not open a dialog");
        const auto idleNew = color(80,170);
        menu.pointer(145.f/960,177.f/600); draw(multiplayer::MenuScreen::Character);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        draw(multiplayer::MenuScreen::Character);
        require(color(80,170)[0] > idleNew[0], "Character action buttons must brighten on hover");
        menu.pointer(950.f/960,590.f/600); draw(multiplayer::MenuScreen::Character);
        capture("-title-modern", multiplayer::MenuScreen::Choose);
        {
            using multiplayer::MenuCommand;
            using multiplayer::MenuScreen;
            const auto settings = MenuScreen::Settings;
            draw();
            key(GLFW_KEY_5); draw();
            require(menu.takeCommand() == MenuCommand::Settings, "5 must open Settings");
            require(draw(settings) == multiplayer::MenuWeather::Silent, "Settings must stop the title movie and rain");
            auto* tabs = dynamic_cast<Rml::ElementTabSet*>(menuDocument->GetElementById("settings-tabs"));
            auto* toggle = menuDocument->GetElementById("generate-crash-dumps");
            require(tabs && tabs->GetNumTabs() == 1 && menuDocument->GetElementById("privacy-tab")->IsPseudoClassSet("selected") &&
                    toggle && toggle->IsVisible(true) && !menuDocument->GetElementById("choose-screen")->IsVisible(true),
                    "Privacy must be the only active tab and replace the main actions");
            require(menu.generateCrashDumps() && Rml::GetContext("main-menu")->GetFocusElement() == toggle,
                    "The crash dump preference must default on and accept keyboard input immediately");
            auto* message = menuDocument->GetElementById("menu-message");
            auto* back = menuDocument->GetElementById("settings-back");
            require(message->GetAbsoluteOffset(Rml::BoxArea::Border).y + message->GetBox().GetSize(Rml::BoxArea::Border).y
                        < back->GetAbsoluteOffset(Rml::BoxArea::Border).y,
                    "Privacy errors must appear above the Back button");
            capture("-privacy-modern", settings);
            key(GLFW_KEY_SPACE); menu.key(GLFW_KEY_SPACE, GLFW_REPEAT, 0); key(GLFW_KEY_6); draw(settings);
            require(!menu.generateCrashDumps() && menu.takeCommand() == MenuCommand::None,
                    "Space must toggle once and Settings must consume main menu shortcuts");
            key(GLFW_KEY_DOWN); draw(settings);
            require(Rml::GetContext("main-menu")->GetFocusElement() == back, "Down must focus Back");
            key(GLFW_KEY_UP); draw(settings);
            require(Rml::GetContext("main-menu")->GetFocusElement() == toggle, "Up must return to the setting");
            key(GLFW_KEY_TAB); key(GLFW_KEY_ENTER); draw(settings);
            require(menu.takeCommand() == MenuCommand::Back, "Tab and Enter must activate Back");
            draw();
            clickElement(*menuDocument->GetElementById("open-settings"), MenuScreen::Choose);
            require(menu.takeCommand() == MenuCommand::Settings, "Pointer must open Settings");
            menu.setGenerateCrashDumps(false);
            draw(settings);
            theme(false); draw(settings);
            require(!menu.generateCrashDumps(), "Changing themes must preserve the saved choice");
            capture("-privacy-classic", settings);
            clickElement(*menuDocument->GetElementById("crash-dump-label"), settings);
            require(menu.generateCrashDumps(), "Clicking the label must enable crash dumps");
            clickElement(*toggle, settings);
            require(!menu.generateCrashDumps(), "Clicking the switch must disable crash dumps");
            key(GLFW_KEY_ESCAPE); draw(settings);
            require(menu.takeCommand() == MenuCommand::Back, "Escape must leave Settings");
            draw();
            menu.key(GLFW_KEY_ESCAPE, GLFW_REPEAT, 0); draw();
            require(menu.takeCommand() == MenuCommand::None, "Holding Escape when leaving Settings must not quit");
            capture("-title-classic", MenuScreen::Choose);
            clickElement(*menuDocument->GetElementById("open-settings"), MenuScreen::Choose);
            require(menu.takeCommand() == MenuCommand::Settings, "Classic must open Settings");
            menu.setGenerateCrashDumps(false, false);
            draw(settings);
            clickElement(*toggle, settings);
            require(!menu.generateCrashDumps(), "An unreadable preference must stay disabled");
            clickElement(*back, settings);
            require(menu.takeCommand() == MenuCommand::Back && menu.address() == "127.0.0.1:12345",
                    "Back must return to the menu without editing the join address");
            theme(true); draw();
        }
        capture("-empty-modern"); theme(false); draw(multiplayer::MenuScreen::Character);
        click(145,480);
        require(!creation->hasCharacter() && near(color(450,410), {11,17,22}),
                "Classic Retire must also be disabled without a selected character");
        menu.pointer(950.f/960,590.f/600); draw(multiplayer::MenuScreen::Character);
        capture("-empty-classic"); theme(true); draw(multiplayer::MenuScreen::Character);
        click(875,140); // Empty editor's far corner, outside the old preview and Create button.
        type("Mara"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character);
        require(creation->hasCharacter() && creation->name() == "Mara", "New must open the existing editor with a name field");
        click(145,480);
        require(creation->selectedId().empty() && creation->name() == "Mara" && !near(color(450,410), {56,58,60}),
                "Retire must remain disabled while editing a new unsaved character");
        int role = 0;
        for (const char* value : {"123456", "ABCDEF", "FEDCBA"}) {
            click(680,173 + 30 * role++); key(GLFW_KEY_A, GLFW_MOD_CONTROL); type(value); draw(multiplayer::MenuScreen::Character);
        }
        require(creation->color(multiplayer::CharacterColorTarget::Base) == multiplayer::CharacterCanvas::Color{0x12,0x34,0x56,255} &&
                creation->color(multiplayer::CharacterColorTarget::Brush) == multiplayer::CharacterCanvas::Color{0xab,0xcd,0xef,255} &&
                creation->color(multiplayer::CharacterColorTarget::Face) == multiplayer::CharacterCanvas::Color{0xfe,0xdc,0xba,255},
                "Base, brush and face inputs must control independent colors");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("ZZZZZZ"); draw(multiplayer::MenuScreen::Character);
        click(800,560);
        require(creation->library().characters().empty(), "Invalid color input must prevent saving");
        click(796,233);
        require(creation->color(multiplayer::CharacterColorTarget::Face) == multiplayer::CharacterCanvas::Color{245,246,242,255},
                "Color presets must repair their selected role");
        click(810,475);
        require(creation->faceIndex() == 19, "The last of 20 face icons must be clickable");
        click(800,560);
        require(creation->library().characters().size() == 1, "Save must add the named character to the roster");
        const auto mara = creation->selectedId();
        const auto maraPath = creation->library().get(mara).path;
        require(creation->library().activeId().empty(), "Saving must not implicitly choose the game character");
        click(445,560);
        require(creation->library().activeId() == mara, "Use character must select the saved character for gameplay");
        click(145,177); type("Aron"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character); click(800,560);
        const auto aron = creation->selectedId();
        require(aron != mara && creation->library().characters().size() == 2 && creation->library().activeId() == mara,
                "A second character must have an independent save and preserve who is in use");
        {
            multiplayer::CharacterCreation restored(profile);
            require(restored.selectedId() == mara && restored.faceIndex() == 19,
                    "Reopening must load the in-use character rather than the last inspected draft");
        }
        capture("-modern"); theme(false); capture("-classic"); theme(true); draw(multiplayer::MenuScreen::Character);
        require(near(color(733,173), {70,178,190}) && near(color(754,203), {235,67,112}),
                "The theme must preserve the preset swatch colors");
        require(creation->showingModel() && near(color(390,447), {36,38,40}),
                "The legs of the default model must leave the background visible between them");
        click(465,208);
        require(!creation->showingModel() && !creation->dirty() && !near(color(390,447), {36,38,40}),
                "Show box must expose the full canvas without changing the saved draft");
        capture("-box");
        theme(false); draw(multiplayer::MenuScreen::Character);
        click(465,208);
        require(creation->showingModel() && !creation->dirty() && near(color(390,447), {11,17,22}),
                "Show model must return to the same draft in Classic");
        theme(true); draw(multiplayer::MenuScreen::Character);
        // Try-on is temporary. Only equipped clothing and dyes belong to a profile.
        using Slot = viewer::ClothingSlot;
        click(596,70);
        require(creation->clothesTab(), "Clothes must switch the editor panel");
        capture("-list");
        click(640,188);
        require(creation->tryingOn() && !creation->dirty() && !creation->outfit()[Slot::Upper].style,
                "Previewing a shirt must not equip it or dirty the character");
        click(835,393);
        require(creation->outfit()[Slot::Upper].style == viewer::clothingStyle("tshirt") && creation->dirty(),
                "Equip must commit the selected item to this draft");
        click(640,239);
        capture("-clothes"); theme(false); capture("-clothes-classic"); theme(true); draw(multiplayer::MenuScreen::Character);
        click(390,481);
        require(creation->comparing(), "Show equipped must compare without discarding the preview");
        click(390,481);
        click(714,437); click(599,478); key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("119944"); draw(multiplayer::MenuScreen::Character);
        click(644,290); click(644,239);
        require(creation->item(Slot::Upper).colors[1] == viewer::dye(0x119944), "Browsing other shirts must preserve trial colors");
        click(835,393);
        require(creation->outfit()[Slot::Upper].style == viewer::clothingStyle("summit") &&
                creation->outfit()[Slot::Upper].colors[1] == viewer::dye(0x119944), "Equipping must preserve the secondary dye");
        click(817,438); click(599,478); key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("xx"); draw(multiplayer::MenuScreen::Character);
        click(800,560);
        require(creation->dirty(), "Invalid clothing color must block saving");
        click(705,479);
        require(creation->outfit()[Slot::Upper].colors[2] == viewer::dye(0xAE374C), "Swatch must only edit the selected channel");
        click(560,560);
        require(creation->outfit()[Slot::Upper].colors[2] == viewer::dye(0xE57B49), "Undo must restore the previous color");
        click(552,142); click(647,188); click(647,188);
        require(creation->outfit()[Slot::Head].style == viewer::clothingStyle("baseballcap"), "Double-click must equip a cap");
        click(792,142);
        menu.pointer(650.f/960,188.f/600); menu.button(0,true,0);
        menu.pointer(615.f/960,195.f/600); menu.pointer(400.f/960,342.f/600); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::Character);
        require(creation->outfit()[Slot::Lower].style == viewer::clothingStyle("jeans"), "Dropping jeans on the model must equip them");
        click(605,142); click(647,188); click(835,393);
        require(creation->outfit()[Slot::Face].style == viewer::clothingStyle("balaclava"), "Face covering must be a separate slot");
        click(835,393);
        require(!creation->outfit()[Slot::Face].style, "Remove must clear only this slot");
        click(741,142); capture("-gloves");
        require(creation->item(Slot::Hands).style == viewer::clothingStyle("work"), "Hands must retain the saved gloves");
        click(873,142); click(640,188); click(835,393);
        require(creation->outfit()[Slot::Feet].style == viewer::clothingStyle("socks"), "Feet must accept socks");
        click(665,142);
        capture("-dressed");
        menu.pointer(650.f/960,280.f/600); menu.wheel(-12); draw(multiplayer::MenuScreen::Character);
        auto* list = menuDocument->GetElementById("clothes-list");
        require(list->GetScrollHeight() > list->GetClientHeight() && list->GetScrollTop() > 0, "Mouse wheel must scroll only the clothing rows");
        list->SetScrollTop(list->GetScrollHeight());
        draw(multiplayer::MenuScreen::Character);
        click(640,188);
        require(creation->item(Slot::Upper).style == viewer::clothingStyle("signal"), "High vis must be selectable after scrolling");
        click(640,238); click(835,393);
        require(creation->outfit()[Slot::Upper].style == viewer::clothingStyle("elbowpads"), "Padded shirt must occupy Upper body");
        click(792,142);
        list->SetScrollTop(list->GetScrollHeight());
        draw(multiplayer::MenuScreen::Character);
        click(640,333); click(835,393);
        require(creation->outfit()[Slot::Lower].style == viewer::clothingStyle("kneepads"), "Padded trousers must occupy Lower body");
        capture("-pads");
        click(665,142);
        list->SetScrollTop(list->GetScrollHeight());
        draw(multiplayer::MenuScreen::Character);
        click(640,287); click(835,393);
        require(creation->outfit()[Slot::Upper].style == viewer::clothingStyle("jacket"), "Jacket must replace the padded shirt");
        capture("-jacket");
        click(640,333);
        require(creation->item(Slot::Upper).style == viewer::clothingStyle("tactical_vest"), "Last scrolled garment must be selectable");
        capture("-outfit");
        const auto equipped = creation->outfit();
        click(800,560);
        require(!creation->dirty() && !creation->tryingOn(), "Save must return to the equipped outfit");
        {
            multiplayer::CharacterCreation reopened(profile);
            reopened.selectCharacter(aron);
            require(reopened.outfit() == equipped, "Reload must include dyes and ignore uncommitted previews");
        }
        click(457,70);
        click(842,141);
        require(!creation->showClothes() && creation->outfit() == equipped && !creation->dirty(), "Hide clothes must leave the saved outfit alone");
        click(842,141); click(789,297);
        require(creation->radius() > .045f && !creation->dirty(), "Brush size must be adjustable without editing the saved character");
        click(701,275);
        require(creation->eraser(), "Painting must offer an eraser");
        click(593,275);
        require(!creation->eraser(), "Brush must restore painting");
        // Mara is the second alphabetical row. Paint, then switch toward Aron.
        click(145,322);
        require(creation->selectedId() == mara && creation->outfit() == viewer::defaultCharacterOutfit(), "Roster selection must load the saved character");
        menu.pointer(390.f / 960,360.f / 600); menu.button(0,true,0); draw(multiplayer::MenuScreen::Character);
        menu.button(0,false,0); draw(multiplayer::MenuScreen::Character);
        require(creation->dirty(), "Painting through the RmlUi preview must mark the draft dirty");
        click(145,237);
        require(creation->selectedId() == mara && creation->dirty(), "Switching must wait for the unsaved-draft decision");
        capture("-unsaved");
        require(near(color(450,410), {56,58,60}), "The confirmation dialog must cover the 3D preview");
        key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character);
        require(creation->selectedId() == mara && creation->dirty(), "Default confirmation must keep editing");
        click(145,237); key(GLFW_KEY_TAB); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character);
        require(creation->selectedId() == aron && !creation->dirty(), "Discard-and-continue must load the requested roster entry");
        click(410,160); key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("Aron II"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character);
        key(GLFW_KEY_ESCAPE); draw(multiplayer::MenuScreen::Character);
        key(GLFW_KEY_TAB); key(GLFW_KEY_TAB); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character);
        require(menu.takeCommand() == multiplayer::MenuCommand::Back && creation->name() == "Aron II" && !creation->dirty(),
                "Save-and-continue must persist the rename before leaving");
        draw(multiplayer::MenuScreen::Character); click(445,560);
        require(creation->library().activeId() == aron, "Use character must stay explicit after renaming");
        const auto aronPath = creation->library().get(aron).path;
        click(145,480); capture("-retire"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character);
        require(std::filesystem::exists(aronPath), "Retirement confirmation must default to Cancel");
        click(145,480); key(GLFW_KEY_TAB); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Character);
        require(!std::filesystem::exists(aronPath) && std::filesystem::exists(directory / "characters/retired" / aronPath.filename()) && creation->library().activeId().empty(),
                "Retirement must move the save, remove its row and clear the active choice");
        require(creation->selectedId() == mara, "The remaining character should be available for inspection");
        click(445,560); click(320,560);
        require(creation->faceIndex() == 0 && creation->color(multiplayer::CharacterColorTarget::Base) == multiplayer::CharacterCanvas::baseColor,
                "Reset must restore the default appearance inside the current draft");
        multiplayer::CharacterCanvas saved; std::string savedFace;
        multiplayer::loadCharacterProfile(maraPath,saved,savedFace);
        require(savedFace == creation->faces()[19].id, "Reset must leave the existing save intact until Save is clicked");
        draw(); theme(false); draw();
        require(near(color(5, 5), {6, 10, 14}), "Classic must remain available after sessions and character preview");
        // A wider framebuffer moves the centered layout; hit testing must use
        // the same native framebuffer coordinates as rendering.
        menu.draw(multiplayer::MenuScreen::Choose, "", "", 1500, 600);
        menu.pointer(370.f / 1500, 160.f / 600); menu.button(0, true, 0); menu.button(0, false, 0);
        menu.draw(multiplayer::MenuScreen::Choose, "", "", 1500, 600);
        require(menu.takeCommand() == multiplayer::MenuCommand::SinglePlayer, "Resized menu hit testing must follow its layout");
        require(glGetError() == GL_NO_ERROR, "Menu/HUD transitions must not introduce GL errors");
        draw(multiplayer::MenuScreen::Host);
        menu.pointer(160.f / 960,315.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        capture("-host-scaled", multiplayer::MenuScreen::Host);
        menu.pointer(160.f / 960,390.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        capture("-host-classic", multiplayer::MenuScreen::Host);
        capture("-hosting-only-classic", multiplayer::MenuScreen::HostingOnly);
        draw(multiplayer::MenuScreen::Host);
        theme(true); capture("-host-modern", multiplayer::MenuScreen::Host);
        capture("-hosting-only-modern", multiplayer::MenuScreen::HostingOnly);
        draw(multiplayer::MenuScreen::Host);
        menu.pointer(380.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        draw(multiplayer::MenuScreen::Host);
        menu.pointer(160.f / 960,245.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        capture("-racing-random-modern", multiplayer::MenuScreen::Host);
        menu.pointer(740.f / 960,324.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        key(GLFW_KEY_DOWN); key(GLFW_KEY_ENTER);
        capture("-racing-in-town-modern", multiplayer::MenuScreen::Host);
        menu.pointer(160.f / 960,315.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        capture("-racing-installed-modern", multiplayer::MenuScreen::Host);
        menu.pointer(480.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        theme(false); capture("-training-empty-classic", multiplayer::MenuScreen::Host);
        menu.pointer(650.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        capture("-arena-classic", multiplayer::MenuScreen::Host);
        theme(true); capture("-arena-modern", multiplayer::MenuScreen::Host);
        menu.pointer(820.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        capture("-campaign-modern",multiplayer::MenuScreen::Host);
        {
            multiplayer::CampaignSaves saves(campaignDirectory);
            const auto fixtureNow = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const auto seedRun = [&](const char* name, std::uint32_t completed, std::int64_t played,
                                     bool singlePlayer = false, bool archived = false) {
                const auto run = saves.create(name);
                const auto path = campaignDirectory / (run.id + ".run");
                nlohmann::json data;
                { std::ifstream input(path); input >> data; }
                data["completed"] = completed;
                data["last_played"] = fixtureNow - (600 - played) * 60000;
                data["single_player"] = singlePlayer;
                data["archived"] = archived;
                std::ofstream(path,std::ios::binary) << data.dump() << '\n';
                return saves.read(run.id);
            };
            const auto friends = seedRun("Friday friends", 1, 100);
            const auto solo = seedRun("Solo route", 0, 200, true);
            const auto finished = seedRun("Finished group", 3, 400);
            const auto archived = seedRun("Archived group", 1, 500, false, true);
            const auto unplayed = saves.create("Unused group");
            std::ofstream(campaignDirectory / "previous.json") << R"({"version":3})";
            auto* context = Rml::GetContext("main-menu");
            auto* document = context->GetDocument(0);
            const auto element = [&](const char* id) -> Rml::Element& {
                auto* found = document->GetElementById(id);
                require(found != nullptr, "Missing campaign menu control");
                return *found;
            };
            const auto runRow = [&](const std::string& id) -> Rml::Element* {
                auto& list = element("campaign-run-list");
                for (int i = 0; i < list.GetNumChildren(); ++i) {
                    auto* row = list.GetChild(i);
                    if (row->GetAttribute<Rml::String>("data-run", "") == id) return row;
                }
                return nullptr;
            };
            const auto selectRun = [&](const std::string& id) {
                auto* row = runRow(id);
                require(row != nullptr, "Saved run must appear in the campaign list");
                clickElement(*row, multiplayer::MenuScreen::Host);
            };
            draw();
            require(element("continue-run-name").GetInnerRML().find("Solo route") != std::string::npos &&
                    element("continue-run-detail").GetInnerRML().find("Single player") != std::string::npos,
                    "Continue must identify the newest incomplete active run and its latest mode");
            capture("-campaign-continue-modern", multiplayer::MenuScreen::Choose);
            {
                const auto low = element("play-single").GetAbsoluteOffset(Rml::BoxArea::Border);
                menu.pointer((low.x + 30) / 960, (low.y + 20) / 600); draw();
            }
            key(GLFW_KEY_UP); draw();
            require(context->GetFocusElement() == &element("continue-run"),
                    "Arrow navigation must focus the selected Continue shortcut");
            key(GLFW_KEY_ENTER); draw();
            require(menu.takeCommand() == multiplayer::MenuCommand::ContinueSinglePlayer && saves.list().size() == 5,
                    "Continue must navigate to saved-run setup without creating or launching a run");
            draw(multiplayer::MenuScreen::SinglePlayer);
            require(menu.hostOptions(true).campaignRun == solo.id,
                    "Continue must select the displayed solo run for checkpoint review");
            draw(multiplayer::MenuScreen::Host);
            require(element("campaign-error").GetInnerRML().find("Skipped") != std::string::npos &&
                    std::filesystem::exists(campaignDirectory / "previous.json"), "Incompatible run was hidden without notice");
            require(runRow(archived.id) == nullptr && runRow(finished.id) != nullptr,
                    "The run list must hide archived runs while retaining completed runs");
            selectRun(friends.id);
            require(menu.hostOptions().campaignRun == friends.id && saves.read(friends.id).completed == 1 &&
                    saves.read(solo.id).completed == 0 && element("host-start").GetInnerRML().find("CONTINUE") != std::string::npos,
                    "Switching runs must preserve independent progress and offer Continue");
            require(element("campaign-next").GetInnerRML().find("Supply run") != std::string::npos &&
                    !element("campaign-checkpoint").GetInnerRML().empty(),
                    "Existing runs must show their next mission and restart checkpoint");
            element("campaign-run-list").SetScrollTop(0); draw(multiplayer::MenuScreen::Host);
            capture("-campaign-runs-modern", multiplayer::MenuScreen::Host);
            element("campaign-run-list").SetScrollTop(0);
            capture("-campaign-runs-modern-small", multiplayer::MenuScreen::Host, 640, 400);
            theme(false); draw(multiplayer::MenuScreen::Host);
            element("campaign-run-list").SetScrollTop(0);
            capture("-campaign-runs-classic", multiplayer::MenuScreen::Host);
            require(element("campaign-brief").GetScrollHeight() < 150,
                    "Classic mission briefings must retain their reading width when a scrollbar appears");
            capture("-campaign-runs-classic-small", multiplayer::MenuScreen::Host, 640, 400);
            theme(true); draw(multiplayer::MenuScreen::Host);
            selectRun(finished.id);
            require(element("host-start").HasAttribute("disabled"), "Completed runs must not offer a launch");
            selectRun(unplayed.id);
            require(saves.read(unplayed.id).lastPlayed == 0 && !element("campaign-last-played").GetInnerRML().empty(),
                    "Unplayed runs must remain selectable without inventing a last-played date");
            clickElement(element("campaign-manage"), multiplayer::MenuScreen::Host);
            key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
            require(menu.takeCommand() == multiplayer::MenuCommand::None && element("campaign-dialog").IsVisible(true),
                    "Enter in run management must stay in the dialog and never launch setup");
            key(GLFW_KEY_ESCAPE); draw(multiplayer::MenuScreen::Host);
            require(menu.takeCommand() == multiplayer::MenuCommand::None && !element("campaign-dialog").IsVisible(true),
                    "Escape must dismiss run management before returning to the main menu");
            clickElement(element("campaign-manage"), multiplayer::MenuScreen::Host);
            clickElement(element("campaign-rename"), multiplayer::MenuScreen::Host);
            key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("Unused renamed"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
            require(saves.read(unplayed.id).name == "Unused group", "Renaming must wait for its explicit save action");
            key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
            require(saves.read(unplayed.id).name == "Unused renamed" && !element("campaign-dialog").IsVisible(true),
                    "The focused rename action must persist the name and close management");
            clickElement(element("campaign-manage"), multiplayer::MenuScreen::Host);
            capture("-campaign-manage-modern", multiplayer::MenuScreen::Host);
            capture("-campaign-manage-modern-small", multiplayer::MenuScreen::Host, 640, 400);
            clickElement(element("campaign-archive"), multiplayer::MenuScreen::Host);
            require(saves.read(unplayed.id).archived && runRow(unplayed.id) == nullptr,
                    "Archiving must preserve progress and remove the run from the active list");
            clickElement(element("campaign-show-archived"), multiplayer::MenuScreen::Host);
            selectRun(unplayed.id);
            require(element("host-start").HasAttribute("disabled"), "Archived runs must be restored before continuing");
            capture("-campaign-archived-modern", multiplayer::MenuScreen::Host);
            clickElement(element("campaign-manage"), multiplayer::MenuScreen::Host);
            clickElement(element("campaign-archive"), multiplayer::MenuScreen::Host);
            require(!saves.read(unplayed.id).archived, "Restore must return an archived run to active saves");
            clickElement(element("campaign-manage"), multiplayer::MenuScreen::Host);
            clickElement(element("campaign-delete"), multiplayer::MenuScreen::Host);
            require(context->GetFocusElement() == &element("campaign-dialog-cancel"),
                    "Delete confirmation must initially focus its safe Cancel action");
            key(GLFW_KEY_TAB, GLFW_MOD_SHIFT); draw(multiplayer::MenuScreen::Host);
            require(context->GetFocusElement() == &element("campaign-delete-confirm"), "Delete confirmation must trap reverse Tab");
            key(GLFW_KEY_TAB); draw(multiplayer::MenuScreen::Host);
            require(context->GetFocusElement() == &element("campaign-dialog-cancel"), "Delete confirmation must trap Tab");
            capture("-campaign-delete-modern", multiplayer::MenuScreen::Host);
            key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
            require(saves.read(unplayed.id).name == "Unused renamed" && menu.takeCommand() == multiplayer::MenuCommand::None,
                    "Default delete confirmation must cancel without changing the save or launching");
            clickElement(element("campaign-manage"), multiplayer::MenuScreen::Host);
            clickElement(element("campaign-delete"), multiplayer::MenuScreen::Host);
            clickElement(element("campaign-delete-confirm"), multiplayer::MenuScreen::Host);
            require(!std::filesystem::exists(campaignDirectory / (unplayed.id + ".run")) && saves.list().size() == 4,
                    "Confirmed deletion must remove only the selected run");
            clickElement(element("campaign-new"), multiplayer::MenuScreen::Host);
            require(saves.list().size() == 4 && element("host-start").GetInnerRML().find("START NEW") != std::string::npos,
                    "New run navigation must show a distinct action without creating a save");
            clickElement(element("campaign-name"), multiplayer::MenuScreen::Host);
            key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("Weekend run"); key(GLFW_KEY_ENTER); draw(multiplayer::MenuScreen::Host);
            const auto newRun = menu.hostOptions(true).campaignRun;
            require(saves.read(newRun).name == "Weekend run" && saves.list().size() == 5 &&
                    menu.hostOptions(true).campaignRun == newRun && saves.list().size() == 5,
                    "Starting a new named run must create once and retain its identity for launch retry");
            saves.played(friends.id, false);
            draw();
            require(element("continue-run-name").GetInnerRML().find("Friday friends") != std::string::npos &&
                    element("continue-run-detail").GetInnerRML().find("Host game") != std::string::npos,
                    "Returning from setup must refresh Continue to the latest hosted run");
            clickElement(element("continue-run"), multiplayer::MenuScreen::Choose);
            require(menu.takeCommand() == multiplayer::MenuCommand::ContinueHost, "Hosted Continue must enter Host Game setup");
            draw(multiplayer::MenuScreen::Host);
            require(menu.hostOptions().campaignRun == friends.id, "Hosted Continue must retain the selected run and editable port");
        }
        {
            multiplayer::BriefingView briefing(ui);
            multiplayer::MissionStatus status;
            status.revision=7; status.coordinator=1; status.campaign=true;
            status.title="Máriabesnyő / Friday friends / 01 / Escape the houses";
            status.description=multiplayer::campaignMissionBriefing(0);
            status.objective="Progress: 0 / 3 missions completed";
            status.members={{1,"Mara",false,false},{2,"Dániel",false,false},{3,"Eszter",true,false}};
            briefing.draw(status,1,960,600);
            briefing.key(GLFW_KEY_ENTER,GLFW_PRESS);
            require(!briefing.takeControl(),"Briefing started before everyone was ready");
            briefing.key(GLFW_KEY_R,GLFW_PRESS);
            const auto ready=briefing.takeControl();
            require(ready && ready->ready && ready->action==multiplayer::MissionAction::Ready && ready->revision==7,
                    "Briefing ready control lost its revision or action");
            for (auto& member:status.members) member.ready=true;
            briefing.draw(status,2,960,600); briefing.key(GLFW_KEY_ENTER,GLFW_PRESS);
            require(!briefing.takeControl(),"Guest briefing offered leader start");
            briefing.draw(status,1,960,600); briefing.key(GLFW_KEY_ENTER,GLFW_PRESS);
            const auto begin=briefing.takeControl();
            require(begin && begin->action==multiplayer::MissionAction::Start,"Leader could not start the ready team");
            for (auto& member:status.members) member.ready=false;
            glDisable(GL_SCISSOR_TEST); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            briefing.draw(status,1,960,600);
            if (argc>2) {
                std::vector<unsigned char> pixels(960*600*3); glPixelStorei(GL_PACK_ALIGNMENT,1);
                glReadPixels(0,0,960,600,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
                std::ofstream output(std::string(argv[2])+"-briefing.ppm",std::ios::binary);
                output << "P6\n960 600\n255\n";
                for (int y=599;y>=0;--y) output.write(reinterpret_cast<const char*>(pixels.data()+y*960*3),960*3);
                require(bool(output),"Cannot save briefing capture");
            }
            briefing.pointer(120.f/960,505.f/600); briefing.button(true); briefing.button(false);
            require(briefing.takeLeave(),"Briefing leave button is not clickable");
            unsigned editorRequests = 0;
            briefing.setEditor(&menu,[&]() -> multiplayer::CharacterCreation& {
                ++editorRequests;
                return *creation;
            });
            status.owner=1; status.onHold=true; status.missionName="Supply run";
            status.title="Máriabesnyő / Friday friends / 02 / Supply run";
            status.description=multiplayer::campaignMissionBriefing(1);
            status.progress="Return truck   /   1/3 home   /   6/36 optional supplies";
            status.notice="Operator lost. Choose a replacement to retry.";
            status.hint=multiplayer::campaignConfig().missions[1].failureDebriefing;
            status.operatorId=creation->library().activeId();
            status.operators.push_back({status.operatorId,.74f,true});
            auto* doc=Rml::GetContext("mission-briefing")->GetDocument(0);
            const auto render=[&](const std::string& name="") {
                glDisable(GL_SCISSOR_TEST); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                briefing.draw(status,1,960,600);
                if (argc<=2 || name.empty()) return;
                std::vector<unsigned char> data(960*600*3);
                glReadPixels(0,0,960,600,GL_RGB,GL_UNSIGNED_BYTE,data.data());
                std::ofstream out(std::string(argv[2])+"-"+name+".ppm",std::ios::binary);
                out<<"P6\n960 600\n255\n";
                for (int y=599;y>=0;--y) out.write(reinterpret_cast<const char*>(data.data()+y*960*3),960*3);
            };
            const auto press=[&](const char* id) {
                auto* item=doc->GetElementById(id);
                require(item && item->IsVisible(true),"Missing campaign briefing action");
                const auto point=item->GetAbsoluteOffset(Rml::BoxArea::Border)+item->GetBox().GetSize(Rml::BoxArea::Border)*.5f;
                briefing.pointer(point.x/960,point.y/600); briefing.button(true); briefing.button(false);
                render();
            };
            briefing.draw(status,2,960,600);
            require(!doc->GetElementById("briefing-reset")->IsVisible(true),"Guest can see the host reset control");
            require(doc->GetElementById("briefing-leave")->GetInnerRML()=="LEAVE SESSION","Guest exit is personal");
            render("retry");
            require(doc->GetElementById("briefing-start")->GetInnerRML()=="RETRY MISSION","Missing retry option");
            auto* debrief=doc->GetElementById("failure-debriefing");
            require(debrief && debrief->IsVisible(true) && !status.hint.empty() &&
                    debrief->GetInnerRML()==Rml::StringUtilities::EncodeRml(status.hint) &&
                    debrief->GetScrollHeight()<=debrief->GetClientHeight(),
                "The supply debriefing must be readable in full on the retry screen");
            press("briefing-reset");
            render("reset");
            require(doc->GetElementById("briefing-cancel")==Rml::GetContext("mission-briefing")->GetFocusElement(),
                "Reset confirmation did not focus Cancel");
            press("briefing-confirm");
            require(!briefing.takeControl(),"One click reset a mission");
            briefing.button(true);
            std::this_thread::sleep_for(std::chrono::milliseconds(2050));
            render();
            briefing.button(false);
            const auto reset=briefing.takeControl();
            require(reset && reset->action==multiplayer::MissionAction::Reset,
                "A sustained hold did not confirm the owner's reset");
            render();
            require(!editorRequests, "Opening a briefing unnecessarily loaded the whole character roster");
            press("briefing-pool");
            require(editorRequests==1, "The switch dialog did not access the roster");
            render("pool");
            const auto count=creation->library().characters().size();
            briefing.key(GLFW_KEY_ESCAPE,GLFW_PRESS);
            status.members.front().dead=true;
            status.operators.front().health=0;
            render("loss-roster");
            require(doc->GetElementById("briefing-roster")->GetInnerRML().find("dead-head.png")!=std::string::npos,
                "The briefing roster lost the fallen operator icon");
            press("briefing-pool");
            render("replacement");
            require(doc->GetElementById("pool-list")->GetInnerRML().find("dead-head.png")!=std::string::npos,
                "Fallen character still has a living portrait in the operator pool");
            press("briefing-random");
            press("briefing-random");
            require(creation->library().characters().size()==count,"Rerolls created unwanted operators");
            render("random");
            press("briefing-choose");
            const auto selected=briefing.takeControl();
            require(selected && selected->action==multiplayer::MissionAction::ChooseOperator && selected->ready &&
                selected->operatorId==creation->library().activeId() && creation->library().characters().size()==count+1,
                "Use and ready must save exactly one operator");
            status.operatorId=selected->operatorId;
            status.onHold=false; status.running=status.victory=status.canReturn=true;
            status.title="Máriabesnyő / Friday friends / 03 / Basilica";
            status.description=multiplayer::campaignMissionBriefing(2);
            status.notice="Victory saved.";
            status.objective="Progress: 2 / 3 missions completed";
            status.members={{1,"Mara",true,false},{2,"Dániel",false,true},{3,"Eszter",false,true},
                {4,"Anna",true,false},{5,"Nóra",true,false},{6,"Sam",false,false},{7,"Miki",false,true},{8,"Péter",false,false}};
            render("recall");
            require(!debrief->IsVisible(true),"The failure debriefing leaked into the next mission");
            press("briefing-recall");
            render("confirm-recall");
            press("briefing-confirm");
            const auto recall=briefing.takeControl();
            require(recall && recall->action==multiplayer::MissionAction::Recall,"Recall confirmation did not send");
            status.recallSeconds=40;
            render();
            press("briefing-recall");
            const auto cancel=briefing.takeControl();
            require(cancel && cancel->action==multiplayer::MissionAction::CancelRecall,"Could not cancel recall");
            status.recallSeconds=0;
            status.victory=status.canReturn=false;
            status.hint.clear(); status.notice.clear();
            render("host-briefing");
            press("briefing-leave");
            render("save-and-exit");
            require(!briefing.takeLeave() && !briefing.takeControl() &&
                    doc->GetElementById("confirm-detail")->GetInnerRML()=="All players will be disconnected." &&
                    doc->GetElementById("briefing-cancel")==Rml::GetContext("mission-briefing")->GetFocusElement(),
                "The host must confirm exit for everyone from briefing");
            press("briefing-cancel");
            require(!briefing.takeLeave() && !briefing.takeControl(),"Cancel disconnected the host");
            press("briefing-leave"); press("briefing-confirm");
            const auto exit=briefing.takeControl();
            require(!briefing.takeLeave() && exit && exit->action==multiplayer::MissionAction::SaveAndExit &&
                exit->revision==status.revision,"The host must wait for the server to save before disconnecting");
            status.running=false; status.onHold=status.paused=true;
            status.progress="Saved field positions, equipment and injuries";
            for (auto& member:status.members) { member.ready=true; member.deployed=false; }
            render("paused");
            require(doc->GetElementById("briefing-start")->GetInnerRML()=="RESUME MISSION","Missing resume option");
            press("briefing-start");
            const auto resume=briefing.takeControl();
            require(resume && resume->action==multiplayer::MissionAction::Start && resume->revision==status.revision,
                "Resume did not start the saved mission for the ready team");
            status.savePending=true;
            render();
            require(!doc->GetElementById("briefing-leave")->IsVisible(true) &&
                doc->GetElementById("briefing-save")->IsVisible(true),"A failed checkpoint needs to be saved before exit");
            require(!doc->GetElementById("briefing-report")->IsVisible(true), "Reports offered to a local host");
            briefing.enableReports(true);
            render();
            press("briefing-report");
            require(briefing.takeReport(), "Briefing report button did not open reports");
        }
        {
            namespace diag = multiplayer::diagnostics;
            diag::Client log(directory / "diagnostics", {}, false);
            log.welcome("127.0.0.1:27020");
            for (int i = 0; i < 250; ++i) log.record("diagnostic line " + std::to_string(i));
            viewer::Settings preferences;
            multiplayer::ReportView reports(ui, log, preferences, "127.0.0.1:27020");
            reports.open();
            auto* doc = Rml::GetContext("diagnostic-report")->GetDocument(0);
            const auto render = [&](const std::string& name = "") {
                glDisable(GL_SCISSOR_TEST); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                reports.draw(960, 600);
                if (argc <= 2 || name.empty()) return;
                std::vector<unsigned char> data(960 * 600 * 3);
                glReadPixels(0, 0, 960, 600, GL_RGB, GL_UNSIGNED_BYTE, data.data());
                std::ofstream out(std::string(argv[2]) + "-" + name + ".ppm", std::ios::binary);
                out << "P6\n960 600\n255\n";
                for (int y = 599; y >= 0; --y) out.write(reinterpret_cast<const char*>(data.data() + y * 960 * 3), 960 * 3);
            };
            const auto press = [&](const char* id) {
                auto* item = doc->GetElementById(id);
                require(item && item->IsVisible(true), "Missing report action");
                const auto point = item->GetAbsoluteOffset(Rml::BoxArea::Border) + item->GetBox().GetSize(Rml::BoxArea::Border) * .5f;
                reports.pointer(point.x/960, point.y/600); reports.button(true); reports.button(false); render();
            };
            render("report");
            const auto checked = [&](const char* id) { return doc->GetElementById(id)->HasAttribute("checked"); };
            require(checked("logs") && checked("settings") && !checked("system") && !checked("hardware") &&
                !checked("dump") && !checked("auto") && doc->GetElementById("dump")->HasAttribute("disabled"),
                "Report default checkboxes changed");
            press("auto");
            require(log.outbox.automatic(), "Network reporting opt-in did not persist");
            press("auto");
            require(!log.outbox.automatic(), "Network reporting opt-out did not persist");
            press("comment");
            for (char c : std::string("Test <message>")) reports.character(c);
            press("preview");
            render("preview");
            require(doc->GetElementById("content")->GetInnerRML().find("game-settings.json") != std::string::npos &&
                !doc->GetElementById("file3")->IsVisible(true), "Incorrect preview file list");
            press("file1");
            require(doc->GetElementById("content")->GetInnerRML().find("line 249") != std::string::npos,
                "Long log must open on the last page");
            press("first");
            require(doc->GetElementById("content")->GetInnerRML().find("line 0") != std::string::npos,
                "First log page unavailable");
            reports.key(GLFW_KEY_ESCAPE, GLFW_PRESS, 0); render();
            press("system");
            press("hardware");
            press("preview");
            log.record("after preview");
            press("send");
            diag::Assembly sent;
            for (int tick = 0; tick < 8; ++tick) log.outbox.pump(tick, [&](auto bytes) { sent.append(bytes); return true; });
            const auto report = diag::Report::decode(sent.bytes);
            require(report.comment == "Test <message>" && report.files[diag::Log].find("after preview") == std::string::npos &&
                !report.files[diag::Hardware].empty() && !report.files[diag::System].empty() && report.files[diag::Dump].empty(),
                "Preview and queued data differ");
            press("cancel");
            require(!reports.visible() && glGetError() == GL_NO_ERROR, "Report window failed to close");
            reports.open(); render();
            require(!checked("system") && !checked("hardware"), "Sensitive choices persisted across reports");
        }
        menu.pointer(200.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        theme(true); capture("-single-player-modern", multiplayer::MenuScreen::SinglePlayer);
        std::filesystem::remove_all(directory);
        std::cout << "Menu themes, scenario categories, offline setup, empty launch guards, roster, named saves, native preview, clothing, dyes, unsaved guards, retirement and resize passed.\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
