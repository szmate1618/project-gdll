#include "client/menu_view.hpp"
#include "client/briefing_view.hpp"
#include "campaign.hpp"
#include "client/character_creation.hpp"
#include "client/character_profile.hpp"
#include "gui/hud.hpp"
#include "inventory/inventory_config.hpp"
#include "opengl.hpp"
#include <GLFW/glfw3.h>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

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
        const std::filesystem::path ui = VIEWER_HUD_DIR;
        const auto directory = std::filesystem::path(argc > 1 ? argv[1] : "build") /
            ("editor-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory / "scenarios");
        std::ofstream(directory / "scenarios/idle.toml") << "[zombies.residents]\ncount = 7\n";
        std::ofstream(directory / "scenarios/yards.toml") << "version=6\n[dogs.yards]\ncount=75\n";
        std::ofstream(directory / "scenarios/z-recover.toml") << "[zombies.residents]\ncount = -1\n";
        std::filesystem::create_directories(directory / "scenarios/racing");
        std::ofstream(directory / "scenarios/racing/circuit.toml") <<
            "version = 7\nlevel = 'assets/test.glb'\n[race]\nvehicle = 'toyota_corolla_1999'\nlaps = 5\n"
            "start_finish = [[0,0],[8,0]]\ncheckpoints = [[[12,0],[12,8]]]\n"
            "[[race.starts]]\nposition = [2,-5]\nyaw = 0\n";
        std::unique_ptr<multiplayer::CharacterCreation> creation; // Must outlive the borrowed editor binding.
        multiplayer::MenuView menu(ui);
        multiplayer::Options hostDefaults;
        menu.configureHost(hostDefaults, {directory / "scenarios"});
        const auto draw = [&](multiplayer::MenuScreen screen = multiplayer::MenuScreen::Choose) {
            menu.draw(screen, "Status <&> stays literal", "TEST FACE", 960, 600);
        };
        const auto key = [&](int code, int mods = 0) {
            menu.key(code, GLFW_PRESS, mods); menu.key(code, GLFW_RELEASE, mods);
        };
        const auto type = [&](const char* text) { for (; *text; ++text) menu.character(*text); };
        const auto theme = [&](bool modern) {
            menu.pointer((modern ? 860.f : 775.f) / 960, 65.f / 600);
            menu.button(0, true, 0); menu.button(0, false, 0);
        };
        draw();
        require(near(color(5, 5), {43, 45, 47}), "Modern must be the initial theme");
        key(GLFW_KEY_F6); draw();
        require(near(color(5, 5), {43, 45, 47}), "F6 must leave the theme unchanged");
        theme(false); draw();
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
        std::ofstream(directory / "scenarios/z-recover.toml") << "[zombies.residents]\ncount = 3\n";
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
            draw(multiplayer::MenuScreen::Loading);
            key(GLFW_KEY_ESCAPE); draw(multiplayer::MenuScreen::Loading);
            require(menu.takeCommand() == multiplayer::MenuCommand::Cancel, "Loading must remain cancellable beside the HUD");
        }
        draw();
        require(near(color(5, 5), {43, 45, 47}), "Returning from gameplay must retain the modern theme");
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
        const auto capture = [&](const char* suffix, multiplayer::MenuScreen screen = multiplayer::MenuScreen::Character) {
                if (argc <= 2) return;
                glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                draw(screen);
                std::vector<unsigned char> image(960 * 600 * 3);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, 960, 600, GL_RGB, GL_UNSIGNED_BYTE, image.data());
                std::ofstream output(std::string(argv[2]) + suffix + ".ppm", std::ios::binary);
                output << "P6\n960 600\n255\n";
                for (int y = 599; y >= 0; --y) output.write(reinterpret_cast<const char*>(image.data() + y * 960 * 3), 960 * 3);
                require(bool(output), "Cannot save editor QA capture");
            };
        const auto disabledRetire = color(80,472);
        click(145,480);
        require(!creation->hasCharacter() && color(80,472) == disabledRetire && near(color(450,410), {36,38,40}),
                "Retire without a saved selection must stay disabled and must not open a dialog");
        const auto idleNew = color(80,170);
        menu.pointer(145.f/960,177.f/600); draw(multiplayer::MenuScreen::Character);
        require(color(80,170)[0] > idleNew[0], "Character action buttons must brighten on hover");
        menu.pointer(950.f/960,590.f/600); draw(multiplayer::MenuScreen::Character);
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
            click(680,185 + 47 * role++); key(GLFW_KEY_A, GLFW_MOD_CONTROL); type(value); draw(multiplayer::MenuScreen::Character);
        }
        require(creation->color(multiplayer::CharacterColorTarget::Base) == multiplayer::CharacterCanvas::Color{0x12,0x34,0x56,255} &&
                creation->color(multiplayer::CharacterColorTarget::Brush) == multiplayer::CharacterCanvas::Color{0xab,0xcd,0xef,255} &&
                creation->color(multiplayer::CharacterColorTarget::Face) == multiplayer::CharacterCanvas::Color{0xfe,0xdc,0xba,255},
                "Base, brush and face inputs must control independent colors");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL); type("ZZZZZZ"); draw(multiplayer::MenuScreen::Character);
        click(800,560);
        require(creation->library().characters().empty(), "Invalid color input must prevent saving");
        click(798,278);
        require(creation->color(multiplayer::CharacterColorTarget::Face) == multiplayer::CharacterCanvas::Color{245,246,242,255},
                "Color presets must repair their selected role");
        click(824,441);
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
        // Mara is the second alphabetical row. Paint, then switch toward Aron.
        click(145,322);
        require(creation->selectedId() == mara, "Roster selection must load the saved character");
        menu.pointer(425.f / 960,360.f / 600); menu.button(0,true,0); draw(multiplayer::MenuScreen::Character);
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
        std::filesystem::remove_all(directory);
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
        menu.pointer(160.f / 960,390.f / 600); menu.button(0,true,0); menu.button(0,false,0); draw(multiplayer::MenuScreen::Host);
        capture("-host-classic", multiplayer::MenuScreen::Host);
        theme(true); capture("-host-modern", multiplayer::MenuScreen::Host);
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
        }
        menu.pointer(200.f / 960,150.f / 600); menu.button(0,true,0); menu.button(0,false,0);
        theme(true); capture("-single-player-modern", multiplayer::MenuScreen::SinglePlayer);
        std::cout << "Menu themes, scenario categories, offline setup, empty launch guards, roster, named saves, native preview, unsaved guards, retirement and resize passed.\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
