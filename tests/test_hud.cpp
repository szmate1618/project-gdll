#include "loadout_ids.hpp"
#include "inventory_fixture.hpp"
#include "gui/hud.hpp"
#include "gui/hud_recording.hpp"
#include "player_medical.hpp"
#include "inventory/item_config.hpp"
#include "inventory/pickup_placement.hpp"
#include "ground_items.hpp"
#include "weapons.hpp"
#include "weapon_reload.hpp"
#include "collision_world.hpp"
#include "inventory/inventory_config.hpp"
#include "minimap.hpp"
#include "minimap_fixture.hpp"
#include "opengl.hpp"
#include "camera.hpp"
#include "presentation_viewport.hpp"
#include <GLFW/glfw3.h>
#include <RmlUi/Core.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <thread>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
GLint integer(GLenum name) { GLint result; glGetIntegerv(name, &result); return result; }
std::array<int, 3> colorAt(const std::vector<unsigned char>& image, int width, int height, int x, int top) {
    const auto i = static_cast<std::size_t>((height - 1 - top) * width + x) * 3;
    return {image[i], image[i+1], image[i+2]};
}
bool isColor(std::array<int, 3> actual, std::array<int, 3> expected) {
    return std::abs(actual[0] - expected[0]) <= 2 && std::abs(actual[1] - expected[1]) <= 2 &&
           std::abs(actual[2] - expected[2]) <= 2;
}
std::vector<unsigned char> pixels(int width, int height) {
    std::vector<unsigned char> result(static_cast<std::size_t>(width) * height * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, result.data());
    return result;
}
std::size_t mapPixels(const std::vector<unsigned char>& image) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < image.size(); i += 3)
        if (image[i] == 0x3a && image[i+1] == 0x51 && image[i+2] == 0x44) ++count;
    return count;
}
void capture(const char* path, const std::vector<unsigned char>& image, int width, int height) {
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << width << ' ' << height << "\n255\n";
    for (int row = height - 1; row >= 0; --row)
        file.write(reinterpret_cast<const char*>(image.data() + row * width * 3), width * 3);
}
Rml::Element* bodyGrid(const std::string& reference) {
    auto* context = Rml::GetContext("game-hud");
    for (int i = 0; i < context->GetNumDocuments(); ++i) {
        auto* panel = context->GetDocument(i)->GetElementById("body-storage-slots");
        if (!panel) continue;
        Rml::ElementList grids;
        panel->GetElementsByClassName(grids, "storage-grid");
        for (auto* grid : grids)
            if (grid->GetAttribute<Rml::String>("data-storage", "") == reference) return grid;
    }
    throw std::runtime_error("Missing body grid " + reference);
}
Rml::Vector2f bodyCell(const std::string& reference, int column = 0, int row = 0) {
    auto* cell = bodyGrid(reference)->GetChild(row)->GetChild(column);
    return cell->GetAbsoluteOffset(Rml::BoxArea::Border) + cell->GetBox().GetSize(Rml::BoxArea::Border) * .5f;
}
constexpr auto holster = "body/hip_holster/holster";
constexpr auto chest = "body/chest_pouch/pouch";
constexpr auto leftSling = "body/left_shoulder_sling/carry";
struct StorageFixture {
    std::filesystem::path directory = std::filesystem::current_path() /
        ("hud-storage-fixture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    StorageFixture() {
        const std::filesystem::path ui(VIEWER_HUD_DIR);
        std::filesystem::create_directory(directory);
        std::filesystem::copy(ui, directory / "ui", std::filesystem::copy_options::recursive);
        const auto icons = ui.parent_path() / "data/assets/game-icons/hud";
        if (std::filesystem::is_directory(icons)) {
            std::filesystem::create_directories(directory / "data/assets/game-icons");
            std::filesystem::copy(icons, directory / "data/assets/game-icons/hud", std::filesystem::copy_options::recursive);
        }
        std::filesystem::copy(ui.parent_path() / "storage", directory / "storage", std::filesystem::copy_options::recursive);
        std::filesystem::create_directories(directory / "assets");
        std::filesystem::copy(std::filesystem::path(VIEWER_WEAPON_ASSETS), directory / "assets/weapons", std::filesystem::copy_options::recursive);
        std::filesystem::copy_file(ui.parent_path() / "inventory.toml", directory / "inventory.toml");
        std::filesystem::copy_file(ui.parent_path() / "skills.toml", directory / "skills.toml");
        std::filesystem::copy(ui.parent_path() / "skills", directory / "skills", std::filesystem::copy_options::recursive);
    }
    ~StorageFixture() { std::filesystem::remove_all(directory); }
    void select(const char* fields) const {
        std::ofstream(directory / "storage/loadout.toml") << "schema_version=1\n" << fields;
        // Storage-only variants have no items to place in unequipped gear.
        std::ofstream(directory / "inventory.toml") << "[weapons]\n";
    }
};
} // namespace

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(1280, 720, "HUD regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << '\n';
        const auto mapModel = minimapFixture();
        const auto mapSource = viewer::findMinimapSource(mapModel);
        require(mapSource.has_value(), "Missing test map source");
        GLuint mapTexture;
        glGenTextures(1, &mapTexture); glBindTexture(GL_TEXTURE_2D, mapTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, mapModel.images[0].rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        GLuint framebuffer, readFramebuffer, renderbuffer, color, vao, buffer, unpack, sampler, texture;
        glGenFramebuffers(1, &framebuffer); glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glGenTextures(1, &color); glBindTexture(GL_TEXTURE_2D, color);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "Incomplete HUD test framebuffer");
        glGenFramebuffers(1, &readFramebuffer); glBindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glGenRenderbuffers(1, &renderbuffer); glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        glGenVertexArrays(1, &vao); glBindVertexArray(vao);
        glGenBuffers(1, &buffer); glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glGenBuffers(1, &unpack); glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
        glBufferData(GL_PIXEL_UNPACK_BUFFER, 256, nullptr, GL_STATIC_DRAW);
        glGenSamplers(1, &sampler); glBindSampler(0, sampler);
        glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
        glActiveTexture(GL_TEXTURE3);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 8); glPixelStorei(GL_UNPACK_ROW_LENGTH, 32);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 3); glPixelStorei(GL_UNPACK_SKIP_ROWS, 2);
        glViewport(13, 17, 20, 30); glScissor(11, 19, 31, 41);
        glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_STENCIL_TEST);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        glDisable(GL_MULTISAMPLE);
        glEnable(GL_SAMPLE_COVERAGE); glSampleCoverage(0, GL_FALSE);
        glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        glEnable(GL_SAMPLE_MASK); glSampleMaski(0, 0);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
        glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_SUBTRACT);
        const auto clear = [] {
            glDisable(GL_SCISSOR_TEST); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
        };
        const auto checkState = [&] {
            require(integer(GL_DRAW_FRAMEBUFFER_BINDING) == GLint(framebuffer) &&
                    integer(GL_READ_FRAMEBUFFER_BINDING) == GLint(readFramebuffer) &&
                    integer(GL_RENDERBUFFER_BINDING) == GLint(renderbuffer), "HUD changed framebuffer/renderbuffer bindings");
            require(integer(GL_VERTEX_ARRAY_BINDING) == GLint(vao) && integer(GL_ARRAY_BUFFER_BINDING) == GLint(buffer),
                    "HUD changed geometry bindings");
            require(integer(GL_ACTIVE_TEXTURE) == GL_TEXTURE3 && integer(GL_PIXEL_UNPACK_BUFFER_BINDING) == GLint(unpack),
                    "HUD changed texture/upload bindings");
            glActiveTexture(GL_TEXTURE0);
            require(integer(GL_TEXTURE_BINDING_2D) == GLint(texture) && integer(GL_SAMPLER_BINDING) == GLint(sampler),
                    "HUD changed texture unit zero");
            glActiveTexture(GL_TEXTURE3);
            require(integer(GL_UNPACK_ALIGNMENT) == 8 && integer(GL_UNPACK_ROW_LENGTH) == 32 &&
                    integer(GL_UNPACK_SKIP_PIXELS) == 3 && integer(GL_UNPACK_SKIP_ROWS) == 2, "HUD changed pixel unpack state");
            require(glIsEnabled(GL_DEPTH_TEST) && glIsEnabled(GL_CULL_FACE) && glIsEnabled(GL_STENCIL_TEST) &&
                    glIsEnabled(GL_SCISSOR_TEST) && !glIsEnabled(GL_BLEND), "HUD changed GL enables");
            require(!glIsEnabled(GL_MULTISAMPLE) && glIsEnabled(GL_SAMPLE_COVERAGE) &&
                    glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE) && glIsEnabled(GL_SAMPLE_MASK),
                    "HUD changed multisample coverage state");
            require(integer(GL_BLEND_EQUATION_RGB) == GL_FUNC_REVERSE_SUBTRACT && integer(GL_BLEND_EQUATION_ALPHA) == GL_FUNC_SUBTRACT &&
                    integer(GL_BLEND_SRC_RGB) == GL_SRC_ALPHA && integer(GL_BLEND_DST_RGB) == GL_ONE &&
                    integer(GL_BLEND_SRC_ALPHA) == GL_ZERO && integer(GL_BLEND_DST_ALPHA) == GL_ONE,
                    "HUD changed blend state");
            std::array<GLint, 4> viewport{}, scissor{};
            glGetIntegerv(GL_VIEWPORT, viewport.data()); glGetIntegerv(GL_SCISSOR_BOX, scissor.data());
            require(viewport == std::array<GLint, 4>{13,17,20,30} && scissor == std::array<GLint, 4>{11,19,31,41},
                    "HUD changed viewport/scissor");
            require(glGetError() == GL_NO_ERROR, "HUD generated an OpenGL error");
        };
        viewer::HudState state;
        state.equipment = "Pistol <test>"; state.slot = 0; state.loaded = 7; state.reserve = 42;
        state.movement = "CROUCH"; state.yawDegrees = 225; state.speedMetersPerSecond = 1.5f / 3.6f;
        {
            auto inventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            glDisable(GL_SCISSOR_TEST); glClearColor(1, 1, 1, 1); glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
            hud.draw(state, 1280, 720); checkState();
            const auto bright = pixels(1280, 720);
            const auto backing = colorAt(bright, 1280, 720, 430, 34);
            require(backing[0] >= 212 && backing[0] <= 216 && backing[0] <= backing[1] && backing[1] <= backing[2],
                    "Bright scenery must give the gameplay HUD a charcoal backdrop");
            for (const auto& point : std::array<std::array<int, 2>, 5>{{{640,300}, {40,40}, {640,600}, {640,702}, {1200,200}}})
                require(isColor(colorAt(bright, 1280, 720, point[0], point[1]), {255,255,255}),
                        "Hidden HUD groups and empty prompt/capture labels must leave the scene unobscured");
            std::size_t captionBackground = 0;
            for (int y = 142; y < 157; ++y) for (int x = 1176; x < 1220; ++x)
                if (colorAt(bright, 1280, 720, x, y)[0] < 235) ++captionBackground;
            require(captionBackground > 120 && isColor(colorAt(bright, 1280, 720, 1150, 148), {255,255,255}),
                    "The first-frame map caption needs a backdrop fitted to its text");
            if (argc > 1) capture((std::string(argv[1]) + "-adaptive-bright-empty.ppm").c_str(), bright, 1280, 720);
        }
        for (const float brightness : {0.f, 1.f}) {
            auto inventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            auto voice = state;
            voice.voiceChat = true; voice.voice.available = true;
            voice.voice.muted = voice.voice.deafened = true;
            voice.voiceSpeakers = {"Alice", "Bob"};
            glDisable(GL_SCISSOR_TEST); glClearColor(brightness, brightness, brightness, 1); glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
            hud.draw(voice, 1280, 720); checkState();
            const auto frame = pixels(1280, 720);
            const auto controls = colorAt(frame, 1280, 720, 1200, 201);
            const auto speakers = colorAt(frame, 1280, 720, 1150, 247);
            require(controls == speakers, "Voice icons, labels and speaker names must share one adaptive backdrop");
            require(brightness == 0 ? isColor(controls, {0,0,0}) : controls[0] >= 212 && controls[0] <= 216,
                "Voice backing must be transparent over darkness and adapt to bright scenery");
            if (argc > 1) capture((std::string(argv[1]) + (brightness == 0 ? "-voice-adaptive-dark.ppm" : "-voice-adaptive-bright.ppm")).c_str(), frame, 1280, 720);
        }
        {
            auto inventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            auto labels = state;
            labels.prompt = "Enter: exit vehicle"; labels.mouseCaptured = false;
            labels.selectionSlot = 0; labels.commandWheelOpen = true;
            glDisable(GL_SCISSOR_TEST); glClearColor(1, 1, 1, 1); glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
            viewer::HudRecording recorded;
            hud.draw(labels, 1280, 720, 0, 0, &recorded); checkState();
            const auto bright = pixels(1280, 720);
            // Replace the visible labels, geometry, layout and adaptive opacity
            // before replaying. No input or UI updates should be needed.
            clear(); hud.draw(state, 960, 540); checkState();
            glDisable(GL_SCISSOR_TEST); glClearColor(1,1,1,1); glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
            hud.replay(recorded); checkState();
            require(pixels(1280, 720) == bright, "Replayed HUD differs after a layout change");
            const auto backgroundCount = [&](int left, int top, int right, int bottom) {
                std::size_t count = 0;
                for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x)
                    if (colorAt(bright, 1280, 720, x, y)[0] < 235) ++count;
                return count;
            };
            require(backgroundCount(550,590,730,610) > 500 && backgroundCount(590,684,690,708) > 400,
                    "New prompt and cursor labels need readable first-frame backdrops");
            require(backgroundCount(24,104,160,122) > 200 && backgroundCount(500,104,780,140) > 1000,
                    "Selection and command instructions need first-frame backdrops");
            require(isColor(colorAt(bright, 1280, 720, 615, 271), {214,214,214}) &&
                    isColor(colorAt(bright, 1280, 720, 644, 490), {214,214,214}) &&
                    isColor(colorAt(bright, 1280, 720, 640, 148), {214,214,214}),
                    "Command sectors must have their own adaptive charcoal backdrops through their straight edges");
            for (const auto& point : std::array<std::array<int, 2>, 4>{{{420,215}, {675,360}, {685,405}, {735,455}}})
                require(isColor(colorAt(bright, 1280, 720, point[0], point[1]), {255,255,255}),
                        "The command dial must leave its center, gaps and outer corners unobscured");
            require(isColor(colorAt(bright, 1280, 720, 400, 600), {255,255,255}) &&
                    isColor(colorAt(bright, 1280, 720, 400, 695), {255,255,255}),
                    "Centered labels must not darken the unused width of their containers");
            if (argc > 1) capture((std::string(argv[1]) + "-adaptive-bright.ppm").c_str(), bright, 1280, 720);
        }
        {
            auto inventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            clear();
            glScissor(0, 360, 1280, 360); glClearColor(1, 1, 1, 1); glClear(GL_COLOR_BUFFER_BIT);
            glScissor(11, 19, 31, 41);
            hud.draw(state, 1280, 720); checkState();
            const auto mixed = pixels(1280, 720);
            require(isColor(colorAt(mixed, 1280, 720, 430, 34), {214,214,214}) &&
                    isColor(colorAt(mixed, 1280, 720, 30, 590), {0,0,0}),
                    "HUD groups must adapt independently to local scene brightness");
        }
        std::vector<unsigned char> first;
        {
            auto hudInventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, hudInventory);
            clear(); hud.draw(state, 1280, 720); checkState();
            first = pixels(1280, 720);
            require(mapPixels(first) > 11400 && mapPixels(first) < 11800,
                    "HUD did not draw its map placeholder into the scene framebuffer");
            for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) {
                const auto i = static_cast<std::size_t>(y * 1280 + x) * 3;
                if (first[i] == 0x3a && first[i+1] == 0x51 && first[i+2] == 0x44)
                    require(x > 1100 && y > 550, "Minimap is not anchored to the upper right");
            }
            require(first[(680 * 1280 + 40) * 3] == 0, "Removed upper-left panel still obscures the scene");
            if (argc > 1) capture(argv[1], first, 1280, 720);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "Unchanged HUD state changed rendered output");
            auto seated = state;
            seated.movement = "DRIVING";
            seated.prompt = "Enter to stop driving / Space to brake / Caps Lock for camera";
            clear(); hud.draw(seated, 1280, 720); checkState();
            const auto noRadio = pixels(1280, 720);
            seated.carRadio = true;
            clear(); hud.draw(seated, 1280, 720); checkState();
            const auto tuned = pixels(1280, 720);
            if (argc > 1) capture((std::string(argv[1]) + "-radio.ppm").c_str(), tuned, 1280, 720);
            seated.carRadio = false;
            clear(); hud.draw(seated, 1280, 720); checkState();
            const auto off = pixels(1280, 720);
            require(tuned != noRadio && off != noRadio && tuned != off, "Station and radio switch need distinct readouts");
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "Radio display stayed visible on foot");
            state.missionObjective="Return truck to field HQ   /   1/2 home";
            state.missionHint="For the fenced yard, park and walk uphill through the southeast gate.";
            clear(); hud.draw(state,1280,720); checkState();
            require(first!=pixels(1280,720),"Mission progress and supply hint are missing");
            if (argc>1) capture((std::string(argv[1])+"-campaign.ppm").c_str(),pixels(1280,720),1280,720);
            state.missionObjective.clear(); state.missionHint.clear();
            state.birdWarning = "DIVE  /  FRONT RIGHT  /  [C] Go prone or sidestep";
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto warned = pixels(1280, 720);
            require(warned != first, "A targeted player must see the bird warning");
            if (argc > 1) capture((std::string(argv[1]) + "-birds.ppm").c_str(), warned, 1280, 720);
            state.birdWarning.clear();
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "The temporary bird warning must leave no overlay");
            state.health = 1.f;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto fullHealth = pixels(1280, 720);
            require(isColor(colorAt(fullHealth, 1280, 720, 270, 605), {89,196,156}),
                    "Full health must fill the existing health track");
            if (argc > 1) capture((std::string(argv[1]) + "-full-health.ppm").c_str(), fullHealth, 1280, 720);
            state.health = 2;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto highHealth = pixels(1280, 720);
            require(highHealth != fullHealth &&
                    isColor(colorAt(highHealth, 1280, 720, 270, 605), {89,196,156}) &&
                    !isColor(colorAt(highHealth, 1280, 720, 390, 605), {89,196,156}),
                    "Health above the default pool must display its percentage with a bounded bar");
            if (argc > 1) capture((std::string(argv[1]) + "-high-health.ppm").c_str(), highHealth, 1280, 720);
            state.health = .505f;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto injured = pixels(1280, 720);
            require(isColor(colorAt(injured, 1280, 720, 120, 605), {89,196,156}) &&
                    !isColor(colorAt(injured, 1280, 720, 250, 605), {89,196,156}),
                    "Fractional health must fill only the remaining part of the track");
            if (argc > 1) capture((std::string(argv[1]) + "-vitals.ppm").c_str(), injured, 1280, 720);
            state.seconds = 5; state.lastDamageSeconds = 5;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto impact = pixels(1280, 720);
            const auto edge = colorAt(impact, 1280, 720, 4, 360);
            require(edge[0] > 80 && edge[0] > edge[1] * 2 && edge[0] > edge[2] * 2,
                    "Successful damage must show a red pulse at the screen edge");
            require(colorAt(impact, 1280, 720, 640, 360) == colorAt(injured, 1280, 720, 640, 360),
                    "Damage feedback must leave the center of the scene unobscured");
            if (argc > 1) capture((std::string(argv[1]) + "-damage.ppm").c_str(), impact, 1280, 720);
            state.seconds = 6;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(injured == pixels(1280, 720), "Damage feedback must expire without changing health");
            state.health = 0.f;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(!isColor(colorAt(pixels(1280, 720), 1280, 720, 90, 605), {89,196,156}),
                    "Zero health must leave an empty health track");
            state.health.reset(); state.seconds = 0; state.lastDamageSeconds = -1;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "Unknown health must retain the original placeholder layout");
            state.stamina = 1; state.strain = .75f;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(isColor(colorAt(pixels(1280, 720), 1280, 720, 270, 639), {101,169,231}),
                    "Full stamina must fill its track");
            const auto fullStamina = pixels(1280, 720);
            state.stamina = 1.5f;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto highStamina = pixels(1280, 720);
            require(highStamina != fullStamina &&
                    isColor(colorAt(highStamina, 1280, 720, 270, 639), {101,169,231}) &&
                    !isColor(colorAt(highStamina, 1280, 720, 390, 639), {101,169,231}),
                    "150% stamina must update its percentage while keeping the bar inside its track");
            if (argc > 1) capture((std::string(argv[1]) + "-high-stamina.ppm").c_str(), highStamina, 1280, 720);
            state.stamina = .125f;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto exertion = pixels(1280, 720);
            require(isColor(colorAt(exertion, 1280, 720, 90, 639), {101,169,231}) &&
                    !isColor(colorAt(exertion, 1280, 720, 250, 639), {101,169,231}),
                    "Low stamina must show its remaining fraction");
            require(isColor(colorAt(exertion, 1280, 720, 200, 673), {236,105,98}) &&
                    !isColor(colorAt(exertion, 1280, 720, 250, 673), {236,105,98}),
                    "Strain must replace the weariness row with its current fill");
            if (argc > 1) capture((std::string(argv[1]) + "-exertion.ppm").c_str(), exertion, 1280, 720);
            state.strain = 1.5f;
            state.health = 1.f;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto highStrain = pixels(1280, 720);
            require(isColor(colorAt(highStrain, 1280, 720, 270, 673), {236,105,98}) &&
                    isColor(colorAt(highStrain, 1280, 720, 390, 673), {236,105,98}) &&
                    !isColor(colorAt(highStrain, 1280, 720, 410, 673), {236,105,98}),
                    "150% strain must extend its fill to one and a half times the original track width");
            require(colorAt(highStrain, 1280, 720, 293, 673)[2] > 180,
                    "The original frame's 100% edge must remain visible over the extended strain fill");
            if (argc > 1) capture((std::string(argv[1]) + "-high-strain.ppm").c_str(), highStrain, 1280, 720);
            state.health.reset(); state.stamina.reset(); state.strain.reset();
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "Unknown exertion must clear prior stamina and strain fills and values");
            const auto iconChanged = [&](const std::vector<unsigned char>& current, int left, int top, int width, int height) {
                for (int y = top; y < top + height; ++y) for (int x = left; x < left + width; ++x)
                    if (colorAt(first, 1280, 720, x, y) != colorAt(current, 1280, 720, x, y)) return true;
                return false;
            };
            for (const char* movement : {"STAND", "PRONE", "DRIVING", "PASSENGER", "FREE FLY"}) {
                state.movement = movement;
                clear(); hud.draw(state, 1280, 720); checkState();
                require(iconChanged(pixels(1280, 720), 588, 648, 22, 22), "Movement state failed to change its icon");
            }
            state.movement = "CROUCH"; state.mode = "SKILL";
            clear(); hud.draw(state, 1280, 720); checkState();
            require(iconChanged(pixels(1280, 720), 430, 648, 22, 22), "Skill selection failed to change its icon");
            state.mode = "ITEM";
            for (int slot = 1; slot < static_cast<int>(viewer::equipmentSlotCount); ++slot) {
                state.slot = slot;
                clear(); hud.draw(state, 1280, 720); checkState();
                require(!Rml::GetContext("game-hud")->GetDocument(0)->GetElementById("weapon")->GetClassNames().empty(),
                    "Every equipment slot must have a HUD icon class");
                require(iconChanged(pixels(1280, 720), 1048, 633, 66, 44), "Equipment state failed to change its icon");
            }
            state.slot = 0;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto beforeWheel = pixels(1280, 720);
            state.commandWheelOpen = true;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto centeredWheel = pixels(1280, 720);
            require(centeredWheel != beforeWheel, "Command wheel did not open");
            require(colorAt(centeredWheel, 1280, 720, 420, 220) == colorAt(beforeWheel, 1280, 720, 420, 220) &&
                    colorAt(centeredWheel, 1280, 720, 675, 360) == colorAt(beforeWheel, 1280, 720, 675, 360),
                    "Sector corners and gap around the cancel ring must leave the scene visible");
            require(colorAt(centeredWheel, 1280, 720, 685, 405) == colorAt(beforeWheel, 1280, 720, 685, 405) &&
                    colorAt(centeredWheel, 1280, 720, 735, 455) == colorAt(beforeWheel, 1280, 720, 735, 455),
                    "Outward sector separation must leave a parallel gap near and far from the center");
            if (argc > 1) capture((std::string(argv[1]) + "-wheel-center.ppm").c_str(), centeredWheel, 1280, 720);
            for (const auto offset : {glm::vec2(0, -100), glm::vec2(100, 60), glm::vec2(-100, 60), glm::vec2(0, 100)}) {
                state.commandWheelOffset = offset;
                clear(); hud.draw(state, 1280, 720); checkState();
                require(pixels(1280, 720) != centeredWheel, "Command sector and cursor did not respond to aim");
            }
            const std::array<glm::vec2, 5> pageOffsets{{{0, -190}, {181, -59}, {112, 154}, {-112, 154}, {-181, -59}}};
            for (std::size_t i = 0; i < pageOffsets.size(); ++i) {
                state.commandWheelOffset = pageOffsets[i];
                clear(); hud.draw(state, 1280, 720); checkState();
                const auto selectedPage = pixels(1280, 720);
                require(selectedPage != centeredWheel, "Outer page sector did not respond to aim");
                require(colorAt(selectedPage, 1280, 720, 640, 208) == colorAt(centeredWheel, 1280, 720, 640, 208),
                        "Selecting an outer page must clear the inner signal highlight");
                if (i == 0) require(isColor(colorAt(selectedPage, 1280, 720, 640, 142), {236,105,98}),
                        "Selected page's outer edge must use the shared coral accent");
                if (argc > 1) capture((std::string(argv[1]) + "-wheel-page-" + std::to_string(i) + ".ppm").c_str(), selectedPage, 1280, 720);
            }
            state.commandWheelOffset = {0, -100};
            state.signals = {{viewer::SignalKind::Danger, {.7f, .25f}, false},
                             {viewer::SignalKind::Move, {.95f, .5f}, true},
                             {viewer::SignalKind::Backup, {.2f, .4f}, false}};
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto sectorPixels = pixels(1280, 720);
            require(isColor(colorAt(sectorPixels, 1280, 720, 640, 208), {236,105,98}),
                    "Selected sector's curved outer edge must use the shared menu red accent");
            const auto sectorFill = colorAt(sectorPixels, 1280, 720, 670, 290);
            require(sectorFill[0] > 45 && sectorFill[0] < 80 && std::abs(int(sectorFill[0]) - sectorFill[1]) <= 1 &&
                    std::abs(int(sectorFill[0]) - sectorFill[2]) <= 1,
                    "Selected sector must brighten neutrally while retaining HUD transparency");
            require(colorAt(sectorPixels, 1280, 720, 750, 400) == colorAt(centeredWheel, 1280, 720, 750, 400),
                    "Selecting Danger must not highlight the Move sector");
            require(isColor(colorAt(sectorPixels, 1280, 720, 750, 400), {0,0,0}),
                    "Unselected sectors over dark scenery must remain transparent");
            if (argc > 1) capture((std::string(argv[1]) + "-wheel-danger.ppm").c_str(), pixels(1280, 720), 1280, 720);
            state.weaponSwitchDuration = 2; state.weaponSwitchRemaining = 1;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(isColor(colorAt(pixels(1280,720),1280,720,550,600),{245,246,242}),
                    "Weapon-switch progress must remain visible below the command-wheel instructions");
            if (argc > 1) capture((std::string(argv[1]) + "-wheel-switch.ppm").c_str(), pixels(1280,720),1280,720);
            state.weaponSwitchDuration = state.weaponSwitchRemaining = 0;
            clear(); hud.draw(state, 640, 360); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-wheel-small.ppm").c_str(), pixels(640, 360), 640, 360);
            state.commandWheelOpen = false; state.signals.clear();
            clear(); hud.draw(state, 1280, 720); checkState();
            require(pixels(1280, 720) == beforeWheel, "Closing wheel and expiring markers must restore gameplay HUD");
            state.selectionSlot = 1;
            state.weaponSwitchDuration = 4;
            state.weaponSwitchRemaining = 3;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto selecting = pixels(1280, 720);
            require(selecting != first, "Selection overlay and progress must render");
            require(isColor(colorAt(selecting, 1280, 720, 60, 95), {236,105,98}) &&
                    !isColor(colorAt(selecting, 1280, 720, 34, 51), {236,105,98}),
                    "Only the selected hotbar slot must carry the small coral marker");
            if (argc > 1) capture((std::string(argv[1]) + "-selection.ppm").c_str(), selecting, 1280, 720);
            state.selectionSlot = 5; state.weaponSwitchRemaining = 1;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(selecting != pixels(1280, 720), "Selected skill and progress changes must render");
            if (argc > 1) capture((std::string(argv[1]) + "-selection-skill.ppm").c_str(), pixels(1280, 720), 1280, 720);
            clear(); hud.draw(state, 640, 360); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-selection-small.ppm").c_str(), pixels(640, 360), 640, 360);
            state.selectionSlot = -1; state.weaponSwitchDuration = state.weaponSwitchRemaining = 0;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "Closing selection must restore the gameplay HUD");
            state.reloadDuration = 4; state.reloadRemaining = 3;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto reloading = pixels(1280, 720);
            require(reloading != first, "Reload progress must render without a weapon switch");
            if (argc > 1) capture((std::string(argv[1]) + "-reloading.ppm").c_str(), reloading, 1280, 720);
            state.reloadRemaining = 1;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(reloading != pixels(1280, 720), "Reload progress must advance with its remaining time");
            state.reloadDuration = state.reloadRemaining = 0;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "Finishing a reload must hide its progress");
            state.loaded = 3;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto changed = pixels(1280, 720);
            std::size_t differences = 0;
            for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) {
                const auto i = static_cast<std::size_t>(y * 1280 + x) * 3;
                if (first[i] == changed[i] && first[i+1] == changed[i+1] && first[i+2] == changed[i+2]) continue;
                ++differences;
                require(x > 1100 && y < 100, "Ammo update changed unrelated HUD content");
            }
            require(differences > 20, "Live ammunition did not update");
            state.yawDegrees = 269;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto westOfNorth = pixels(1280, 720);
            state.yawDegrees = 270;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto north = pixels(1280, 720);
            std::size_t compassChanges = 0;
            for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) {
                const auto i = static_cast<std::size_t>(y * 1280 + x) * 3;
                if (westOfNorth[i] == north[i] && westOfNorth[i+1] == north[i+1] && westOfNorth[i+2] == north[i+2]) continue;
                ++compassChanges;
                require(x > 410 && x < 870 && y > 630 && y < 700, "Compass wrap changed content outside its clipped ribbon");
            }
            require(compassChanges > 20 && compassChanges < 5000, "Compass did not scroll continuously across north");
            state.yawDegrees = 225;
            clear(); hud.draw(state, 640, 360); checkState();
            const auto small = pixels(640, 360);
            require(mapPixels(small) > 2850 && mapPixels(small) < 3000, "HUD did not scale its map on resize");
            hud.draw(state, 0, 0); checkState();
            hud.draw(state, 1280, 720); checkState();
            auto* gameplay = Rml::GetContext("game-hud")->GetDocument(0);
            for (const auto& heading : {std::pair{-90.f,"0°"}, {0.f,"90°"}, {90.f,"180°"}, {180.f,"270°"}}) {
                viewer::Camera camera; camera.setOrientation(heading.first,0);
                state.yawDegrees = camera.yawDegrees();
                clear(); hud.draw(state,1280,720); checkState();
                if (argc > 1 && heading.first == -90)
                    capture((std::string(argv[1])+"-compass-north.ppm").c_str(),pixels(1280,720),1280,720);
                require(gameplay->GetElementById("heading")->GetInnerRML() == heading.second,
                    "Top HUD compass must display the correct rendered cardinal bearing");
            }
            state.yawDegrees = 225;
            hud.setMinimap(*mapSource, mapTexture); checkState();
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto map = pixels(1280, 720);
            require(isColor(colorAt(map, 1280, 720, 1150, 50), {234,15,4}) &&
                    isColor(colorAt(map, 1280, 720, 1248, 50), {4,222,15}) &&
                    isColor(colorAt(map, 1280, 720, 1150, 120), {4,15,234}) &&
                    isColor(colorAt(map, 1280, 720, 1248, 120), {234,222,4}),
                    "Minimap orientation or display contrast is wrong");
            require(isColor(colorAt(map, 1280, 720, 1198, 50), {234,15,4}) &&
                    isColor(colorAt(map, 1280, 720, 1201, 50), {4,222,15}),
                    "Nearest-filtered minimap must retain a sharp texel boundary without blending");
            require(isColor(colorAt(map, 1280, 720, 1150, 35), {234,15,4}),
                    "300 m window must stay within the terrain's north edge");
            state.vehicleMapHeading = state.yawDegrees;
            state.yawDegrees = 0;
            clear(); hud.draw(state,1280,720); checkState();
            const auto lookingEast = pixels(1280,720);
            require(gameplay->GetElementById("heading")->GetInnerRML() == "90°",
                    "Driver compass must follow the camera");
            for (int y=76; y<92; ++y) for (int x=1192; x<1208; ++x)
                require(colorAt(map,1280,720,x,y) == colorAt(lookingEast,1280,720,x,y),
                        "Driver minimap marker followed a sideways glance");
            state.yawDegrees = *state.vehicleMapHeading;
            state.vehicleMapHeading.reset();
            state.position.x = 180;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto moved = pixels(1280, 720);
            // The 400 m terrain ends at X=200. A 300 m window centered at
            // X=180 must reach its edge 56.7% across the control, leaving blank
            // space afterward rather than repeating or stretching the texture.
            require(isColor(colorAt(moved, 1280, 720, 1170, 50), {4,222,15}) &&
                    isColor(colorAt(moved, 1280, 720, 1202, 50), {4,222,15}) &&
                    isColor(colorAt(moved, 1280, 720, 1215, 50), {18,26,20}),
                    "Minimap did not follow the player with a fixed 300 m window at the map edge");
            require(isColor(colorAt(moved, 1280, 720, 1200, 84), {89,196,156}), "Player marker moved away from the center");
            state.position.x = 0;
            clear(); hud.draw(state, 640, 360); checkState();
            const auto resizedMap = pixels(640, 360);
            require(isColor(colorAt(resizedMap, 640, 360, 575, 25), {234,15,4}) &&
                    isColor(colorAt(resizedMap, 640, 360, 624, 60), {234,222,4}),
                    "Resizing changed the minimap's world coverage or orientation");
            hud.setMinimapRoads(minimapRoadFixture()); checkState();
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto roads = pixels(1280, 720);
            require(isColor(colorAt(roads, 1280, 720, 1232, 50), {230,219,184}),
                    "Road surface must be flat-colored over satellite imagery, ignoring its source texture");
            require(isColor(colorAt(roads, 1280, 720, 1232, 10), {0,0,0}) &&
                    isColor(colorAt(roads, 1280, 720, 1232, 160), {0,0,0}), "Roads escaped the minimap rectangle");
            require(isColor(colorAt(roads, 1280, 720, 1150, 50), {234,15,4}), "Road overlay changed unrelated imagery");
            state.position.x = 90;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto centeredRoad = pixels(1280, 720);
            require(isColor(colorAt(centeredRoad, 1280, 720, 1200, 60), {230,219,184}) &&
                    isColor(colorAt(centeredRoad, 1280, 720, 1200, 84), {89,196,156}),
                    "Roads must follow the minimap center and remain below the player marker");
            state.position.x = 1000;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(isColor(colorAt(pixels(1280, 720), 1280, 720, 1224, 50), {18,26,20}),
                    "A panned minimap retained stale nearby road geometry");
            hud.setGameplayCaching(true);
            state.position.x = 0;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(isColor(colorAt(pixels(1280,720),1280,720,1232,50), {230,219,184}),
                    "Padded road map lost the road at its original location");
            state.position.x = 24;
            viewer::HudRecording recordedMap;
            clear(); hud.draw(state, 1280, 720, 0, 0, &recordedMap); checkState();
            const auto reused = pixels(1280,720);
            require(isColor(colorAt(reused,1280,720,1224,50), {230,219,184}) &&
                    isColor(colorAt(reused,1280,720,1232,50), {4,222,15}),
                    "Cached road coverage did not scroll with the satellite image");
            state.position.x = 1000;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(isColor(colorAt(pixels(1280,720),1280,720,1224,50), {18,26,20}),
                    "Leaving the cached region retained the old roads");
            clear(); hud.replay(recordedMap); checkState();
            require(pixels(1280,720) == reused, "Replayed map lost the original road cache position");
            hud.setGameplayCaching(false);
            state.position.x = 0;
            // A road just under one output pixel wide, limited to the north
            // half of the map, must retain partial coverage while scrolling.
            auto thinRoad = minimapRoadFixture();
            const std::array<glm::vec3, 4> thinCorners{{{40, 15, -110}, {42.5f, 15, -110},
                                                       {42.5f, 15, -30}, {40, 15, -30}}};
            for (std::size_t i = 0; i < thinCorners.size(); ++i)
                thinRoad.primitives.back().vertices[i].position = thinCorners[i];
            hud.setMinimapRoads(thinRoad); checkState();
            bool partialCoverage = false;
            for (int step = 0; step < 8; ++step) {
                state.position.x = step * .35f;
                clear(); hud.draw(state, 1280, 720); checkState();
                const auto movingRoad = pixels(1280, 720);
                int coverage = 0;
                for (int x = 1210; x < 1220; ++x) {
                    const auto red = colorAt(movingRoad, 1280, 720, x, 60)[0];
                    coverage += red - 4;
                    partialCoverage |= red > 10 && red < 224;
                }
                require(coverage > 100 && coverage < 280, "Subpixel road disappeared or changed width while scrolling");
                require(isColor(colorAt(movingRoad, 1280, 720, 1215, 120), {234,222,4}),
                        "Resolved road overlay is upside down or contaminated untouched satellite imagery");
            }
            require(partialCoverage, "Road edges lack multisampled partial coverage");
            state.position.x = 0;
            hud.setMinimapRoads(minimapRoadFixture());
            clear(); hud.draw(state, 640, 360); checkState();
            require(isColor(colorAt(pixels(640, 360), 640, 360, 616, 25), {230,219,184}),
                    "Road MSAA target did not follow HUD resize");
            state.mapPlayers = {{{70,-60},0,"PLAYER 2",false}, {{10000,0},0,"PLAYER 3",false}};
            state.mapMarks = {{7,2,{-60,0,70}}, {8,2,{0,0,-10000}}};
            clear(); hud.draw(state,1280,720); checkState();
            const auto teamMap = pixels(1280,720);
            auto* miniElement = Rml::GetContext("game-hud")->GetDocument(0)->GetElementById("minimap");
            const auto miniOffset = miniElement->GetAbsoluteOffset(Rml::BoxArea::Content), miniSize = miniElement->GetBox().GetSize(Rml::BoxArea::Content);
            const auto markerColor = [&](glm::dvec2 world, std::array<int,3> expected) {
                const auto marker = viewer::minimapMarker(world,0,{0,0},{miniOffset.x,miniOffset.y},{miniSize.x,miniSize.y});
                bool found = false;
                for (int y=-2; y<=2; ++y) for (int x=-2; x<=2; ++x)
                    found |= isColor(colorAt(teamMap,1280,720,int(std::round(marker->position.x))+x,
                        int(std::round(marker->position.y))+y),expected);
                return found;
            };
            require(markerColor({70,-60},{245,246,242}) && markerColor({10000,0},{245,246,242}),
                "Minimap must draw remote player triangles and offscreen border dots");
            require(markerColor({-60,70},{231,205,101}) && markerColor({0,-10000},{231,205,101}),
                "Minimap must draw shared X marks in view and at its border");
            if (argc > 1) capture((std::string(argv[1])+"-minimap-team.ppm").c_str(),teamMap,1280,720);
            state.mapPlayers.clear(); state.mapMarks.clear();
        }
        require(glIsTexture(mapTexture), "HUD deleted the borrowed terrain texture");
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, mapTexture);
        GLint filter; glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &filter);
        require(filter == GL_LINEAR, "HUD changed the scene terrain's texture filtering");
        glBindTexture(GL_TEXTURE_2D, texture); glActiveTexture(GL_TEXTURE3);
        {
            auto inventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR,inventory);
            viewer::MapLayers layers;
            const auto rectangle = [](float x,float z) -> viewer::MapBoundary {
                return {{{x,z},{x+90,z}},{{x+90,z},{x+90,z+70}},{{x+90,z+70},{x,z+70}},{{x,z+70},{x,z}}};
            };
            layers.forest.push_back(rectangle(-180,-130));
            layers.vegetation.push_back(rectangle(30,-130));
            layers.water.push_back(rectangle(-180,30));
            layers.fences = {{{20,60},{76,60}},{{84,60},{160,60}}};
            layers.openings = {{80,60},{83,60}};
            hud.setMinimap(*mapSource,mapTexture,std::move(layers));
            viewer::HudState mapState;
            mapState.screen = viewer::HudScreen::Map;
            mapState.mapPlayers = {{{100,-75},0,"PLAYER 2",false},{{-100,75},90,"PLAYER 3",false}};
            const auto draw = [&] { clear(); hud.draw(mapState,1280,720); checkState(); };
            const auto move = [&](float x,float y) { hud.pointerMove(x/1280,y/720); };
            const auto click = [&](float x,float y) { move(x,y); hud.pointerButton(0,true); hud.pointerButton(0,false); draw(); };
            draw();
            const auto emptyMap = pixels(1280,720);
            mapState.mapRoute={{-135,95},{-75,80},{-45,51},{-12,9},{45,-76}};
            mapState.mapObjectives={{{45,0,-76},"Field HQ",15},{{-135,0,95},"Supply cache"},
                {{-75,0,80},"Kei truck"},{{45,0,70},"Last seen",6}};
            draw();
            require(pixels(1280,720)!=emptyMap,"Campaign route and objectives are missing from F4");
            if (argc>1) capture((std::string(argv[1])+"-campaign-map.ppm").c_str(),pixels(1280,720),1280,720);
            mapState.mapRoute.clear(); mapState.mapObjectives.clear();
            mapState.mapMarks = {{42,2,{0,0,0}}}; draw();
            if (argc > 1) capture((std::string(argv[1])+"-map-mark.ppm").c_str(),pixels(1280,720),1280,720);
            auto* mapContext = Rml::GetContext("game-hud");
            Rml::ElementDocument* mapPage = nullptr;
            for (int i=0; i<mapContext->GetNumDocuments(); ++i)
                if (auto* page = mapContext->GetDocument(i); page->GetElementById("satellite-overview")) mapPage = page;
            require(mapPage, "Map page missing for mark deletion");
            auto* mapElement = mapPage->GetElementById("satellite-overview");
            const auto mapOffset = mapElement->GetAbsoluteOffset(Rml::BoxArea::Content), mapSize = mapElement->GetBox().GetSize(Rml::BoxArea::Content);
            {
                // Eight pixels inside the east edge, the player's heading and
                // the car's nose must both remain readable against the border.
                const int right = int(mapOffset.x + mapSize.x), y = int(mapOffset.y + mapSize.y*.5f);
                const auto green = [&](const auto& frame, int x, int row) {
                    return isColor(colorAt(frame,1280,720,x,row),{89,196,156});
                };
                auto* label = mapPage->GetElementById("map-player-label");
                mapState.position.x = 193.75f;
                move(right-8,y); draw();
                const auto north = pixels(1280,720);
                require(label->GetInnerRML() == "YOU" && green(north,right-8,y-7) && green(north,right-8,y),
                        "North-facing player inside the map needs a filled triangle and an onscreen label");
                mapState.vehicleMapHeading = 180;
                draw();
                const auto west = pixels(1280,720);
                require(green(west,right-15,y) && !green(west,right-8,y-7),
                        "A westbound driver's triangle must point away from the east edge");
                mapState.position.x = 200;
                mapState.vehicleMapHeading = 0;
                draw();
                const auto east = pixels(1280,720);
                require(green(east,right-6,y) && green(east,right-13,y),
                        "An outward-facing driver at the boundary lost the tip or center of the triangle");
                mapState.position.x = 201;
                draw();
                require(label->GetInnerRML() == "YOU (OFFSCREEN)" && !green(pixels(1280,720),right-13,y),
                        "Only an offscreen player should have a hollow edge arrow");
                mapState.position.x = 0;
                mapState.vehicleMapHeading.reset();
                move(0,0);
            }
            const auto toggle = [&](const char* id) {
                auto* input = mapPage->GetElementById(id);
                const auto p = input->GetAbsoluteOffset(Rml::BoxArea::Border);
                click(p.x+6,p.y+6);
            };
            toggle("layer-satellite");
            const auto blank = pixels(1280,720);
            require(!isColor(colorAt(blank,1280,720,450,280),{220,30,20}),"Satellite checkbox ignored");
            toggle("layer-forest");
            toggle("layer-vegetation");
            toggle("layer-water");
            toggle("layer-fences");
            const auto overlays = pixels(1280,720);
            if (argc>1) capture((std::string(argv[1])+"-map-layers.ppm").c_str(),overlays,1280,720);
            for (const auto p : {glm::ivec2(450,280),glm::ivec2(720,280),glm::ivec2(450,480)})
                require(colorAt(overlays,1280,720,p.x,p.y)!=colorAt(blank,1280,720,p.x,p.y),"Missing area fill");
            require(isColor(colorAt(overlays,1280,720,int(mapOffset.x+mapSize.x*.7f),
                int(mapOffset.y+mapSize.y*.65f)),{255,241,189}),"Missing fence opening diamond");
            const float gateX = mapOffset.x+mapSize.x*.7f, gateY = mapOffset.y+mapSize.y*.65f;
            require(!isColor(colorAt(overlays,1280,720,int(gateX+4),int(gateY)),{255,241,189}),
                    "Crowded gate diamonds must merge at overview scale");
            move(gateX,gateY); hud.mouseWheel(32); draw();
            const auto closeUp = pixels(1280,720);
            for (float x : {gateX,gateX+3*32*mapSize.x/400})
                require(isColor(colorAt(closeUp,1280,720,int(x),int(gateY)),{255,241,189}),
                        "Zooming in must reveal both openings");
            hud.mouseWheel(-32); draw();
            for (auto id : {"layer-forest","layer-vegetation","layer-water","layer-fences","layer-satellite"}) toggle(id);
            click(mapOffset.x+mapSize.x*.5f, mapOffset.y+mapSize.y*.5f);
            require(!hud.takeMapMarkRemoval(), "Selecting a mark must not delete it");
            auto* deleteMark = mapPage->GetElementById("map-delete-mark");
            const auto deleteOffset = deleteMark->GetAbsoluteOffset(Rml::BoxArea::Border), deleteSize = deleteMark->GetBox().GetSize(Rml::BoxArea::Border);
            click(deleteOffset.x+deleteSize.x*.5f, deleteOffset.y+deleteSize.y*.5f);
            require(hud.takeMapMarkRemoval() == 42 && !hud.takeMapMarkRemoval(), "Delete selected mark must emit its stable identity once");
            mapState.mapMarks.clear(); click(1000,500);

            move(100,169); draw();
            require(colorAt(pixels(1280,720),1280,720,55,160)[0] > colorAt(emptyMap,1280,720,55,160)[0] + 20,
                    "Hovering a map tool must brighten its outline");
            click(100,169); // Measure; controls are outside the imagery.
            require(isColor(colorAt(pixels(1280,720),1280,720,55,160),{236,105,98}),
                    "The active map tool must carry a thin coral left edge");
            move(450,260); draw();
            require(isColor(colorAt(pixels(1280,720),1280,720,100,186),{236,105,98}),
                    "A focused map button must retain its coral bottom edge when the pointer leaves");
            click(450,260); click(750,260);
            move(750,520); draw();
            if (argc > 1) capture((std::string(argv[1])+"-map-preview.ppm").c_str(),pixels(1280,720),1280,720);
            click(750,520);
            require(isColor(colorAt(pixels(1280,720),1280,720,600,260),{231,205,101}) &&
                    isColor(colorAt(pixels(1280,720),1280,720,750,400),{231,205,101}),
                    "Multi-segment measurement did not draw both placed segments");
            hud.pointerButton(1,true); draw();
            require(!isColor(colorAt(pixels(1280,720),1280,720,750,400),{231,205,101}),
                    "Map right click did not undo the last segment");
            click(750,520); click(750,520); // Last-point click finishes.
            move(1000,500); draw();
            // Compare whole frames after the toolbar hover has eased out.
            const auto settle = [&] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); draw(); };
            settle();
            const auto finished = pixels(1280,720);
            if (argc > 1) capture((std::string(argv[1])+"-map-measure.ppm").c_str(),finished,1280,720);
            hud.pointerButton(1,true); draw();
            require(finished==pixels(1280,720),"Right click changed a finished measurement");
            mapState.screen = viewer::HudScreen::Gameplay; draw();
            mapState.screen = viewer::HudScreen::Map; draw();
            require(finished==pixels(1280,720),"Finished measurement did not survive reopening map");
            move(750,520); hud.pointerButton(0,true); move(800,560); hud.pointerButton(0,false); draw();
            require(finished!=pixels(1280,720),"Finished point could not be adjusted through HUD input");
            move(650,350); hud.mouseWheel(4); draw();
            const auto zoomed = pixels(1280,720);
            if (argc > 1) capture((std::string(argv[1])+"-map-zoom.ppm").c_str(),zoomed,1280,720);
            move(600,350); hud.pointerButton(0,true); move(650,350); hud.pointerButton(0,false); draw();
            require(zoomed!=pixels(1280,720),"Map drag did not pan the zoomed image");
            click(100,253); // Clear (third toolbar button).
            move(640,400); hud.mouseWheel(-32); draw();
            click(1000,500); // Release toolbar focus before comparing with the idle map.
            settle();
            require(emptyMap==pixels(1280,720),"Clear/zoom-out did not restore the initial map");
            click(100,169); click(450,260); click(750,260);
            mapState.screen = viewer::HudScreen::Gameplay; draw();
            mapState.screen = viewer::HudScreen::Map; draw();
            move(1000,500); draw();
            settle();
            require(emptyMap==pixels(1280,720),"Unfinished map measurement survived closing the screen");
            // A different presentation aspect ratio must use the same fitted
            // scene transform for map clicks as for the inventory.
            const auto fit = viewer::presentationViewport(640,360,1920,1200);
            const auto fittedMove = [&](float x,float y) {
                hud.pointerMove((fit.x+x*fit.width/1280)/1920,(fit.y+y*fit.height/720)/1200);
            };
            const auto fittedDraw = [&] { clear(); hud.draw(mapState,640,360,1920,1200); checkState(); };
            const auto fittedClick = [&](float x,float y) { fittedMove(x,y); hud.pointerButton(0,true); hud.pointerButton(0,false); fittedDraw(); };
            fittedDraw(); fittedClick(100,169); fittedClick(450,260); fittedClick(750,260);
            require(isColor(colorAt(pixels(640,360),640,360,300,130),{231,205,101}),
                    "Letterboxed/scaled map input placed measurement in the wrong location");
            hud.cancelPointerInteraction(); fittedDraw();
            require(!isColor(colorAt(pixels(640,360),640,360,300,130),{231,205,101}),
                    "Focus cancellation left unfinished map geometry");

            // Máriabesnyő fits in a narrow strip at overview zoom. The truck
            // starts at the cache and HQ is just inside the western boundary.
            auto ridge=*mapSource;
            ridge.uvFromWorld={{.001,0,0},{0,.00025,0},{.5,.5,1}};
            hud.setMinimap(ridge,mapTexture);
            mapState.mapPlayers.clear();
            mapState.position={-487,0,-471};
            mapState.mapRoute={{-455,-471.5},{-357,-398},{-210,-306},{-59,-272},{-150,35},{-467,73},{-478,278}};
            mapState.mapObjectives={{{-478,0,278},"Field HQ",15},{{-455,0,-471.5},"Supply cache"},
                {{-455,0,-471.5},"Kei truck"},{{-359.75,0,-394},"Trail fork"},
                {{-209.25,0,-312},"Bend"},{{-97.25,0,-360},"Fenced yard"}};
            draw(); draw();
            Rml::ElementList mapLabels;
            mapElement->GetElementsByClassName(mapLabels,"map-distance-label");
            std::set<std::string> visible;
            for (const auto* label:mapLabels)
                if (label->IsVisible(true)) visible.insert(label->GetInnerRML());
            for (const auto& stop:mapState.mapObjectives)
                require(visible.count(stop.label),"A supply run marker lost its label at overview zoom");
            if (argc>1) capture((std::string(argv[1])+"-ridge.ppm").c_str(),pixels(1280,720),1280,720);
        }
        {
            StorageFixture fixture;
            // Straight-alpha PNG: half-opaque white, then transparent white.
            // This catches bright fringes if file images skip premultiplication.
            constexpr unsigned char png[]{137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,1,
                8,6,0,0,0,244,34,127,138,0,0,0,17,73,68,65,84,120,156,99,248,255,255,127,195,255,255,255,25,
                0,32,107,6,123,190,157,75,192,0,0,0,0,73,69,78,68,174,66,96,130};
            std::ofstream image(fixture.directory / "ui/alpha.png", std::ios::binary);
            image.write(reinterpret_cast<const char*>(png), sizeof(png)); image.close();
            std::ofstream css(fixture.directory / "ui/hud-icons.rcss", std::ios::app);
            css << "\n#health-icon { decorator: image(alpha.png contain); }\n"; css.close();
            auto inventory = viewer::loadPlayerInventory(fixture.directory);
            viewer::Hud hud(fixture.directory / "ui", inventory);
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto imagePixels = pixels(1280, 720);
            require(isColor(colorAt(imagePixels, 1280, 720, 38, 596), {45,98,78}),
                "File image must preserve partial alpha and HUD tint with premultiplied blending");
            require(isColor(colorAt(imagePixels, 1280, 720, 51, 596), {0,0,0}),
                "Transparent file texels must leave the scene unchanged");
        }
        // All loadout pages share clickable tabs and fitted presentation coordinates.
        {
            auto inventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            viewer::HudState page; page.screen = viewer::HudScreen::Inventory;
            int width = 1280, height = 720, displayWidth = 1280, displayHeight = 720;
            const auto draw = [&] { clear(); hud.draw(page, width, height, displayWidth, displayHeight); checkState(); };
            const auto move = [&](float x, float y) {
                const auto fit = viewer::presentationViewport(width, height, displayWidth, displayHeight);
                hud.pointerMove((fit.x + x * fit.width / 1280) / displayWidth,
                                (fit.y + y * fit.height / 720) / displayHeight);
            };
            const auto click = [&](float x, float y) {
                move(x, y); hud.pointerButton(0, true); hud.pointerButton(0, false); draw();
            };
            const auto apply = [&](viewer::HudScreen expected) {
                require(hud.takeScreenRequest() == expected, "Clicked tab did not request the expected page");
                require(!hud.takeScreenRequest(), "Tab requests must be consumed exactly once");
                page.screen = expected; draw();
            };
            draw();
            const auto idle = pixels(width, height);
            move(300, 53); draw();
            std::this_thread::sleep_for(std::chrono::milliseconds(150)); draw();
            require(pixels(width, height) != idle, "Hovering an inactive page tab must brighten it");
            click(245, 51); apply(viewer::HudScreen::Skills); // Click the nested F2 label.
            click(475, 53); apply(viewer::HudScreen::Health);
            click(680, 53); apply(viewer::HudScreen::Map);
            click(1190, 53); apply(viewer::HudScreen::Settings);
            click(80, 53); apply(viewer::HudScreen::Inventory);
            click(80, 53);
            require(!hud.takeScreenRequest(), "Clicking the active tab must keep its page open");
            move(300, 53); hud.pointerButton(0, true); move(475, 53); hud.pointerButton(0, false); draw();
            require(!hud.takeScreenRequest(), "Releasing on a different tab must not navigate");
            move(300, 53); hud.pointerButton(0, true); hud.cancelPointerInteraction(); hud.pointerButton(0, false); draw();
            require(!hud.takeScreenRequest(), "Focus cancellation must cancel a pressed tab");
            const auto pistol = bodyCell(holster);
            move(pistol.x, pistol.y); hud.pointerButton(0, true); move(610, 173); hud.pointerButton(0, false); hud.pointerButton(0, true); hud.pointerButton(0, false); draw();
            require(inventory.held() && inventory.held()->item == loadoutId("pistol"), "Navigation fixture must have a pending inventory placement");
            (void)hud.takeInventoryActions();
            click(300, 53); apply(viewer::HudScreen::Skills);
            require(inventory.held() && hud.takeInventoryActions().empty(),
                    "Changing pages must preserve a confirmed placement without sending Cancel");
            page.screen = viewer::HudScreen::Gameplay;
            page.seconds += 30; draw();
            require(!hud.inventoryDragging() && inventory.locationOf(loadoutId("pistol"))->placement->storage == "backpack/tactical_backpack/top_quick_access",
                    "Placement must finish during gameplay without reopening Inventory");
            page.screen = viewer::HudScreen::Skills;
            width = 640; height = 360; displayWidth = 1920; displayHeight = 1200; draw();
            click(475, 53); apply(viewer::HudScreen::Health);
            click(245, 51); apply(viewer::HudScreen::Skills);
            require(hud.takeInventoryActions().empty(), "Idle tab navigation must not produce inventory operations");
        }
        // Every filled vest cell must remain clickable between the occupied slings.
        {
            auto inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            viewer::HudState page;
            page.screen = viewer::HudScreen::Inventory;
            const auto draw = [&] { clear(); hud.draw(page, 1280, 720); checkState(); };
            const auto click = [&](Rml::Vector2f center) {
                hud.pointerMove(center.x / 1280, center.y / 720);
                hud.pointerButton(0, true); hud.pointerButton(0, false); draw();
            };
            draw();
            if (argc > 1) capture((std::string(argv[1]) + "-tactical-vest.ppm").c_str(), pixels(1280, 720), 1280, 720);
            const auto& vest = inventory.storage().equipment.at(1);
            for (std::size_t index = 0; index < vest.slots.size(); ++index) {
                const auto reference = viewer::bodyStorageReference(vest.id, vest.slots[index].id);
                for (int row = 0; row < 2; ++row) {
                    const auto center = bodyCell(reference, 0, row);
                    const auto& rectangles = inventory.layout().at(reference).items;
                    const auto found = std::find_if(rectangles.begin(), rectangles.end(),
                        [&](const auto& rectangle) { return rectangle.y == row; });
                    require(found != rectangles.end(), "Both vest cells must start occupied");
                    const auto item = found->item;
                    click(center);
                    require(bodyCell(reference, 0, row) == center, "A body pocket moved during pickup");
                    require(inventory.held() && inventory.held()->item == item,
                        "Each vest cell must pick up its own item without overlapping another compartment");
                    hud.pointerButton(1, true); draw();
                    require(!inventory.held(), "Vest pickup cancellation must restore its item");
                }
            }
            // Exchange a stack with each individual belt grenade and back.
            const auto stack = loadoutId("pistol_rounds_1");
            const auto transfer = [&](const std::string& destination) {
                const auto source = inventory.placements().at(stack);
                const auto displaced = inventory.layout().at(destination).items.front().item;
                click(bodyCell(source.storage, source.x, source.y));
                click(bodyCell(destination));
                page.seconds += 2;
                draw();
                require(inventory.held() && inventory.held()->item == displaced &&
                        inventory.placements().at(stack).storage == destination,
                        "Belt transfer must reach the clicked compartment");
                click(bodyCell(source.storage, source.x, source.y));
                page.seconds += 2;
                draw();
                require(!inventory.held() && inventory.placements().at(displaced).storage == source.storage,
                        "Belt swap must move the exact displaced grenade into the old cell");
            };
            const auto& belt = inventory.storage().equipment.at(4);
            for (const auto& slot : belt.slots)
                transfer(viewer::bodyStorageReference(belt.id, slot.id));
            transfer("body/tactical_vest/upper_left");
        }
        // A reload can consume the target of an already confirmed swap.
        {
            auto inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            viewer::HudState page;
            page.screen = viewer::HudScreen::Inventory;
            const auto draw = [&] { clear(); hud.draw(page, 1280, 720); checkState(); };
            const auto click = [&](Rml::Vector2f point) {
                hud.pointerMove(point.x / 1280, point.y / 720);
                hud.pointerButton(0, true); hud.pointerButton(0, false); draw();
            };
            draw();
            auto* doc = bodyGrid(holster)->GetOwnerDocument();
            const auto corner = [&](viewer::ItemId id) {
                auto* item = doc->GetElementById("quantity-" + std::to_string(id))->GetParentNode();
                return item->GetAbsoluteOffset(Rml::BoxArea::Content) + Rml::Vector2f(5, 5);
            };
            const auto spare = loadoutId("molotovs_1"), source = loadoutId("molotovs_2");
            const auto front = corner(spare), top = corner(source);
            // Rotate around the top-left grabbed cell to keep that cell under the pointer.
            click(front); hud.mouseWheel(-1); click(top);
            const auto swap = hud.takeInventoryActions();
            require(swap.size() == 3 && swap[1].kind == viewer::InventoryDragActionKind::Rotate && swap[1].item == spare &&
                    swap[2].kind == viewer::InventoryDragActionKind::Drop && swap[2].item == spare &&
                    swap[2].expectedDrop.result == viewer::InventoryDrop::Swap && swap[2].expectedDrop.displaced == source,
                    "The drag must identify both items before the timed swap completes");
            require(inventory.held() && inventory.held()->item == spare && inventory.consumeGrenade(source),
                    "Could not consume the swap target");
            hud.pointerMove(.75f, .6f); page.seconds += .2; draw();
            Rml::ElementList frames;
            doc->GetElementsByClassName(frames, "placeholder");
            require(frames.size() == 1 && frames.front()->IsClassSet("storage-item") &&
                    frames.front()->GetInnerRML().empty(), "A consumed reserve must show an empty grid frame");
            page.seconds += 5; draw();
            frames.clear(); doc->GetElementsByClassName(frames, "placeholder");
            require(inventory.held() && inventory.held()->item == source && frames.size() == 1 &&
                    frames.front()->IsClassSet("inventory-ghost") && frames.front()->GetInnerRML().empty() &&
                    doc->GetElementById("inventory-help")->IsVisible() &&
                    doc->GetElementById("inventory-type")->GetInnerRML() == "Consumed" &&
                    doc->GetElementById("inventory-quantity")->GetInnerRML() == "0" &&
                    doc->GetElementById("inventory-item-preview")->GetInnerRML().empty(),
                    "The displaced frame must follow the pointer without a bottle or fuel");
            if (argc > 1) capture((std::string(argv[1]) + "-consumed.ppm").c_str(), pixels(1280, 720), 1280, 720);
            hud.mouseWheel(1); click(front);
            page.screen = viewer::HudScreen::Gameplay; draw();
            require(inventory.held() && inventory.placeholders().count(source),
                    "A confirmed placement must retain its empty frame while hidden");
            page.seconds += 5; draw();
            require(!inventory.held() && inventory.placeholders().empty() && !inventory.placements().count(source) &&
                    inventory.placements().at(spare).storage == "backpack/tactical_backpack/top_quick_access",
                    "Hidden completion must retire the frame and commit the real item");
        }
        // A new ankle pocket uses an ordinary storage reference.
        // The wheel must remain available for rotation during a long transfer.
        {
            const auto root = std::filesystem::path(VIEWER_HUD_DIR).parent_path();
            auto storage = viewer::loadStorageLoadout(root / "storage");
            storage.equipment.push_back({"boot", "Boot", {
                {"side", "ANKLE POCKET", 0, 0, {2, 1, .45}, viewer::StorageBodyAnchor{-.2, .92}}}});
            viewer::PlayerInventory inventory(std::move(storage), viewer::loadInventoryContents(root));
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            viewer::HudState page;
            page.screen = viewer::HudScreen::Inventory;
            const auto draw = [&](double elapsed = 0) {
                page.seconds += elapsed;
                clear(); hud.draw(page, 1280, 720); checkState();
            };
            const auto click = [&](Rml::Vector2f center) {
                hud.pointerMove(center.x / 1280, center.y / 720);
                hud.pointerButton(0, true); hud.pointerButton(0, false); draw();
            };
            draw();
            constexpr auto boot = "body/boot/side";
            auto* doc = bodyGrid(boot)->GetOwnerDocument();
            auto* scroll = doc->GetElementById("body-storage-slots");
            require(bodyCell(boot).y > 550 && scroll->GetScrollHeight() > scroll->GetClientHeight(),
                    "Lower-body equipment should extend the scrollable figure");
            click(bodyCell(holster));
            require(inventory.held() && inventory.held()->item == loadoutId("pistol"), "Missing pistol in expanded loadout");
            hud.pointerMove(200.f / 1280, 532.f / 720);
            for (int i = 0; i < 12; ++i) draw(.1);
            const auto target = bodyCell(boot);
            require(scroll->GetScrollTop() > 0 && target.y < 500 && target.y > 160,
                    "Holding an item near the bottom must bring the ankle pocket into reach");
            hud.pointerMove(target.x / 1280, target.y / 720); draw();
            const auto caption = doc->GetElementById("body-storage-caption")->GetInnerRML();
            require(caption.find("ANKLE POCKET") != std::string::npos && caption.find("0.45s") != std::string::npos,
                    "Empty drop destinations must show their name and access time");
            click(target);
            hud.mouseWheel(1); draw(.1);
            require(inventory.held() && bodyCell(boot) == target, "A pending destination moved during scrolling");
            draw(2);
            require(!inventory.held() && inventory.placements().at(loadoutId("pistol")).storage == boot && bodyCell(boot) == target,
                    "Completing the drop must preserve the scrolled position");
            if (argc > 1) capture((std::string(argv[1]) + "-ankle-pocket.ppm").c_str(), pixels(1280, 720), 1280, 720);
            hud.mouseWheel(12); draw();
            // RmlUi animates wheel scrolling using wall time.
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (scroll->GetScrollTop() > 0 && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                draw();
            }
            require(scroll->GetScrollTop() == 0, "Idle wheel scrolling must reach the top of body storage");
        }
        // Multiplayer returns to its shared menu window and starts another session.
        {
            auto hudInventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, hudInventory);
            state.loaded = 7;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "HUD failed to recreate after a session ended");
            state.screen = viewer::HudScreen::Inventory;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto inventory = pixels(1280, 720);
            // Sample item edges away from text and empty grid lines: labels
            // now share the same white as occupied item outlines.
            const auto edge = bodyGrid(holster)->GetAbsoluteOffset(Rml::BoxArea::Content);
            const int right = int(edge.x + bodyGrid(holster)->GetBox().GetSize().x) - 1;
            for (const auto& point : {std::array<int, 2>{int(edge.x), int(edge.y + 10)}, {right, int(edge.y + 10)},
                                      {561, 220}, {728, 220}, {561, 270}})
                require(isColor(colorAt(inventory, 1280, 720, point[0], point[1]), {245,246,242}),
                        "Inventory did not render occupied item rectangles in body storage and backpack");
            if (argc > 1) capture((std::string(argv[1]) + "-inventory.ppm").c_str(), inventory, 1280, 720);
            state.screen = viewer::HudScreen::Skills;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto skills = pixels(1280, 720);
            for (const auto& point : {std::array{1245,200}, std::array{100,549}, std::array{900,549}})
                require(colorAt(inventory,1280,720,point[0],point[1]) == colorAt(skills,1280,720,point[0],point[1]),
                        "Inventory and Skills panels must share their outer right and bottom edges");
            if (argc > 1) capture((std::string(argv[1]) + "-skills.ppm").c_str(), skills, 1280, 720);
            std::size_t pageChanges = 0;
            for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) {
                const auto i = static_cast<std::size_t>(y * 1280 + x) * 3;
                const bool same = inventory[i] == skills[i] && inventory[i+1] == skills[i+1] && inventory[i+2] == skills[i+2];
                if (y < 160) require(same, "Inventory and skills show different shared hotbars");
                if (!same) ++pageChanges;
            }
            require(pageChanges > 5000, "Inventory and skills did not render different page content");
            clear(); hud.draw(state, 640, 360); checkState();
            const auto smallSkills = pixels(640, 360);
            if (argc > 1) capture((std::string(argv[1]) + "-skills-small.ppm").c_str(), smallSkills, 640, 360);
            const auto marginColor = [&] {
                const auto i = static_cast<std::size_t>((360 - 1 - 355) * 640) * 3;
                return std::array<unsigned char, 3>{smallSkills[i], smallSkills[i+1], smallSkills[i+2]};
            }();
            for (int y = 0; y < 10; ++y) for (int x = 17; x < 623; ++x) {
                const auto i = static_cast<std::size_t>(y * 640 + x) * 3;
                require(smallSkills[i] == marginColor[0] && smallSkills[i+1] == marginColor[1] && smallSkills[i+2] == marginColor[2],
                        "Scaled hotbar wrapped or overflowed into the bottom margin");
            }
            state.screen = viewer::HudScreen::Inventory;
            clear(); hud.draw(state, 640, 360); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-inventory-small.ppm").c_str(), pixels(640, 360), 640, 360);
            state.screen = viewer::HudScreen::Gameplay;
            state.voiceChat = true; state.voice.available = true;
            state.voice.transmitting = true; state.voiceSpeakers = {"Alice", "Bob"};
            state.mouseCaptured = false;
            clear(); hud.draw(state, 1280, 720); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-voice-speaking.ppm").c_str(), pixels(1280, 720), 1280, 720);
            hud.pointerMove(1173.f / 1280, 187.f / 720);
            hud.pointerButton(0, true); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(hud.takeVoiceActions() == std::vector<viewer::VoiceAction>{viewer::VoiceAction::ToggleMute},
                "Microphone icon must request a single mute toggle");
            hud.pointerMove(1230.f / 1280, 187.f / 720);
            hud.pointerButton(0, true); hud.cancelPointerInteraction(); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(hud.takeVoiceActions().empty(), "Cancelled voice clicks must not deafen the player");
            hud.pointerButton(0, true); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(hud.takeVoiceActions() == std::vector<viewer::VoiceAction>{viewer::VoiceAction::ToggleDeafen},
                "Headphone icon must toggle deafen independently");
            state.voice.muted = state.voice.deafened = true; state.voice.transmitting = false;
            state.voiceSpeakers.clear();
            clear(); hud.draw(state, 1280, 720); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-voice-deafened.ppm").c_str(), pixels(1280, 720), 1280, 720);
            state.voiceChat = false;
            state.mouseCaptured = true;
            state.screen = viewer::HudScreen::Settings;
            clear(); hud.draw(state, 1280, 720); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-graphics.ppm").c_str(), pixels(1280, 720), 1280, 720);
            require(!hud.takeSettingsRequest(), "Opening Settings must not change any settings");
            const auto settingsClick = [&](float x, float y) {
                hud.pointerMove(x / 1280, y / 720);
                hud.pointerButton(0, true); hud.pointerButton(0, false);
                clear(); hud.draw(state, 1280, 720); checkState();
                const auto request = hud.takeSettingsRequest();
                if (!request) throw std::runtime_error("Settings control failed to publish a setting change at " + std::to_string(x) + "," + std::to_string(y));
                require(!hud.takeSettingsRequest(), "Settings changes must be consumed once");
                return *request;
            };
            const auto graphicsClick = [&](float x, float y) { return settingsClick(x, y).graphics; };
            using AO = viewer::AmbientOcclusionQuality;
            using viewer::WindowMode;
            auto graphics = graphicsClick(680, 187);
            require(graphics.windowMode == WindowMode::Fullscreen, "Fullscreen button must select fullscreen");
            graphics = graphicsClick(575, 187);
            require(graphics.windowMode == WindowMode::Maximized, "Maximized button must restore the title bar");
            graphics = graphicsClick(480, 187);
            require(graphics.windowMode == WindowMode::Windowed, "Windowed button must restore windowed selection");
            require(graphics.gpuQueueLimit == 0 && graphics.predictiveScenery, "Incorrect initial queue or prediction");
            graphics = graphicsClick(1082, 187);
            require(graphics.gpuQueueLimit == 3 && graphics.windowMode == WindowMode::Windowed, "Queue limit must preserve the display mode");
            graphics = graphicsClick(932, 187);
            require(graphics.gpuQueueLimit == 0, "Driver button must remove the queue limit");
            hud.pointerMove(640.f / 1280, 187.f / 720); hud.pointerButton(0, true);
            clear(); hud.draw(state, 1280, 720);
            hud.cancelPointerInteraction(); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720);
            require(!hud.takeSettingsRequest(), "Cancelling a pressed control must not change graphics settings");
            graphics = graphicsClick(420, 248);
            require(graphics.resolution == 0, "Resolution slider must select 960x540");
            graphics = graphicsClick(420, 312);
            require(viewer::distantSceneryDistances.at(graphics.distantScenery) == 250,
                    "Distant scenery slider must select 250 m");
            graphics = graphicsClick(162, 328);
            require(graphics.sceneryAtlas && graphics.distantScenery == 0, "Atlas must preserve the distance");
            graphics = graphicsClick(162, 328);
            require(!graphics.sceneryAtlas, "Return to single-image caching");
            graphics = graphicsClick(162, 355);
            require(!graphics.predictiveScenery && graphics.distantScenery == 0 && !graphics.sceneryAtlas,
                    "Turning prediction off must preserve the single image and distance");
            graphics = graphicsClick(420, 405);
            require(graphics.shadowCasters == viewer::ShadowCasters::None, "Shadow slider must disable shadows at its left end");
            require(graphics.sunShadowResolution == 3072, "Sun shadows must start at 3072");
            graphics = graphicsClick(187, 436);
            require(graphics.sunShadowResolution == 1024, "First sun shadow button must select 1024");
            graphics = graphicsClick(261, 436);
            require(graphics.sunShadowResolution == 2048, "Middle sun shadow button must select 2048");
            if (argc > 1) capture((std::string(argv[1]) + "-graphics-sun.ppm").c_str(), pixels(1280, 720), 1280, 720);
            graphics = graphicsClick(335, 436);
            require(graphics.sunShadowResolution == 3072 && graphics.shadowCasters == viewer::ShadowCasters::None &&
                    graphics.ambientOcclusion == AO::BakedOnly, "Choosing 3072 must preserve disabled casters and ambient occlusion");
            require(graphics.cosmeticDetail == viewer::CosmeticDetail::Cached, "Cosmetic detail must start on Cached");
            graphics = graphicsClick(420, 494);
            require(graphics.cosmeticDetail == viewer::CosmeticDetail::Off && !graphics.sceneryAtlas &&
                    graphics.distantScenery == 0, "Off must preserve the distant scenery settings");
            graphics = graphicsClick(650, 494);
            require(graphics.cosmeticDetail == viewer::CosmeticDetail::Low, "Second stop must select Low");
            graphics = graphicsClick(1115, 494);
            require(graphics.cosmeticDetail == viewer::CosmeticDetail::Full && !graphics.skipHighestDetail &&
                    graphics.vehicleLighting && graphics.ambientOcclusion == AO::BakedOnly, "Full must preserve mesh detail and lighting");
            graphics = graphicsClick(880, 494);
            require(graphics.cosmeticDetail == viewer::CosmeticDetail::Cached, "Third stop must restore Cached");
            graphics = graphicsClick(422, 668);
            require(graphics.skipHighestDetail, "LOD checkbox must enable the highest-detail restriction");
            graphics = graphicsClick(422, 668);
            require(!graphics.skipHighestDetail, "LOD checkbox must allow highest detail again");
            graphics = graphicsClick(650, 558);
            require(graphics.ambientOcclusion == AO::BakedCars && !graphics.skipHighestDetail, "Second AO stop must select Cars");
            graphics = graphicsClick(1115, 558);
            require(graphics.ambientOcclusion == AO::Full, "Last AO stop must select Full");
            graphics = graphicsClick(880, 558);
            require(graphics.ambientOcclusion == AO::Balanced && graphics.cosmeticDetail == viewer::CosmeticDetail::Cached &&
                    graphics.shadowCasters == viewer::ShadowCasters::None, "Balanced must preserve cosmetic detail and shadow casters");
            if (argc > 1) capture((std::string(argv[1]) + "-graphics-ao.ppm").c_str(), pixels(1280, 720), 1280, 720);
            require(graphics.vehicleLighting && graphics.remoteHeadlightRange == 60,
                    "Vehicle lighting and full headlight range must start enabled");
            graphics = graphicsClick(420, 622);
            require(graphics.remoteHeadlightRange == 0 && graphics.vehicleLighting,
                    "Switching off other headlights must preserve local vehicle lighting");
            graphics = graphicsClick(595, 622);
            require(graphics.remoteHeadlightRange == 2, "Second headlight stop must select 2 m");
            graphics = graphicsClick(770, 622);
            require(graphics.remoteHeadlightRange == 10, "Middle headlight stop must select 10 m");
            graphics = graphicsClick(944, 622);
            require(graphics.remoteHeadlightRange == 30, "Fourth headlight stop must select 30 m");
            graphics = graphicsClick(677, 668);
            require(!graphics.vehicleLighting && graphics.remoteHeadlightRange == 30 && graphics.ambientOcclusion == AO::Balanced,
                    "Vehicle lighting must toggle independently");
            graphics = graphicsClick(677, 668);
            require(graphics.vehicleLighting && graphics.remoteHeadlightRange == 30, "Vehicle lighting must retain the headlight limit");
            graphics = graphicsClick(1115, 622);
            require(graphics.remoteHeadlightRange == 60, "Last headlight stop must restore the full range");
            graphics = graphicsClick(420, 558);
            require(graphics.ambientOcclusion == AO::BakedOnly, "Ambient occlusion must switch off again");
            viewer::GraphicsSettings nondefault;
            nondefault.windowMode = WindowMode::Windowed; nondefault.openGLVersion = viewer::OpenGLVersion::GL33;
            nondefault.resolution = 2; nondefault.distantScenery = 1;
            nondefault.shadowCasters = viewer::ShadowCasters::Npcs; nondefault.skipHighestDetail = true;
            nondefault.sunShadowResolution = 1024;
            nondefault.ambientOcclusion = AO::BakedCars; nondefault.sceneryAtlas = true;
            nondefault.vehicleLighting = false;
            nondefault.remoteHeadlightRange = 2;
            nondefault.predictiveScenery = false; nondefault.gpuQueueLimit = 2;
            nondefault.cosmeticDetail = viewer::CosmeticDetail::Off;
            hud.setSettings({nondefault, {.35f, {}}});
            const auto graphicsReset = settingsClick(1130, 655);
            graphics = graphicsReset.graphics;
            require(graphicsReset.audio.volume == .35f, "Reset Graphics must preserve the audio volume");
            require(graphics.openGLVersion == nondefault.openGLVersion, "Reset Graphics must preserve the startup OpenGL preference");
            require(graphics.windowMode == WindowMode::Maximized &&
                    graphics.resolution == 1 && graphics.distantScenery == viewer::distantSceneryShortcutIndex && !graphics.sceneryAtlas &&
                    graphics.shadowCasters == viewer::ShadowCasters::Objects && graphics.sunShadowResolution == 3072 &&
                    !graphics.skipHighestDetail &&
                    graphics.ambientOcclusion == AO::BakedOnly && graphics.vehicleLighting && graphics.remoteHeadlightRange == 60 &&
                    graphics.cosmeticDetail == viewer::CosmeticDetail::Cached &&
                    graphics.predictiveScenery && graphics.gpuQueueLimit == 0,
                    "Reset to defaults must restore every graphics control and publish one complete change");
            hud.pointerMove(95.f / 1280, 225.f / 720);
            hud.pointerButton(0, true); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(!hud.takeSettingsRequest(), "Switching to Audio must not edit any preferences");
            auto audioSettings = settingsClick(420, 200);
            require(audioSettings.audio.volume == 0 && audioSettings.graphics.resolution == 1,
                    "Audio slider must mute the game without changing graphics");
            audioSettings = settingsClick(1120, 200);
            require(audioSettings.audio.volume == 1, "Audio slider must reach full volume");
            audioSettings = settingsClick(650, 276);
            require(audioSettings.audio.voice.mode == viewer::VoiceMode::Activation, "Audio menu must enable voice activation");
            audioSettings = settingsClick(1120, 404);
            require(audioSettings.audio.voice.microphoneGain == 4, "Microphone sensitivity must reach its maximum");
            audioSettings = settingsClick(420, 464);
            require(audioSettings.audio.voice.thresholdDb == -60, "Activation slider must allow quieter speech");
            audioSettings = settingsClick(1120, 524);
            require(audioSettings.audio.voice.releaseMs == 1000, "Pause allowance must be editable in Audio");
            state.voice.levelDb = -24;
            state.voice.microphone = "Microphone test (not transmitted)";
            hud.pointerMove(500.f / 1280, 568.f / 720);
            hud.pointerButton(0, true); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(hud.testingMicrophone() && !hud.takeSettingsRequest(), "Microphone test must not change saved preferences");
            if (argc > 1) capture((std::string(argv[1]) + "-settings-audio.ppm").c_str(), pixels(1280, 720), 1280, 720);
            clear(); hud.draw(state, 640, 360); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-settings-audio-small.ppm").c_str(), pixels(640, 360), 640, 360);
            clear(); hud.draw(state, 1280, 720); checkState();
            audioSettings.graphics.resolution = 2;
            hud.setSettings(audioSettings);
            audioSettings = settingsClick(1130, 655);
            require(audioSettings.audio.volume == .6f && audioSettings.graphics.resolution == 2,
                    "Reset Audio must restore its default without changing graphics");
            require(audioSettings.audio.voice == viewer::VoiceSettings{}, "Reset Audio must also restore voice defaults");
            hud.pointerMove(95.f / 1280, 185.f / 720);
            hud.pointerButton(0, true); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(!hud.takeSettingsRequest(), "Returning to Graphics must not edit any preferences");
            clear(); hud.draw(state, 640, 360); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-graphics-small.ppm").c_str(), pixels(640, 360), 640, 360);
            state.screen = viewer::HudScreen::Health;
            state.health = .725f; state.stamina = .6f; state.strain = 1.5f; state.weariness = .25f;
            state.medical.emplace();
            state.medical->attributes().setPainTolerance(.4f);
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto health = pixels(1280, 720);
            if (argc > 1) capture((std::string(argv[1]) + "-health.ppm").c_str(), health, 1280, 720);
            auto* context = Rml::GetContext("game-hud");
            context->SetDefaultScrollBehavior(Rml::ScrollBehavior::Instant, 1);
            Rml::ElementDocument* healthPage = nullptr;
            for (int i = 0; i < context->GetNumDocuments(); ++i)
                if (auto* page = context->GetDocument(i); page->GetElementById("health-body")) healthPage = page;
            require(healthPage, "Health document must be loaded");
            const auto healthElement = [&](const char* id) { return healthPage->GetElementById(id); };
            Rml::ElementList parts;
            healthPage->GetElementsByClassName(parts, "health-part");
            require(parts.size() == static_cast<std::size_t>(viewer::InjuryBodyPart::None),
                    "Health diagram must include every medical body location");
            for (int i = 0; i < static_cast<int>(viewer::InjuryBodyPart::None); ++i)
                require(healthPage->GetElementById("health-part-" + std::to_string(i)), "Missing body location");
            for (auto* part : parts) {
                const auto pos = part->GetAbsoluteOffset(Rml::BoxArea::Content);
                const auto size = part->GetBox().GetSize(Rml::BoxArea::Content);
                // Some region centers (e.g. the triangular hips) are transparent.
                int tint = 0;
                for (int y = int(pos.y); y < int(pos.y + size.y); ++y)
                    for (int x = int(pos.x); x < int(pos.x + size.x); ++x) {
                        const auto pixel = colorAt(health, 1280, 720, x, y);
                        tint += pixel[1] > pixel[0] + 20;
                    }
                require(tint > size.x * size.y * .2f, "Every healthy body region must render a tinted silhouette");
            }
            hud.pointerMove(560.f / 1280, 474.f / 720);
            clear(); hud.draw(state, 1280, 720);
            require(healthElement("health-region")->GetInnerRML() == "Right knee",
                    "Hover must identify the player's anatomical right on the left of the silhouette");
            hud.pointerMove(0, 0);
            clear(); hud.draw(state, 1280, 720);
            require(healthElement("health-region")->GetInnerRML() == "Front view", "Moving off the body must clear the label");
            const auto stats = healthElement("health-stats")->GetInnerRML();
            for (const char* text : {"73%", "60%", "150%", "25%", "40%"})
                require(stats.find(text) != std::string::npos, "Health screen must show all five live stats");
            require(healthElement("health-medical-count")->GetInnerRML() == "0 ITEMS",
                    "Untagged inventory must not appear as medical supplies");
            const auto partColor = [&](viewer::InjuryBodyPart part) {
                return healthPage->GetElementById("health-part-" + std::to_string(static_cast<int>(part)))->
                    GetProperty<Rml::Colourb>("image-color");
            };
            require(partColor(viewer::InjuryBodyPart::Head) == Rml::Colourb(89,196,156),
                    "Uninjured body regions must have green masks");
            state.medical->addInjury({viewer::InjuryBodyPart::Head, viewer::InjuryType::Cut, .01f, .5f, .2f, {true, false, false}});
            state.medical->addInjury({viewer::InjuryBodyPart::LeftKnee, viewer::InjuryType::Fracture, .01f, 1, .8f, {false, true, false}});
            state.medical->addInjury({viewer::InjuryBodyPart::LeftKnee, viewer::InjuryType::Abrasion, .01f, .1f, 0, {false, false, true}});
            clear(); hud.draw(state, 1280, 720); checkState();
            require(partColor(viewer::InjuryBodyPart::Head) == Rml::Colourb(231,205,101) &&
                    partColor(viewer::InjuryBodyPart::LeftKnee) == Rml::Colourb(236,105,98) &&
                    partColor(viewer::InjuryBodyPart::RightKnee) == Rml::Colourb(89,196,156),
                    "Moderate and severe injuries must tint only their own body parts yellow and red");
            const auto notes = healthElement("health-body")->GetInnerRML();
            for (const char* text : {"Cut", "Fracture", "Abrasion", "Bleeding", "Swelling", "Infected", "Weakness 80%"})
                require(notes.find(text) != std::string::npos, "Every injury and condition must remain visible in the body notes");

            if (argc > 1) capture((std::string(argv[1]) + "-health-injured.ppm").c_str(), pixels(1280,720), 1280,720);
            // Synthetic tag fixtures exercise filtering without changing the player's item definitions.
            auto medicalContents = inventory_fixture::contents(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            for (auto& [id, item] : medicalContents.owned) {
                const auto& config = item.inventory();
                if (!config.stackable) continue;
                auto tags = item.tags(); tags.push_back("medical");
                item = viewer::Item(item.prototype(), config, item.gameplay(), tags).withId(id);
            }
            require(hudInventory.synchronizeContents(medicalContents), "Medical tag fixture must synchronize");
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto medicalCount = medicalContents.quantities.size();
            require(healthElement("health-medical-count")->GetInnerRML() == std::to_string(medicalCount) + " ITEMS" &&
                    healthElement("health-medical-items")->GetInnerRML().find("Submachine gun") == std::string::npos,
                    "Medical list must include only tagged owned items");
            Rml::ElementList supplies;
            healthElement("health-medical-items")->GetElementsByClassName(supplies, "item-preview");
            require(supplies.size() == medicalCount, "Every medical supply row must show an item preview");
            auto* medicalScroll = healthElement("health-medical-scroll");
            require(medicalScroll->GetScrollHeight() > medicalScroll->GetClientHeight(),
                    "Medical supplies must overflow into a scrollable list");
            hud.pointerMove(1100.f / 1280, 400.f / 720); hud.mouseWheel(-4);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(medicalScroll->GetScrollTop() > 0, "Mouse wheel must scroll medical supplies");
            require(hudInventory.consume(loadoutId("pistol_rounds_1"), hudInventory.quantity(loadoutId("pistol_rounds_1"))), "Fixture consumption failed");
            clear(); hud.draw(state, 1280, 720); checkState();
            require(healthElement("health-medical-count")->GetInnerRML() == std::to_string(medicalCount - 1) + " ITEMS" &&
                    medicalScroll->GetScrollTop() > 0,
                    "Consumed stacks must disappear while retaining a scrolled list");
            const auto* firstMedicalRow = healthElement("health-medical-items")->GetChild(0);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(healthElement("health-medical-items")->GetChild(0) == firstMedicalRow && medicalScroll->GetScrollTop() > 0,
                    "Unchanged health frames must retain medical list scroll position");
            state.medical.reset(); state.weariness.reset();
            clear(); hud.draw(state, 1280, 720); checkState();
            require(healthElement("health-record-status")->GetInnerRML() == "Medical records unavailable" &&
                    partColor(viewer::InjuryBodyPart::Head) == Rml::Colourb(245,246,242,77),
                    "Missing medical records must clear stale injuries and show neutral body parts");
            state.medical.emplace();
            for (int i = 0; i < static_cast<int>(viewer::InjuryBodyPart::None); ++i)
                state.medical->addInjury({static_cast<viewer::InjuryBodyPart>(i), viewer::InjuryType::Bruise, .01f, .3f, .2f});
            clear(); hud.draw(state, 1280, 720); checkState();
            Rml::ElementList injuryEntries;
            healthPage->GetElementsByClassName(injuryEntries, "health-injury-entry");
            require(injuryEntries.size() == 29, "Crowded notes must retain all injuries");
            require(healthElement("health-body-scroll")->GetScrollHeight() > healthElement("health-body-scroll")->GetClientHeight(),
                    "Crowded injury notes must remain scrollable");
            hud.pointerMove(600.f / 1280, 400.f / 720); hud.mouseWheel(-5);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(healthElement("health-body-scroll")->GetScrollTop() > 0, "Mouse wheel must scroll crowded injury notes");
            if (argc > 1) capture((std::string(argv[1]) + "-health-crowded.ppm").c_str(), pixels(1280,720), 1280,720);
            clear(); hud.draw(state, 640, 360); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-health-small.ppm").c_str(), pixels(640,360), 640,360);
            require(hudInventory.synchronizeContents(inventory_fixture::contents(std::filesystem::path(VIEWER_HUD_DIR).parent_path())),
                    "Restore the original item tags before testing treatment");
            hud.pointerMove(0, 0);
            const auto bandage = viewer::loadItem(std::filesystem::path(VIEWER_HUD_DIR).parent_path() / "storage/medical", "bandage");
            require(hudInventory.insert(bandage.withId(loadoutId("bandages")), 4, {"backpack/tactical_backpack/main", 4, 5}),
                    "Bandage fixture must fit in the backpack");
            hud.refreshInventoryLayout();
            state.medical.emplace();
            const auto woundId = state.medical->addInjury({viewer::InjuryBodyPart::Head, viewer::InjuryType::Cut, .2f, 0, 0, {true}});
            state.medical->addInjury({viewer::InjuryBodyPart::None, viewer::InjuryType::BloodLoss, .04f});
            state.medical->addInjury({viewer::InjuryBodyPart::None, viewer::InjuryType::MinorBruises, .03f});
            state.health = state.medical->health();
            healthElement("health-body-scroll")->ScrollTo({0, 0}, Rml::ScrollBehavior::Instant);
            clear(); hud.draw(state, 1280, 720); checkState();
            clear(); hud.draw(state, 1280, 720); checkState();
            healthElement("health-body-scroll")->ScrollTo({0, 0}, Rml::ScrollBehavior::Instant);
            clear(); hud.draw(state, 1280, 720); checkState();
            Rml::ElementList dressings;
            healthPage->GetElementsByClassName(dressings, "health-bandage");
            require(dressings.size() == 1 && healthElement("health-body")->GetInnerRML().find("Blood loss") != std::string::npos &&
                    healthElement("health-body")->GetInnerRML().find("Minor bruises") != std::string::npos,
                    "Bleeding wounds need a treatment control and systemic injuries need a visible summary");
            if (argc > 1) capture((std::string(argv[1]) + "-health-bandage.ppm").c_str(), pixels(1280,720), 1280,720);
            hud.takeInventoryActions();
            const auto button = dressings[0]->GetAbsoluteOffset(Rml::BoxArea::Border);
            hud.pointerMove((button.x + 10) / 1280, (button.y + 8) / 720);
            hud.pointerButton(0, true);
            clear(); hud.draw(state, 1280, 720); checkState();
            hud.cancelPointerInteraction(); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(hud.takeInventoryActions().empty() && hudInventory.quantity(loadoutId("bandages")) == 4,
                    "Cancelling a pressed treatment must not consume supplies or send an action");
            hud.pointerMove((button.x + 10) / 1280, (button.y + 8) / 720);
            hud.pointerButton(0, true); hud.pointerButton(0, false);
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto medicalActions = hud.takeInventoryActions();
            require(medicalActions.size() == 1 && medicalActions[0].kind == viewer::InventoryDragActionKind::TreatInjury &&
                    medicalActions[0].injury == woundId && medicalActions[0].item == loadoutId("bandages"),
                    "Clicking Apply bandage must queue the selected stable wound and supply stack");
            require(viewer::applyMedicalItem(*state.medical, hudInventory, medicalActions[0].item, medicalActions[0].injury),
                    "Treatment from the HUD request must succeed");
            clear(); hud.draw(state, 1280, 720); checkState();
            dressings.clear(); healthPage->GetElementsByClassName(dressings, "health-bandage");
            require(dressings.empty() && hudInventory.quantity(loadoutId("bandages")) == 3,
                    "Treated wounds must lose their button and consume exactly one dressing");
            if (argc > 1) capture((std::string(argv[1]) + "-health-treated.ppm").c_str(), pixels(1280,720), 1280,720);
            const auto medicalDir = std::filesystem::path(VIEWER_HUD_DIR).parent_path() / "storage/medical";
            const auto pocket = "backpack/tactical_backpack/front_utility";
            require(hudInventory.insert(viewer::loadItem(medicalDir,"painkiller").withId(loadoutId("painkillers")), 3, {pocket,2,0}) &&
                    hudInventory.insert(viewer::loadItem(medicalDir,"advanced_bandage").withId(loadoutId("advanced_bandages")), 2, {pocket,2,1}) &&
                    hudInventory.insert(viewer::loadItem(medicalDir,"splint").withId(loadoutId("splints")), 2, {pocket,3,0}),
                    "Health fixture must fit the starter supplies");
            hud.refreshInventoryLayout();
            hud.resetMissionInteraction();
            state.medical.emplace();
            using Part = viewer::InjuryBodyPart;
            using Injury = viewer::InjuryType;
            state.medical->attributes().setUpperBodyMuscleMass(.5f);
            state.medical->attributes().setLowerBodyMuscleMass(.5f);
            state.medical->addInjury({Part::RightHand, Injury::Sprain, .08f, .4f, .2f});
            state.medical->addInjury({Part::RightForearm, Injury::Bruise, .05f, .2f, .2f});
            state.medical->addInjury({Part::RightForearm, Injury::Bruise, .03f, .1f, .1f});
            state.medical->addInjury({Part::RightUpperArm, Injury::Strain, .06f, .35f, .1f});
            const auto knee = state.medical->addInjury({Part::LeftKnee, Injury::Cut, .1f, .3f, .15f, {true}});
            state.medical->addInjury({Part::LeftKnee, Injury::Abrasion, .02f, .14f, .05f});
            state.strain = .3f; state.weariness = .12f;
            const auto drawHealth = [&](int width = 1280, int height = 720) {
                state.health = state.medical->health();
                clear(); hud.draw(state, width, height); checkState();
            };
            const auto contains = [&](const char* id, const std::string& text) {
                return healthElement(id)->GetInnerRML().find(text) != std::string::npos;
            };
            const auto clickHealth = [&](Rml::Element* element, int width = 1280, int height = 720) {
                const auto point = element->GetAbsoluteOffset(Rml::BoxArea::Border) + element->GetBox().GetSize(Rml::BoxArea::Border) * .5f;
                hud.pointerMove(point.x / width, point.y / height);
                hud.pointerButton(0, true); hud.pointerButton(0, false);
                drawHealth(width, height); drawHealth(width, height);
            };
            drawHealth(); drawHealth();
            require(contains("health-detail","Left knee") && contains("health-detail","Cut") &&
                    contains("health-recovery","48h") && contains("health-recovery","24h"),
                    "Default selection must prioritize the bleeding wound with awake and sleeping estimates");
            for (const char* text : {"Speed","-7.5%","Right acceleration","-15%","Left limp","Mild","RIGHT ARM",
                                    "Punch strength","-20%","Grip strength","-16%","Block stamina cost","+30%","Punch return time","+35%"})
                require(contains("health-effects", text), "Effects must reflect current limb multipliers and accumulated forearm costs");
            require(!contains("health-effects","Left acceleration") && !contains("health-effects","LEFT ARM"),
                    "Uninjured sides must be clear");
            if (argc > 1) capture((std::string(argv[1]) + "-health-supplies.ppm").c_str(), pixels(1280,720), 1280,720);
            const auto kneeRegion = "health-part-" + std::to_string(static_cast<int>(Part::LeftKnee));
            clickHealth(healthPage->GetElementById(kneeRegion));
            Rml::ElementList eligible;
            healthPage->GetElementsByClassName(eligible, "health-apply");
            require(contains("health-detail","Abrasion") && eligible.size() == 2 &&
                    std::all_of(eligible.begin(), eligible.end(), [](const Rml::Element* control) {
                        const auto id = control->GetAttribute<Rml::String>("data-supply","");
                        return viewer::parseItemId(id) == loadoutId("painkillers") || viewer::parseItemId(id) == loadoutId("splints");
                    }),
                    "Clicking a body part cycles to the second wound without offering a dressing for an abrasion");
            Rml::ElementList kneeNotes;
            healthPage->GetElementsByClassName(kneeNotes, "health-injury-entry");
            const auto cut = std::find_if(kneeNotes.begin(), kneeNotes.end(), [&](const Rml::Element* note) {
                return note->GetAttribute<Rml::String>("data-select","") == std::to_string(knee);
            });
            require(cut != kneeNotes.end(), "Each wound must have its own selectable note");
            clickHealth(*cut);
            require(contains("health-detail","Cut"), "The note must select that wound independently");
            state.handInventoryActive = true;
            drawHealth();
            require(!contains("health-medical-items","data-supply"), "Interrupted inventory access must hide treatment controls");
            state.handInventoryActive = false;
            drawHealth(640,360); drawHealth(640,360);
            if (argc > 1) capture((std::string(argv[1]) + "-health-supplies-small.ppm").c_str(), pixels(640,360), 640,360);
            require(contains("health-medical-items", "21.5 pts") && contains("health-medical-items", "60 pt cap"),
                    "The Health page must show this player's dose strength and the combined cap");
            for (const auto* id : {"painkillers", "painkillers", "splints", "advanced_bandages"}) {
                Rml::ElementList buttons;
                healthPage->GetElementsByClassName(buttons, "health-apply");
                const auto apply = std::find_if(buttons.begin(), buttons.end(), [&](const Rml::Element* control) {
                    return control->GetAttribute<Rml::String>("data-supply","") == std::to_string(loadoutId(id));
                });
                require(apply != buttons.end(), "An eligible supply must be usable in the compact layout");
                clickHealth(*apply,640,360);
                const auto actions = hud.takeInventoryActions();
                require(actions.size() == 1 && actions[0].kind == viewer::InventoryDragActionKind::TreatInjury &&
                        actions[0].item == loadoutId(id) && actions[0].injury == (actions[0].item == loadoutId("painkillers") ? 0 : knee) &&
                        viewer::applyMedicalItem(*state.medical, hudInventory, actions[0].item, actions[0].injury),
                        "A compact treatment click must target the player or the selected wound");
                drawHealth(640,360);
            }
            require(contains("health-stats","PAIN RELIEF ×2 · 4h") && contains("health-stats","43%") &&
                    contains("health-detail","Pain 0%") && hudInventory.quantity(loadoutId("painkillers")) == 1 &&
                    contains("health-detail","Splinted") && contains("health-medical-items","No pain to relieve") &&
                    contains("health-detail","Advanced bandage") && contains("health-detail","Weakness 7.5%") &&
                    !contains("health-medical-items","data-supply") &&
                    contains("health-recovery","32h") && contains("health-recovery","16h") && !contains("health-effects","-15%"),
                    "All treatments must update the selected wound, eligibility, movement and estimates live");
            drawHealth();
            if (argc > 1) capture((std::string(argv[1]) + "-health-recovery.ppm").c_str(), pixels(1280,720), 1280,720);
            state.medical->advance(800, state.dayNight, false);
            drawHealth();
            require(contains("health-recovery","16h") && contains("health-recovery","8h") && contains("health-detail","Damage 5%"),
                    "Healing must update the selected record while F3 stays open");
            state.dayNight.dayLengthSeconds = 0;
            drawHealth();
            require(contains("health-recovery","paused"), "A frozen clock must hide the previous estimate");
            state.dayNight = {};
            state.medical->attributes().setHealthRegeneration(0);
            drawHealth();
            require(contains("health-recovery","disabled"), "Disabled regeneration must hide the previous estimate");
            state.medical->attributes().setHealthRegeneration(.5f);
            state.medical->advance(800, state.dayNight, false);
            drawHealth();
            require(contains("health-detail","Right hand") && !contains("health-detail","Advanced bandage"),
                    "A healed selection must fall back to a live record without retaining its treatment");
            state.medical->advance(1400, state.dayNight, false);
            drawHealth();
            require(contains("health-record-status","No recorded injuries") && !contains("health-medical-items","data-supply"),
                    "Complete healing must clear the last selection and all treatment controls");
            state.medical->addInjury(viewer::PlayerInjury::impact(Part::LeftKnee, viewer::InjuryCause::DogBite, .1f));
            drawHealth(); drawHealth();
            require(contains("health-detail","Dog bite") && contains("health-detail","Puncture") &&
                    contains("health-bleeding","1.5%") && contains("health-regeneration","37.5%") &&
                    contains("health-recovery","64h") && contains("health-medical-items","+100% healing speed"),
                    "Punctures must show their cause, blood loss, recovery and advanced dressing bonus");
            if (argc > 1) capture((std::string(argv[1]) + "-health-bite.ppm").c_str(), pixels(1280,720), 1280,720);
            state.medical.emplace();
            state.medical->addInjury(viewer::PlayerInjury::impact(Part::RightLowerLeg, viewer::InjuryCause::SevereFall, .18f));
            drawHealth(640,360); drawHealth(640,360);
            require(contains("health-detail","Severe fall") && contains("health-detail","Fracture") &&
                    contains("health-medical-items","All injuries") && contains("health-medical-items","60%") &&
                    contains("health-recovery","96h") && !contains("health-bleeding","Blood loss") &&
                    !contains("health-medical-items","data-supply=\"" + std::to_string(loadoutId("bandages")) + "\""),
                    "A fracture must show its own treatment benefits without stale bleeding or dressing controls");
            if (argc > 1) capture((std::string(argv[1]) + "-health-fracture-small.ppm").c_str(), pixels(640,360), 640,360);
            drawHealth();
            state.health.reset(); state.stamina.reset(); state.strain.reset(); state.medical.reset();
            hud.pointerMove(0, 0); // Keep the treatment cursor off the map toolbar during frame comparisons.
            state.screen = viewer::HudScreen::Map;
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto noMap = pixels(1280, 720);
            hud.setMinimap(*mapSource, mapTexture);
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto fullMap = pixels(1280, 720);
            const float originalYaw = state.yawDegrees;
            state.vehicleMapHeading = originalYaw;
            state.yawDegrees += 90;
            clear(); hud.draw(state,1280,720); checkState();
            require(fullMap == pixels(1280,720),"Looking around while driving rotated the full map marker");
            state.vehicleMapHeading.reset();
            clear(); hud.draw(state,1280,720); checkState();
            require(fullMap != pixels(1280,720),"On-foot map marker ignored camera yaw");
            state.yawDegrees = originalYaw;
            require(!isColor(colorAt(fullMap,1280,720,400,205),{220,30,20}) &&
                    !isColor(colorAt(fullMap,1280,720,870,615),{220,210,20}),
                    "The 400 by 300 metre map needs margins above and below its square texture");
            require(isColor(colorAt(fullMap, 1280, 720, 400, 230), {220,30,20}) &&
                    isColor(colorAt(fullMap, 1280, 720, 870, 230), {20,210,30}) &&
                    isColor(colorAt(fullMap, 1280, 720, 400, 590), {20,30,220}) &&
                    isColor(colorAt(fullMap, 1280, 720, 870, 590), {220,210,20}),
                    "Full map is missing imagery, has the wrong orientation or changes original RGB colors");
            {
                const auto violetPixels = [](const std::vector<unsigned char>& image) {
                    std::size_t count = 0;
                    for (std::size_t i = 0; i < image.size(); i += 3)
                        if (isColor({image[i], image[i+1], image[i+2]}, {181,138,230})) ++count;
                    return count;
                };
                state.raceCheckpoints = {{60,-40}, {-60,40}};
                clear(); hud.draw(state, 1280, 720); checkState();
                const auto checkpoints = pixels(1280,720);
                require(violetPixels(checkpoints) > 60 && violetPixels(checkpoints) < 180,
                        "Full map must show small violet checkpoint circles");
                if (argc > 1) capture((std::string(argv[1])+"-race-map.ppm").c_str(), checkpoints,1280,720);
                state.raceCheckpoints.push_back({10000,10000});
                clear(); hud.draw(state, 1280, 720); checkState();
                require(checkpoints == pixels(1280,720), "Offscreen checkpoints must not pile up on the map border");
                state.screen = viewer::HudScreen::Gameplay;
                clear(); hud.draw(state, 1280, 720); checkState();
                const auto minimapCheckpoints = pixels(1280,720);
                require(violetPixels(minimapCheckpoints) > 30 && violetPixels(minimapCheckpoints) < 120,
                        "Minimap must show small violet checkpoint circles");
                if (argc > 1) capture((std::string(argv[1])+"-race-minimap.ppm").c_str(),minimapCheckpoints,1280,720);
                state.raceCheckpoints.pop_back();
                clear(); hud.draw(state, 1280, 720); checkState();
                require(minimapCheckpoints == pixels(1280,720), "Offscreen checkpoints must not pile up on the minimap border");
                state.raceCheckpoints.clear();
                state.screen = viewer::HudScreen::Map;
                clear(); hud.draw(state, 1280, 720); checkState();
                require(fullMap == pixels(1280,720), "Removing race markers must clear the map circles");
            }
            hud.setMinimapRoads(minimapRoadFixture());
            state.position = {1000, 0, 1000};
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto movedMap = pixels(1280,720);
            require(fullMap != movedMap, "Full map player marker did not follow player movement");
            require(isColor(colorAt(movedMap,1280,720,400,230),{220,30,20}) &&
                    isColor(colorAt(movedMap,1280,720,870,590),{220,210,20}),
                    "Full map imagery followed the player or drew roads");
            if (argc > 1) capture((std::string(argv[1]) + "-map.ppm").c_str(), fullMap, 1280, 720);
            clear(); hud.draw(state, 640, 360); checkState();
            require(isColor(colorAt(pixels(640, 360), 640, 360, 200, 115), {220,30,20}),
                    "Full map did not scale with the screen");
            hud.setMinimap(*mapSource, 0);
            clear(); hud.draw(state, 1280, 720); checkState();
            require(noMap == pixels(1280, 720), "Full map retained stale imagery or fallback text after its source was removed");
            state.position = {0, 0, 0};
            state.screen = viewer::HudScreen::Gameplay;
            clear(); hud.draw(state, 1280, 720); checkState();
            require(first == pixels(1280, 720), "Closing a prototype screen failed to restore the gameplay HUD");
        }
        {
            StorageFixture fixture;
            std::ofstream(fixture.directory / "inventory.toml") <<
                "[weapons]\npistol=12\n"
                "[ammo.hud_rounds]\nitem='pistol_rounds'\nquantity=12\n"
                "[ammo.hud_rounds_2]\nitem='pistol_rounds'\nquantity=5\n"
                "[placements.pistol]\nstorage='body/hip_holster/holster'\nx=0\ny=0\n"
                "[placements.hud_rounds]\nstorage='backpack/tactical_backpack/top_quick_access'\nx=0\ny=0\n"
                "[placements.hud_rounds_2]\nstorage='backpack/tactical_backpack/top_quick_access'\nx=1\ny=0\n";
            const auto keys = viewer::loadoutItemIds(fixture.directory);
            const auto rounds = keys.at("hud_rounds"), secondStack = keys.at("hud_rounds_2");
            auto inventory = viewer::loadPlayerInventory(fixture.directory);
            viewer::Hud hud(fixture.directory / "ui", inventory);
            state.screen = viewer::HudScreen::Inventory;
            const auto draw = [&](double elapsed = 0) { state.seconds += elapsed; clear(); hud.draw(state, 1280, 720); checkState(); return pixels(1280, 720); };
            const auto move = [&](float x, float y) { hud.pointerMove(x / 1280, y / 720); };
            const auto changedRegion = [&](const auto& before, const auto& after, int left, int top, int width, int height) {
                for (int y = top; y < top + height; ++y) for (int x = left; x < left + width; ++x)
                    if (colorAt(before, 1280, 720, x, y) != colorAt(after, 1280, 720, x, y)) return true;
                return false;
            };
            draw();
            move(610, 173);
            const auto selected = draw();
            require(hud.takeInventoryActions().empty() && !hud.inventoryDragging(),
                    "Hovering a stack must not send a pickup action");
            require(inventory.consume(rounds, 12), "Could not consume graphical ammo fixture");
            const auto empty = draw();
            require(inventory.locationOf(rounds)->placement && inventory.quantity(rounds) == 0,
                    "Depleted stacks must keep their storage footprint");
            require(changedRegion(selected, empty, 602, 161, 24, 24), "Stack quantity did not refresh in its grid cell");
            require(changedRegion(selected, empty, 910, 170, 314, 110), "Selected stack quantity did not refresh in item details");
            require(empty == draw(), "Unchanged empty stacks must render consistently");
            if (argc > 1) capture((std::string(argv[1]) + "-ammo-empty.ppm").c_str(), empty, 1280, 720);
            move(610, 173); hud.pointerButton(0, true); move(700, 250);
            draw();
            require(inventory.held() && inventory.held()->item == rounds, "Empty ammo stacks must remain draggable");
            auto actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions[0].kind == viewer::InventoryDragActionKind::PickUp &&
                    actions[0].item == rounds && hud.inventoryDragging(),
                    "Dragging must expose one authoritative pickup action");
            require(inventory.consume(secondStack, 1), "Could not consume a second graphical stack");
            draw();
            require(inventory.held() && inventory.held()->item == rounds, "Live ammo updates cancelled the current drag");
            hud.pointerButton(1, true); draw();
            require(!inventory.held() && inventory.quantity(rounds) == 0, "Cancelling a depleted stack drag changed its quantity");
            require(hud.inventoryDragging(), "Queued cancellation must block authoritative placement reconciliation");
            actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions[0].kind == viewer::InventoryDragActionKind::Cancel && !hud.inventoryDragging(),
                    "Cancelling must expose one authoritative action and drain the idle queue");
            // An immediate return is idle locally, but its actions still need delivery.
            move(638, 173); hud.pointerButton(0, true); move(700, 250); move(638, 173); hud.pointerButton(0, false); hud.pointerButton(0, true); hud.pointerButton(0, false);
            draw();
            require(!inventory.held() && hud.inventoryDragging(), "Completed unsent operations must block reconciliation");
            actions = hud.takeInventoryActions();
            require(actions.size() == 2 && actions[0].kind == viewer::InventoryDragActionKind::PickUp &&
                    actions[1].kind == viewer::InventoryDragActionKind::Drop && actions[1].x == 1 && actions[1].y == 0 &&
                    actions[1].storage == "backpack/tactical_backpack/top_quick_access" && !hud.inventoryDragging(),
                    "Immediate return must preserve the pickup/drop order and destination cells");
            hud.refreshInventoryLayout();
            // Counts may change while a placement is waiting for storage access.
            move(638, 173); hud.pointerButton(0, true); move(573, 225); hud.pointerButton(0, false); hud.pointerButton(0, true); hud.pointerButton(0, false);
            draw();
            require(inventory.held() && inventory.held()->item == secondStack, "Ammo placement must wait for storage access");
            require(inventory.consume(secondStack, 1), "Could not consume a pending graphical stack");
            draw(.1); draw(30);
            require(!inventory.held() && inventory.locationOf(secondStack)->placement->storage == "backpack/tactical_backpack/main" &&
                    inventory.quantity(secondStack) == 3, "Quantity refresh interrupted or reset a pending placement");
            actions = hud.takeInventoryActions();
            require(actions.size() == 2 && actions[0].kind == viewer::InventoryDragActionKind::PickUp &&
                    actions[1].kind == viewer::InventoryDragActionKind::Drop,
                    "Timed completion must not enqueue an extra user operation");
        }
        {
            auto hudInventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, hudInventory);
            state.screen = viewer::HudScreen::Inventory;
            const auto draw = [&](double elapsed = 0) { state.seconds += elapsed; clear(); hud.draw(state, 1280, 720); checkState(); return pixels(1280, 720); };
            const auto initial = draw();
            const auto move = [&](float x, float y) { hud.pointerMove(x / 1280, y / 720); };
            const auto click = [&](float x, float y) { move(x,y); hud.pointerButton(0,true); hud.pointerButton(0,false); draw(); };
            const auto heldClick = [&](const char* key, float x, float y) {
                const auto id = loadoutId(key);
                const auto before = *hudInventory.locationOf(id)->placement;
                move(x, y); draw(); // Hover alone exposes details, with no move action.
                click(x, y);
                require(hudInventory.held() && hudInventory.held()->item == id,
                    "One click must pick up the item without requiring pointer motion");
                move(x + 20, y + 20); draw();
                require(hudInventory.held() && hudInventory.held()->item == id,
                    "Releasing the mouse and moving must keep the item attached to the cursor");
                hud.pointerButton(1, true); draw();
                const auto after = hudInventory.locationOf(id);
                require(!hudInventory.held() && after->placement && after->placement->storage == before.storage &&
                    after->placement->x == before.x && after->placement->y == before.y,
                    "Right-click must return the item to its original cells");
            };
            const auto pistol = bodyCell(holster);
            const auto grenade = bodyCell(chest);
            const auto sling = bodyCell(leftSling, 1);
            heldClick("pistol", pistol.x, pistol.y);
            heldClick("he_grenade", grenade.x, grenade.y);
            heldClick("sniper", 573, 273);
            click(pistol.x,pistol.y); move(200,420); click(pistol.x,pistol.y);
            require(!hudInventory.held(), "A second click in the original cells must finish immediately");
            click(573,273); move(800,450); click(573,273);
            require(!hudInventory.held(), "Returning a backpack item with a second click must finish immediately");
            // Round-trip through the short top pocket, including pickup from
            // its occupied grid rather than only dropping into an empty grid.
            move(pistol.x, pistol.y); hud.pointerButton(0, true);
            move(610, 173); hud.pointerButton(0, false); hud.pointerButton(0, true); hud.pointerButton(0, false); draw(); draw(2);
            require(hudInventory.locationOf(loadoutId("pistol"))->placement &&
                hudInventory.locationOf(loadoutId("pistol"))->placement->storage == "backpack/tactical_backpack/top_quick_access",
                "Pistol must fit in the backpack top pocket");
            move(610, 173); hud.pointerButton(0, true); draw();
            move(610, 220); draw();
            require(hudInventory.held() && hudInventory.held()->item == loadoutId("pistol"),
                "A pistol stored in the top pocket must be draggable out again");
            move(pistol.x, pistol.y); hud.pointerButton(0, false); hud.pointerButton(0, true); hud.pointerButton(0, false); draw(); draw(2);
            require(!hudInventory.held() && hudInventory.locationOf(loadoutId("pistol"))->placement &&
                hudInventory.locationOf(loadoutId("pistol"))->placement->storage == "body/hip_holster/holster",
                "Pistol must return to its holster after leaving the top pocket");
            // A swap still needs a destination for the displaced weapon.
            click(573,225); click(645,225);
            require(hudInventory.held() && hudInventory.held()->item == loadoutId("submachine_gun"), "Expected a pending swap");
            (void)hud.takeInventoryActions();
            state.screen = viewer::HudScreen::Gameplay; draw();
            const auto rollback = hud.takeInventoryActions();
            require(!hudInventory.held() && rollback.size() == 1 && rollback[0].kind == viewer::InventoryDragActionKind::Cancel,
                    "Closing with an unfinished swap must restore the inventory on both peers");
            state.screen = viewer::HudScreen::Inventory; draw();
            // Exchange SMG for shotgun, then shotgun for sniper. Cancel must
            // restore all three footprints, rather than only the last item.
            move(573, 225); hud.pointerButton(0, true);
            move(645, 225); hud.pointerButton(0, false); hud.pointerButton(0, true); hud.pointerButton(0, false); draw(); draw(6);
            move(573, 273); hud.pointerButton(0, true); hud.pointerButton(0, false); draw(); draw(4);
            hud.pointerButton(1, true);
            move(900, 500);
            const auto cancelled = draw();
            for (int y = 150; y < 540; ++y) for (int x = 34; x < 872; ++x)
                require(colorAt(initial, 1280, 720, x, y) == colorAt(cancelled, 1280, 720, x, y), "Right-click failed to restore all swapped item footprints");
            // Sniper starts at backpack row 2. Pick up its first cell, rotate,
            // and align the rotated grab cell with the sling's second column.
            move(573, 273); hud.pointerButton(0, true); hud.mouseWheel(1);
            move(sling.x, sling.y);
            const auto held = draw();
            require(held != initial, "Inventory input did not show a held item");
            if (argc > 1) capture((std::string(argv[1]) + "-drag-preview.ppm").c_str(), held, 1280, 720);
            hud.pointerButton(0, false); hud.pointerButton(0, true); hud.pointerButton(0, false);
            const auto pending = draw();
            require(hudInventory.held() && !hudInventory.placements().count(loadoutId("sniper")),
                "Item must remain held until placement access time completes");
            const auto halfway = draw(2.01);
            require(pending != halfway, "Pending placement did not animate its progress bar");
            const auto progressVisible = [](const auto& image, int width, int height) {
                auto* grid = bodyGrid(leftSling);
                const auto p = grid->GetAbsoluteOffset(Rml::BoxArea::Content);
                const auto scale = width / 1280.f;
                const int y = int(p.y + grid->GetBox().GetSize().y + 8 * scale);
                return isColor(colorAt(image, width, height, int(p.x + 10 * scale), y), {245,246,242});
            };
            require(progressVisible(halfway, 1280, 720),
                "Placement progress bar must appear near the destination item");
            clear(); hud.draw(state, 640, 360); checkState();
            require(progressVisible(pixels(640, 360), 640, 360),
                "Pending placement progress must follow viewport scaling");
            move(900, 500);
            const auto movedPending = draw();
            for (int y = 145; y < 485; ++y) for (int x = 34; x < 445; ++x)
                require(colorAt(movedPending,1280,720,x,y) == colorAt(halfway,1280,720,x,y),
                    "Pending item or progress bar followed the mouse away from its destination");
            const auto placed = draw(2.02);
            require(hudInventory.locationOf(loadoutId("sniper"))->placement->storage == "body/left_shoulder_sling/carry" &&
                hudInventory.locationOf(loadoutId("sniper"))->placement->rotation == 90,
                "GUI placement did not update the application's player inventory model");
            const auto at = bodyGrid(leftSling)->GetAbsoluteOffset(Rml::BoxArea::Content);
            require(colorAt(placed, 1280, 720, int(at.x), int(at.y + 65)) != colorAt(initial, 1280, 720, int(at.x), int(at.y + 65)),
                    "Rotated sniper was not placed in the shoulder sling");
            for (int y = 568; y < 690; ++y) for (int x = 34; x < 1246; ++x)
                require(colorAt(initial, 1280, 720, x, y) == colorAt(placed, 1280, 720, x, y), "Storage drag changed the hotbar");
            if (argc > 1) capture((std::string(argv[1]) + "-drag-placed.ppm").c_str(), placed, 1280, 720);
            // Same window fractions work after a 2x render-resolution change.
            clear(); hud.draw(state, 640, 360); checkState();
            move(sling.x, sling.y); hud.pointerButton(0, true); hud.mouseWheel(-1);
            clear(); hud.draw(state, 640, 360); checkState();
            hud.pointerButton(1, true);
            clear(); hud.draw(state, 640, 360); checkState();
            move(900, 500);
            const auto restored = draw();
            for (int y = 150; y < 540; ++y) for (int x = 34; x < 872; ++x)
                require(colorAt(restored,1280,720,x,y) == colorAt(placed,1280,720,x,y), "Right-click failed to restore the previous completed placement");
            move(sling.x, sling.y); hud.pointerButton(0, true); move(sling.x, sling.y + 35); draw();
            require(hudInventory.held().has_value(), "Dragging beyond the movement threshold must pick up the item");
            state.screen = viewer::HudScreen::Skills; draw();
            state.screen = viewer::HudScreen::Inventory;
            move(900, 500);
            const auto reopened = draw();
            for (int y = 150; y < 540; ++y) for (int x = 34; x < 872; ++x)
                require(colorAt(reopened,1280,720,x,y) == colorAt(placed,1280,720,x,y), "Leaving Inventory failed to cancel a held item");
        }
        {
            const auto root = std::filesystem::path(VIEWER_HUD_DIR).parent_path();
            auto inventory = inventory_fixture::crowdedBackpack(root);
            viewer::Weapons weapons(root / "storage/weapons", root / "inventory.toml", true);
            auto physics = std::make_shared<viewer::PhysicsWorld>();
            viewer::GroundItems ground(physics);
            viewer::Model emptyModel;
            viewer::CollisionWorld collision(emptyModel);
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            hud.setGroundItems(ground, weapons, collision);
            state.screen = viewer::HudScreen::Inventory;
            state.feet = {0,0,0}; state.forward = {0,0,-1};
            const auto draw = [&] { clear(); hud.draw(state,1280,720); checkState(); return pixels(1280,720); };
            const auto move = [&](float x, float y) { hud.pointerMove(x/1280,y/720); };
            const auto click = [&](float x, float y) { move(x,y); hud.pointerButton(0,true); hud.pointerButton(0,false); return draw(); };
            draw();
            const auto pistol = bodyCell(holster);
            const auto grenade = bodyCell(chest);
            move(pistol.x, pistol.y); const auto pistolDetails = draw();
            move(grenade.x, grenade.y); const auto grenadeDetails = draw();
            bool hoverChanged = false;
            for (int y=140; y<300; ++y) for (int x=910; x<1230; ++x)
                hoverChanged |= colorAt(pistolDetails,1280,720,x,y) != colorAt(grenadeDetails,1280,720,x,y);
            require(hoverChanged && hud.takeInventoryActions().empty(), "Details must follow hover without clicking");
            auto* context = Rml::GetContext("game-hud");
            Rml::ElementDocument* inventoryPage = nullptr;
            for (int i = 0; i < context->GetNumDocuments(); ++i)
                if (auto* page = context->GetDocument(i); page->GetElementById("body-storage-slots")) inventoryPage = page;
            require(inventoryPage, "Inventory document must be loaded");
            require(inventoryPage->GetElementById("inventory-current-location")->GetInnerRML() == "CHEST POUCH",
                    "Item details must show the compartment name instead of a storage reference");
            Rml::ElementList icons;
            inventoryPage->GetElementById("hotbar-slots")->GetElementsByClassName(icons, "selection-icon");
            require(!icons.empty(), "Assigned shortcuts must use the gameplay HUD icons");
            const auto grenadeCountIs = [&](const char* expected) {
                return inventoryPage->GetElementById("quantity-" + std::to_string(loadoutId("he_grenade")))->GetInnerRML() == expected &&
                    inventoryPage->GetElementById("inventory-quantity")->GetInnerRML() == expected;
            };
            require(grenadeCountIs("1"), "A loaded grenade must show one in its cell and details");
            // A multiplayer snapshot can report a reload while the inventory's
            // magazine replica has no local reload running.
            state.reloadRemaining = 1;
            click(grenade.x, grenade.y);
            const auto blocked = click(940, 400);
            require(!weapons.reloading() && inventory.held() && inventory.held()->item == loadoutId("he_grenade") &&
                    ground.count() == 0 && inventoryPage->GetElementById("inventory-help")->GetInnerRML() == "Wait for the reload to finish",
                    "A known reload must block the predicted ground drop and explain why");
            if (argc > 1) capture((std::string(argv[1]) + "-ground-busy.ppm").c_str(), blocked, 1280, 720);
            click(grenade.x, grenade.y);
            const auto returned = hud.takeInventoryActions();
            require(!inventory.held() && returned.size() == 2 && returned[0].kind == viewer::InventoryDragActionKind::PickUp &&
                    returned[1].kind == viewer::InventoryDragActionKind::Drop && returned[1].item == loadoutId("he_grenade") &&
                    returned[1].expectedDrop.result == viewer::InventoryDrop::Free && !returned[1].expectedDrop.displaced,
                    "Reloading must still allow returning the grenade to storage without sending a ground drop");
            state.reloadRemaining = 0;
            weapons.synchronizeOwnership(inventory, 4, 1, loadoutId("he_grenade"));
            viewer::WeaponReload reload;
            weapons.trigger(true);
            require(weapons.fireAttempt(0, inventory, reload) == viewer::WeaponFireResult::fired,
                    "Could not throw HUD grenade fixture");
            weapons.trigger(false);
            draw(); // The pointer stays on the grenade while gameplay consumes it.
            require(!inventoryPage->GetElementById("quantity-" + std::to_string(loadoutId("he_grenade"))) &&
                    inventory.hotbar()[6] == loadoutId("he_grenade_2"),
                    "The spent grenade's cell must clear and its shortcut must follow the spare");
            if (argc > 1) capture((std::string(argv[1]) + "-grenade-empty.ppm").c_str(), pixels(1280,720), 1280,720);
            require(reload.pending() && reload.update(weapons, inventory, 100) == 1,
                "Could not reload HUD grenade fixture");
            draw();
            const auto* spareBadge = inventoryPage->GetElementById("quantity-" + std::to_string(loadoutId("he_grenade_2")));
            require(spareBadge && spareBadge->GetInnerRML() == "1", "The spare must remain in its own cell");
            require(weapons.equip(0), "Could not restore HUD pistol fixture");
            click(pistol.x,pistol.y); move(940,400); draw();
            require(inventory.held() && ground.count() == 0, "Moving a clicked item must not drop it before the next click");
            require(inventoryPage->GetElementById("inventory-current-location")->GetInnerRML() == "IN HAND" &&
                    inventoryPage->GetElementById("inventory-help")->GetInnerRML() == "Click to drop on ground",
                    "Keep held item details visible and describe the destination before confirming");
            const auto dropped = click(940,400);
            require(!inventory.owns(loadoutId("pistol")) && !weapons.state(0).owned && ground.count() == 1,
                "Clicking ground must create a physical item and remove player ownership");
            bool groundShortcut = false;
            auto* groundContext = Rml::GetContext("game-hud");
            for (int i = 0; i < groundContext->GetNumDocuments(); ++i) {
                auto* doc = groundContext->GetDocument(i);
                if (doc->IsVisible()) if (auto* host = doc->GetElementById("hotbar-slots"))
                    groundShortcut = host->GetInnerRML().find("GROUND") != std::string::npos;
            }
            require(groundShortcut, "The hotbar must retain and label an assigned ground weapon");
            if (argc>1) capture((std::string(argv[1])+"-ground.ppm").c_str(), dropped,1280,720);
            click(914,385); hud.pointerButton(1,true); draw();
            require(ground.count()==1 && !inventory.owns(loadoutId("pistol")), "Cancelling a ground pickup must leave the world item intact");
            click(914,385);
            state.weaponSwitchRemaining = 1;
            click(pistol.x,pistol.y);
            require(ground.count() == 1 && !inventory.owns(loadoutId("pistol")) &&
                    inventoryPage->GetElementById("inventory-help")->GetInnerRML() == "Wait for the weapon switch to finish",
                    "A weapon switch after selecting a ground item must block acquisition");
            state.weaponSwitchRemaining = 0;
            click(pistol.x,pistol.y);
            require(ground.count()==0 && inventory.owns(loadoutId("pistol")) && weapons.state(0).loaded==12,
                "A second click must transfer a ground weapon into the selected inventory cells");
            const auto actions = hud.takeInventoryActions();
            require(actions.size()==3 && actions[0].kind==viewer::InventoryDragActionKind::PickUp &&
                actions[1].kind==viewer::InventoryDragActionKind::DropGround && actions[2].kind==viewer::InventoryDragActionKind::TakeGround,
                "Ground transfers must expose the authoritative operations in order");
            const auto spare = ground.add(*inventory.find(loadoutId("pistol")), 0, viewer::WeaponItem{0, 3, 0}, {.5f, .3f, 0});
            const auto spareId = ground.rootBody(spare)->item.id();
            draw();
            click(914, 385);
            click(pistol.x, pistol.y);
            require(ground.count() == 1 && !inventory.owns(spareId) && hud.takeInventoryActions().empty(),
                    "An occupied holster must reject a second pistol without losing the pickup");
            const auto acquired = click(610, 173);
            const auto pickup = hud.takeInventoryActions();
            require(ground.count() == 0 && inventory.owns(spareId) && inventory.owns(loadoutId("pistol")) &&
                    pickup.size() == 1 && pickup[0].kind == viewer::InventoryDragActionKind::TakeGround &&
                    pickup[0].ground == spare && pickup[0].storage == "backpack/tactical_backpack/top_quick_access",
                    "An empty pocket must accept a second pistol and identify its ground body");
            auto* shortcut = inventoryPage->GetElementById("hotbar-slots")->GetChild(7);
            require(inventory.hotbar()[7] == spareId && shortcut->IsClassSet("item") &&
                    shortcut->GetInnerRML().find("Pistol") != std::string::npos,
                    "The free hotbar slot must show the newly acquired pistol immediately");
            if (argc > 1) capture((std::string(argv[1]) + "-auto-pickup.ppm").c_str(), acquired, 1280, 720);
            click(610, 173);
            hud.shortcutKey(7);
            draw();
            require(!inventory.held() && inventory.hotbar()[7] == spareId && inventory.hotbar()[2] == loadoutId("pistol") &&
                    inventory.placements().at(spareId).storage == pickup[0].storage,
                    "Assigning a spare pistol must preserve its pocket and the original shortcut");
            for (int i=0; i<180; ++i) ground.add(*inventory.find(loadoutId("pistol_rounds_1")), 1+i%60, {}, {.5f,0,0});
            ground.add(*inventory.find(loadoutId("pistol_rounds_1")),60,{}, {5,0,0});
            move(930,400); const auto top = draw();
            hud.mouseWheel(-12); const auto scrolled = draw();
            bool scrollChanged = false;
            for (int y=380; y<530; ++y) for (int x=910; x<1200; ++x)
                scrollChanged |= colorAt(top,1280,720,x,y) != colorAt(scrolled,1280,720,x,y);
            require(scrollChanged, "Ground storage must scroll independently when nearby items exceed the visible grid");
            if (argc>1) capture((std::string(argv[1])+"-ground-scroll.ppm").c_str(), scrolled,1280,720);
            auto* scroll = inventoryPage->GetElementById("ground-scroll");
            draw();
            require(scroll->GetScrollTop() > 0, "Ground scroll should persist while Inventory stays open");
            state.screen = viewer::HudScreen::Gameplay; draw();
            state.screen = viewer::HudScreen::Inventory; draw();
            require(scroll->GetScrollTop() == 0, "Reopening Inventory must show the first ground row");
            const auto knife = viewer::loadItem(root/"storage/items", "hunting_knife");
            const auto held = knife.withCrafting(knife.inventory().model, {{}}).withId(101);
            inventory.assignShortcut(7, {});
            inventory.assignPickupShortcut(held.id());
            require(inventory.hotbar()[7].empty(), "An unstored weapon acquired a shortcut");
            const auto destination = viewer::pickupPlacement(inventory,held,0);
            require(destination && inventory.insert(held,0,*destination), "Cannot store the gripped knife");
            inventory.assignPickupShortcut(held.id());
            hud.refreshInventoryLayout();
            const auto inHand = draw();
            auto* heldSlot = inventoryPage->GetElementById("hotbar-slots")->GetChild(7);
            Rml::ElementList previews;
            heldSlot->GetElementsByClassName(previews, "item-preview");
            require(heldSlot->GetInnerRML().find("ITEM") != std::string::npos && previews.size() == 1 &&
                    previews[0]->GetAttribute<Rml::String>("data-preview-item", "") == std::to_string(held.id()) &&
                    !previews[0]->GetAttribute<Rml::String>("src", "").empty(),
                    "A stored gripped weapon must be labeled ITEM with its own preview");
            if (argc > 1) capture((std::string(argv[1]) + "-held.ppm").c_str(), inHand, 1280, 720);
        }
        {
            const auto root = std::filesystem::path(VIEWER_HUD_DIR).parent_path();
            viewer::PlayerInventory inventory(inventory_fixture::storage(root), {});
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            hud.setGameplayCaching(true);
            viewer::HudState gameplay;
            clear(); hud.draw(gameplay, 1280, 720);
            const auto model = viewer::loadItem(root/"storage/items", "hunting_knife");
            const auto knife = model.withCrafting(model.inventory().model, {{}}).withId(102);
            require(inventory.insert(knife, 0, {"backpack/tactical_backpack/main",0,0,0}) &&
                    inventory.assignShortcut(3, knife.id()), "Could not assign a second hunting knife");
            hud.refreshInventoryLayout();
            gameplay.selectionSlot = 3;
            clear(); hud.draw(gameplay, 1280, 720); checkState();
            auto* selection = Rml::GetContext("game-hud")->GetDocument(0)->GetElementById("selection-slots");
            Rml::ElementList previews;
            selection->GetElementsByClassName(previews, "item-preview");
            require(previews.size() == 1 && previews[0]->GetAttribute<Rml::String>("data-preview-item", "") == std::to_string(knife.id()) &&
                    !previews[0]->GetAttribute<Rml::String>("src", "").empty(),
                    "Gameplay selection must show the assigned gripped item's own preview");
            if (argc > 1) capture((std::string(argv[1])+"-hunting-knife.ppm").c_str(),pixels(1280,720),1280,720);
        }
        {
            const auto root = std::filesystem::path(VIEWER_HUD_DIR).parent_path();
            auto contents = inventory_fixture::contents(root);
            contents.placements.at(loadoutId("pistol")) = {"backpack/tactical_backpack/top_quick_access", 0, 0};
            viewer::PlayerInventory inventory(inventory_fixture::storage(root), std::move(contents));
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            state.screen = viewer::HudScreen::Inventory;
            for (const auto dimensions : {std::array{1280, 720}, std::array{640, 360}, std::array{1366, 768},
                    std::array{1280, 800}, std::array{1024, 768}, std::array{1920, 1080}}) {
                const int width = dimensions[0], height = dimensions[1];
                const float scale = std::min(width / 1280.f, height / 720.f);
                const float left = (width - 1280 * scale) / 2, top = (height - 720 * scale) / 2;
                const auto move = [&](float x, float y) { hud.pointerMove((left + x * scale) / width, (top + y * scale) / height); };
                const auto draw = [&] { clear(); hud.draw(state, width, height); checkState(); };
                draw();
                for (float x : {605.f, 610.f, 620.f, 630.f, 640.f, 648.f}) {
                    for (float y : {163.f, 169.f, 177.f, 183.f}) {
                        move(x, y); hud.pointerButton(0, true); draw();
                        move(x, y + 30); draw();
                        if (!inventory.held()) throw std::runtime_error("Top-pocket pickup failed at " +
                            std::to_string(x) + "," + std::to_string(y) + " at width " + std::to_string(width));
                        hud.pointerButton(0, false); hud.pointerButton(1, true); draw();
                    }
                }
            }
        }
        // Presentation letterboxing must not shift clicks or drag previews.
        // These fitted rectangles are independent of the production fit helper.
        for (const bool topPocket : {true, false}) {
            const auto root = std::filesystem::path(VIEWER_HUD_DIR).parent_path();
            auto contents = inventory_fixture::contents(root);
            contents.placements.at(loadoutId("pistol")) = {topPocket ? "backpack/tactical_backpack/top_quick_access" :
                "backpack/tactical_backpack/front_utility", 0, 0};
            viewer::PlayerInventory inventory(inventory_fixture::storage(root), std::move(contents));
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            state.screen = viewer::HudScreen::Inventory;
            for (const auto fit : {std::array{1920, 1200, 0, 60, 1920, 1080},
                    std::array{2560, 1080, 320, 0, 1920, 1080}, std::array{1921, 1200, 0, 60, 1921, 1081}}) {
                const auto viewport = viewer::presentationViewport(1280, 720, fit[0], fit[1]);
                require(viewport.x == fit[2] && viewport.y == fit[3] && viewport.width == fit[4] && viewport.height == fit[5],
                    "Presented viewport must preserve blit rounding and its top-left origin");
                const auto move = [&](float x, float y) {
                    hud.pointerMove((fit[2] + x * fit[4] / 1280) / fit[0], (fit[3] + y * fit[5] / 720) / fit[1]);
                };
                const auto draw = [&] {
                    clear(); hud.draw(state, 1280, 720, fit[0], fit[1]); checkState(); return pixels(1280, 720);
                };
                draw();
                move(610, topPocket ? 173 : 468); hud.pointerButton(0, true); draw();
                move(900, 340); draw();
                require(inventory.held() && inventory.held()->item == loadoutId("pistol"),
                    "Presented high/low pocket must be clickable at its visible position");
                for (const int y : {110, 340, 540}) {
                    move(900, float(y));
                    const auto dragged = draw();
                    require(isColor(colorAt(dragged, 1280, 720, 900, y), {236, 105, 98}),
                        "Dragged item must follow the pointer vertically through the presented image");
                    if (argc > 1 && topPocket && fit[0] == 1920 && y == 110)
                        capture((std::string(argv[1]) + "-letterboxed-drag.ppm").c_str(), dragged, 1280, 720);
                }
                hud.pointerButton(0, false); hud.pointerButton(1, true); draw();
                // A pointer in a black bar must remain outside the scene.
                hud.pointerMove(0, 0); hud.pointerButton(0, true); move(610, topPocket ? 173 : 468); draw();
                require(!inventory.held(), "Clicking presentation padding must not pick up an inventory item");
                hud.pointerButton(0, false); draw();
            }
        }
        {
            auto inventory = inventory_fixture::crowdedBackpack(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            state.screen = viewer::HudScreen::Inventory;
            const auto draw = [&] { clear(); hud.draw(state, 1280, 720); checkState(); };
            draw();
            auto* context = Rml::GetContext("game-hud");
            const auto page = [&]() {
                for (int i = 0; i < context->GetNumDocuments(); ++i)
                    if (auto* doc = context->GetDocument(i); doc->IsVisible()) return doc;
                throw std::runtime_error("No visible hotbar page");
            };
            const auto moveTo = [&](Rml::Element* element) {
                const auto low = element->GetAbsoluteOffset(Rml::BoxArea::Border);
                const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
                hud.pointerMove((low.x + size.x*.5f)/1280, (low.y + size.y*.5f)/720);
            };
            const auto slot = [&](int index) { return page()->GetElementById("hotbar-slots")->GetChild(index); };
            const auto pistol = bodyCell(holster);
            const auto original = *inventory.locationOf(loadoutId("pistol"))->placement;
            hud.pointerMove(pistol.x/1280, pistol.y/720); hud.pointerButton(0, true); draw();
            moveTo(slot(8)); hud.pointerButton(0, false); draw();
            require(!inventory.held() && inventory.hotbar()[8] == loadoutId("pistol") &&
                inventory.placements().at(loadoutId("pistol")).storage == original.storage &&
                inventory.placements().at(loadoutId("pistol")).rotation == original.rotation,
                "Dropping an item onto a shortcut must bind it instantly and restore its storage");
            auto actions = hud.takeInventoryActions();
            require(actions.size() == 3 && actions[0].kind == viewer::InventoryDragActionKind::PickUp &&
                actions[1].kind == viewer::InventoryDragActionKind::Cancel && actions[2].kind == viewer::InventoryDragActionKind::AssignShortcut,
                "A storage-to-hotbar gesture must replay restoration before assignment");
            const auto replaced = inventory.hotbar()[9];
            moveTo(slot(8)); hud.pointerButton(0, true); draw();
            moveTo(slot(9)); hud.pointerButton(0, false); draw();
            require(inventory.hotbar()[9] == loadoutId("pistol") && inventory.hotbar()[8] == replaced,
                "Dragging shortcut slots must swap their references");
            hud.takeInventoryActions();
            moveTo(slot(9)); hud.pointerButton(1, true); draw();
            require(inventory.hotbar()[9].empty() && inventory.owns(loadoutId("pistol")), "Clearing a shortcut must preserve the owned weapon");
            hud.takeInventoryActions();
            moveTo(slot(8)); hud.pointerButton(0, true);
            moveTo(slot(9)); hud.pointerButton(0, false);
            hud.pointerMove(pistol.x/1280, pistol.y/720); hud.pointerButton(0, true); draw();
            actions = hud.takeInventoryActions();
            require(actions.size() == 2 && actions[0].kind == viewer::InventoryDragActionKind::SwapShortcuts &&
                actions[1].kind == viewer::InventoryDragActionKind::PickUp && inventory.held(),
                "Shortcut edits and storage gestures in one frame must retain their network replay order");
            hud.cancelPointerInteraction(); hud.pointerButton(0, false); draw(); hud.takeInventoryActions();
            state.screen = viewer::HudScreen::Skills; draw();
            auto* skill = page()->GetElementById("melee-skill-entries")->GetChild(0);
            const auto reference = viewer::Shortcut::forSkill(skill->GetAttribute<Rml::String>("data-skill", ""));
            moveTo(skill); hud.pointerButton(0, true); draw();
            moveTo(slot(9)); hud.pointerButton(0, false); draw();
            require(inventory.hotbar()[9] == reference && !inventory.held(), "A skill must bind through the shared hotbar");
            hud.takeInventoryActions();
            moveTo(skill); hud.pointerButton(0, true); hud.pointerButton(0, false); draw();
            hud.shortcutKey(8); draw();
            require(inventory.hotbar()[8] == reference, "Selecting a skill and pressing its shortcut number must assign it");
            hud.takeInventoryActions();
            if (argc > 1) capture((std::string(argv[1]) + "-hotbar-edit.ppm").c_str(), pixels(1280, 720), 1280, 720);
        }
        {
            const auto root = std::filesystem::path(VIEWER_HUD_DIR).parent_path();
            auto inventory = inventory_fixture::crowdedBackpack(root);
            viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
            viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
            viewer::CollisionWorld collision(viewer::Model{});
            viewer::ItemInventoryConfig config;
            config.name="Generated colored crate"; config.type="equipment"; config.width=2; config.height=1;
            config.model.parts.push_back({"body",viewer::ItemModelShape::Box,"wood",{}, {.28f,.16f,.19f}, {.73f,.07f,.41f}});
            const auto crate = viewer::Item("preview_crate",config,{}, {"wood"}).withModel(config.model);
            const auto id = ground.add(crate,0,{}, {.5f,.3f,0});
            const auto crateId = ground.rootBody(id)->item.id();
            ground.add(crate,0,{}, {20,.3f,0});
            viewer::Hud hud(VIEWER_HUD_DIR,inventory);
            hud.setGroundItems(ground,weapons,collision);
            state.screen=viewer::HudScreen::Inventory; state.feet={0,0,0};
            const auto draw = [&] { clear(); hud.draw(state,1280,720); checkState(); };
            draw(); draw();
            auto* context=Rml::GetContext("game-hud");
            Rml::ElementDocument* page=nullptr;
            for (int i=0;i<context->GetNumDocuments();++i)
                if (context->GetDocument(i)->IsVisible()) page=context->GetDocument(i);
            require(page,"Generated preview fixture has no inventory page");
            const auto imageFor = [&](const char* attribute,const std::string& value) -> Rml::Element* {
                Rml::ElementList images; page->GetElementsByClassName(images,"item-preview");
                for (auto* image:images) if (image->GetAttribute<Rml::String>(attribute,"")==value) return image;
                return nullptr;
            };
            auto* image=imageFor("data-preview-ground",std::to_string(id));
            require(image && !image->GetAttribute<Rml::String>("src","").empty() && !inventory.owns(crateId),
                "Opening Inventory must generate a reachable custom ground item's image before acquisition");
            const auto source=image->GetAttribute<Rml::String>("src","");
            const auto low=image->GetParentNode()->GetAbsoluteOffset(Rml::BoxArea::Content);
            const auto size=image->GetParentNode()->GetBox().GetSize(Rml::BoxArea::Content);
            const auto frame=pixels(1280,720);
            int colored=0;
            for (int y=int(low.y);y<int(low.y+size.y);++y) for (int x=int(low.x);x<int(low.x+size.x);++x) {
                const auto color=colorAt(frame,1280,720,x,y);
                colored+=color[0]>color[1]+50 && color[2]>color[1]+40;
            }
            require(colored>10,"The generated ground preview must draw actual colored geometry, not an empty texture");
            require(ground.take(id,inventory,weapons,{"backpack/tactical_backpack/main",0,6,90},state.feet),
                "Could not acquire generated preview fixture");
            hud.refreshInventoryLayout(); draw();
            auto* stored=imageFor("data-preview-item",std::to_string(crateId));
            require(stored && stored->GetAttribute<Rml::String>("src","")==source,
                "Moving a generated item from ground to storage must reuse its appearance image");
            // Check rendered pixels independently of CSS transform declarations.
            // A landscape crate placed at 90 degrees must fit a portrait cell at
            // both ordinary and high display density.
            for (const auto dimensions : {std::pair{1280,720},std::pair{1920,1080}}) {
                clear(); hud.draw(state,dimensions.first,dimensions.second); checkState();
                const auto raster=pixels(dimensions.first,dimensions.second);
                int left=dimensions.first, right=-1, top=dimensions.second, bottom=-1;
                for (int y=0;y<dimensions.second;++y) for (int x=0;x<dimensions.first;++x) {
                    const auto color=colorAt(raster,dimensions.first,dimensions.second,x,y);
                    if (color[0]>color[1]+50 && color[2]>color[1]+40) {
                        left=std::min(left,x); right=std::max(right,x);
                        top=std::min(top,y); bottom=std::max(bottom,y);
                    }
                }
                const auto offset=stored->GetParentNode()->GetAbsoluteOffset(Rml::BoxArea::Content);
                const auto bounds=stored->GetParentNode()->GetBox().GetSize(Rml::BoxArea::Content);
                require(right>=left && bottom-top>right-left && left>=int(offset.x) && right<offset.x+bounds.x &&
                    top>=int(offset.y) && bottom<offset.y+bounds.y,
                    "Rotated item pixels must remain upright within their cells at every HUD density");
            }
            draw();
            if (argc>1) capture((std::string(argv[1])+"-generated-item.ppm").c_str(),pixels(1280,720),1280,720);
        }
        // A registered empty definition must add a visible action without
        // changing the combo placeholders or the shared hotbar.
        {
            StorageFixture fixture;
            auto hudInventory = inventory_fixture::crowdedBackpack(fixture.directory);
            state.screen = viewer::HudScreen::Skills;
            std::vector<unsigned char> original;
            {
                viewer::Hud hud(fixture.directory / "ui", hudInventory);
                clear(); hud.draw(state, 1280, 720); checkState();
                original = pixels(1280, 720);
                std::ofstream(fixture.directory / "skills.toml") << "[melee]\npunch='Punch'\nobject_handling='Object handling'\nkick='Kick'\n";
                std::ofstream(fixture.directory / "skills/melee/kick.skill.toml");
                state.screen = viewer::HudScreen::Gameplay;
                clear(); hud.draw(state, 1280, 720); checkState();
                state.screen = viewer::HudScreen::Skills;
                clear(); hud.draw(state, 1280, 720); checkState();
                require(original == pixels(1280, 720), "Reopening Skills unexpectedly reloaded the catalog");
            }
            viewer::Hud hud(fixture.directory / "ui", hudInventory);
            clear(); hud.draw(state, 1280, 720); checkState();
            const auto configured = pixels(1280, 720);
            std::size_t actionChanges = 0;
            for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) {
                const bool same = colorAt(original, 1280, 720, x, y) == colorAt(configured, 1280, 720, x, y);
                if (x >= 34 && x < 380 && y >= 98 && y < 548) actionChanges += !same;
                else require(same, "Melee registration changed content outside the available skill list");
            }
            require(actionChanges > 300, "Newly registered melee skill did not appear in Skills");
        }
        // Use isolated configuration files to check that actual screen geometry
        // changes with selection, and that reopening a cached page performs no IO.
        {
            StorageFixture fixture;
            fixture.select("backpack='hiking_backpack'\nequipment=['jacket']\n");
            state.screen = viewer::HudScreen::Inventory;
            std::vector<unsigned char> configured;
            {
                auto hudInventory = viewer::loadPlayerInventory(std::filesystem::path(fixture.directory / "ui").parent_path());
                viewer::Hud hud(fixture.directory / "ui", hudInventory);
                clear(); hud.draw(state, 1280, 720); checkState();
                configured = pixels(1280, 720);
                if (argc > 1) capture((std::string(argv[1]) + "-hiking.ppm").c_str(), configured, 1280, 720);
                state.screen = viewer::HudScreen::Gameplay;
                clear(); hud.draw(state, 1280, 720); checkState();
                fixture.select("equipment=[]\n");
                state.screen = viewer::HudScreen::Inventory;
                clear(); hud.draw(state, 1280, 720); checkState();
                require(configured == pixels(1280, 720), "Reopening Inventory unexpectedly reloaded storage files");
            }
            auto emptyHudInventory = viewer::loadPlayerInventory(std::filesystem::path(fixture.directory / "ui").parent_path());
            viewer::Hud emptyHud(fixture.directory / "ui", emptyHudInventory);
            clear(); emptyHud.draw(state, 1280, 720); checkState();
            const auto empty = pixels(1280, 720);
            if (argc > 1) capture((std::string(argv[1]) + "-unequipped.ppm").c_str(), empty, 1280, 720);
            std::size_t bodyChanges = 0, backpackChanges = 0;
            for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) {
                const bool same = colorAt(configured, 1280, 720, x, y) == colorAt(empty, 1280, 720, x, y);
                if (y >= 568) require(same, "Storage configuration changed shared hotbar examples");
                if (y > 140 && y < 540 && !same) {
                    if (x > 34 && x < 424) ++bodyChanges;
                    if (x > 442 && x < 872) ++backpackChanges;
                }
            }
            require(bodyChanges > 100 && backpackChanges > 1000,
                    "Storage selections did not change rendered body compartments and backpack grid");
        }
        {
            auto inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            auto rest = state;
            rest.screen = viewer::HudScreen::Gameplay; rest.mouseCaptured = false;
            rest.objectHandling = true;
            rest.medical.emplace();
            rest.localPlayer = 1; rest.dayNight = {23.5, 1200};
            viewer::SleepPlan plan; plan.join(1); plan.join(2);
            rest.sleepPlan = plan.state();
            const auto draw = [&] { clear(); hud.draw(rest, 1280, 720); checkState(); };
            const auto click = [&](float x, float y) {
                hud.pointerMove(x / 1280, y / 720); draw();
                hud.pointerButton(0, true); draw(); hud.pointerButton(0, false); draw();
            };
            draw(); draw();
            click(1260, 210); draw();
            if (argc > 1) capture((std::string(argv[1]) + "-sleep-panel.ppm").c_str(), pixels(1280,720),1280,720);
            click(1195, 257);
            auto action = hud.takeSleepAction();
            require(action && action->kind == viewer::SleepActionKind::Suggest && action->minutes == 30 &&
                    action->replenish && !action->treatInjuries,
                "Sleep must start with replenishment checked and medical spending unchecked");
            rest.medical->addInjury({viewer::InjuryBodyPart::LeftFoot, viewer::InjuryType::Cut, .1, .88, .4, {true}});
            draw(); click(1195, 257);
            require(!hud.takeSleepAction(), "A painful injury must block an untreated sleep request");
            if (argc > 1) capture((std::string(argv[1]) + "-sleep-pain.ppm").c_str(), pixels(1280,720),1280,720);
            click(1015, 341);
            auto* sleepPage = Rml::GetContext("game-hud")->GetDocument(0);
            const auto sleepText = [&](const char* id) { return sleepPage->GetElementById(id)->GetInnerRML(); };
            require(!hud.takeSleepAction() && inventory.quantity(loadoutId("bandages")) == 4 && inventory.quantity(loadoutId("painkillers")) == 3 &&
                    sleepText("sleep-care-before").find("2 painkillers") != std::string::npos &&
                    sleepText("sleep-care-after").find("1 painkiller") != std::string::npos,
                    "Preview the minimum doses to sleep and at most one more at wake-up without consuming anything");
            if (argc > 1) capture((std::string(argv[1]) + "-sleep-care.ppm").c_str(), pixels(1280,720),1280,720);
            inventory.setQuantity(loadoutId("painkillers"), 1);
            draw(); click(1195, 257);
            require(!hud.takeSleepAction() && sleepText("sleep-care-before").find("Need 1 more painkiller") != std::string::npos &&
                    inventory.quantity(loadoutId("painkillers")) == 1, "The drawer must explain an insufficient supply and block sleep");
            inventory.setQuantity(loadoutId("painkillers"), 3);
            draw();
            click(1195, 257); action = hud.takeSleepAction();
            require(action && action->treatInjuries && action->replenish,
                    "The treatment checkbox must allow sleep with enough doses");
            click(1015, 315);
            require(!hud.takeSleepAction(), "Toggling replenishment alone must not suggest sleep");
            if (argc > 1) capture((std::string(argv[1]) + "-sleep-unchecked.ppm").c_str(), pixels(1280,720),1280,720);
            require(hud.takeInventoryActions().empty(), "Sleep buttons leaked physical inventory actions");
            for (int step = 0; step < 26; ++step) click(1098, 257);
            click(1195, 257); action = hud.takeSleepAction();
            require(action && action->minutes == 720 && !action->replenish && action->treatInjuries,
                    "Changing duration lost the personal preferences");
            for (int step = 0; step < 26; ++step) click(982, 257);
            click(1195, 257); action = hud.takeSleepAction();
            require(action && action->minutes == 30, "Sleep duration must clamp at 30 minutes");
            plan.apply(2, {viewer::SleepActionKind::Suggest, 0, 480}); rest.sleepPlan = plan.state();
            rest.mouseCaptured = true; draw();
            if (argc > 1) capture((std::string(argv[1]) + "-sleep-notification.ppm").c_str(), pixels(1280,720),1280,720);
            rest.mouseCaptured = false; draw();
            click(1140, 266); action = hud.takeSleepAction();
            require(action && action->kind == viewer::SleepActionKind::Guard && action->revision == plan.state().revision,
                "Remote notification must offer a revision-bound guard response");
            click(1060, 301); draw(); // Another duration opens the existing proposal in the drawer.
            click(1098, 257); click(1195, 257); action = hud.takeSleepAction();
            require(action && action->kind == viewer::SleepActionKind::Suggest && action->minutes == 510 && !action->replenish,
                "Counterproposal must edit the suggested duration in half-hour steps");
            plan.apply(1, *action); rest.sleepPlan = plan.state(); draw();
            click(973,315); action = hud.takeSleepAction();
            require(action && action->kind == viewer::SleepActionKind::Accept && action->replenish && action->treatInjuries &&
                    action->revision == plan.state().revision && plan.apply(1, *action),
                "Changing the checkbox while waiting must update this player's response");
            plan.apply(2, {viewer::SleepActionKind::Guard, plan.state().revision, 30}); rest.sleepPlan = plan.state(); draw();
            if (argc > 1) capture((std::string(argv[1]) + "-sleep-agreed.ppm").c_str(), pixels(1280,720),1280,720);
            require(hud.takeInventoryActions().empty(), "Sleep notification changed equipment");
            clear(); hud.draw(rest, 960, 540); checkState();
            if (argc > 1) capture((std::string(argv[1]) + "-sleep-540p.ppm").c_str(), pixels(960,540),960,540);
            const auto fitted = viewer::presentationViewport(960, 540, 1000, 1000);
            const auto fittedDraw = [&] { clear(); hud.draw(rest, 960, 540, 1000, 1000); checkState(); };
            const auto fittedClick = [&](float x, float y) {
                hud.pointerMove((fitted.x + x / 1280 * fitted.width) / 1000,
                    (fitted.y + y / 720 * fitted.height) / 1000);
                fittedDraw(); hud.pointerButton(0, true); fittedDraw(); hud.pointerButton(0, false); fittedDraw();
            };
            fittedDraw(); fittedClick(1098, 257); fittedClick(1195, 257); action = hud.takeSleepAction();
            require(action && action->minutes == 540,
                "Scaled sleep controls must use the fitted presentation image for pointer input");
            draw();
            rest.objectHandling = false;
            rest.mouseCaptured = true; draw(); rest.mouseCaptured = false; draw();
            click(1260, 210); // Open again after mouse capture has closed the panel.
            hud.pointerMove(1195.f / 1280, 257.f / 720); hud.pointerButton(0, true); draw();
            hud.cancelPointerInteraction(); draw(); hud.pointerButton(0, false); draw();
            require(!hud.takeSleepAction(), "Cancelled sleep press sent a proposal");
            require(hud.takeInventoryActions().empty(), "Sleep notification changed equipment");
            plan.apply(2, {viewer::SleepActionKind::Suggest, plan.state().revision, 600});
            rest.sleepPlan = plan.state(); draw(); draw();
            hud.pointerMove(985.f / 1280, 266.f / 720);
            hud.pointerButton(0, true); hud.pointerButton(0, false);
            plan.apply(2, {viewer::SleepActionKind::Suggest, plan.state().revision, 630});
            rest.sleepPlan = plan.state(); draw();
            require(!hud.takeSleepAction(), "Queued consent approved a counterproposal that had not been displayed");
            viewer::SleepPlan sleeping; sleeping.join(1);
            rest.dayNight = {12, 1200};
            rest.calendarOffsetSeconds = 1760;
            sleeping.apply(1,{viewer::SleepActionKind::Suggest,0,480}); sleeping.begin(0,rest.dayNight);
            rest.sleepPlan = sleeping.state(); rest.gameSeconds = 100; rest.mouseCaptured = true;
            draw(); draw();
            require(sleepText("sleep-rest-day") == "DAY 3" && sleepText("sleep-rest-clock") == "01:12" &&
                    sleepText("sleep-wake").find("07:12") != std::string::npos &&
                    sleepText("sleep-rest-remaining") == "06:00 remaining",
                    "A restored calendar must shift wake time without changing the sleep countdown");
            require(isColor(colorAt(pixels(1280,720),1280,720,1210,60),{0,0,0}),
                "Sleep blackout must cover the world and ordinary HUD");
            if(argc>1) capture((std::string(argv[1])+"-sleep-blackout.ppm").c_str(),pixels(1280,720),1280,720);
            rest.mouseCaptured = false; draw(); click(640,450);
            action = hud.takeSleepAction();
            require(action && action->kind == viewer::SleepActionKind::Cancel && action->revision == sleeping.state().revision,
                "Blackout wake button must send an authoritative wake action");
            sleeping.apply(1,*action,100); rest.sleepPlan = sleeping.state(); draw();
            if(argc>1) capture((std::string(argv[1])+"-sleep-woke.ppm").c_str(),pixels(1280,720),1280,720);
            viewer::SleepPlan watch; watch.join(1); watch.join(2);
            watch.apply(2,{viewer::SleepActionKind::Suggest,0,480});
            watch.apply(1,{viewer::SleepActionKind::Guard,watch.state().revision,30});
            watch.begin(100,rest.dayNight); rest.sleepPlan = watch.state(); draw(); draw();
            require(isColor(colorAt(pixels(1280,720),1280,720,1210,60),{0,0,0}),
                "Automatic guard watch must black out the world and ordinary HUD");
            if (argc > 1) {
                capture((std::string(argv[1])+"-sleep-guard-blackout.ppm").c_str(),pixels(1280,720),1280,720);
                clear(); hud.draw(rest,960,540); checkState();
                capture((std::string(argv[1])+"-sleep-guard-blackout-540p.ppm").c_str(),pixels(960,540),960,540);
                draw();
            }
            click(560,450); action = hud.takeSleepAction();
            require(action && action->kind == viewer::SleepActionKind::Accept && action->treatInjuries,
                "Guard blackout must let the player join sleep");
            watch.guardSpotted({1,"Bandi",1,{28,1.7f,-70}},100); rest.sleepPlan = watch.state(); draw();
            if (argc > 1) {
                capture((std::string(argv[1])+"-sleep-guard-alert.ppm").c_str(),pixels(1280,720),1280,720);
                clear(); hud.draw(rest,960,540); checkState();
                capture((std::string(argv[1])+"-sleep-guard-alert-540p.ppm").c_str(),pixels(960,540),960,540);
                draw();
            }
            if (argc > 1) {
                for (const auto reason : {viewer::SleepWakeReason::PlayerJoined, viewer::SleepWakeReason::PlayerLeft,
                    viewer::SleepWakeReason::Threat, viewer::SleepWakeReason::Damage, viewer::SleepWakeReason::Rested,
                    viewer::SleepWakeReason::Noise}) {
                    rest.sleepPlan.wakeReason = reason;
                    draw();
                    const auto prefix = std::string(argv[1]) + "-sleep-wake-" + std::to_string(static_cast<int>(reason));
                    capture((prefix + ".ppm").c_str(),pixels(1280,720),1280,720);
                    clear(); hud.draw(rest, 960, 540); checkState();
                    capture((prefix + "-540p.ppm").c_str(),pixels(960,540),960,540);
                }
                rest.gameSeconds = 108; draw();
                capture((std::string(argv[1])+"-sleep-wake-expired.ppm").c_str(),pixels(1280,720),1280,720);
            }
        }
        {
            auto inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            auto drawer = state;
            drawer.screen = viewer::HudScreen::Gameplay; drawer.objectHandling = true;
            drawer.commandWheelOpen = false; drawer.selectionSlot = -1;
            drawer.weaponSwitchRemaining = drawer.reloadRemaining = 0;
            const auto draw = [&] { clear(); hud.draw(drawer, 1280, 720); checkState(); };
            const auto move = [&](float x, float y) { hud.pointerMove(x / 1280, y / 720); };
            const auto settle = [&] {
                for (int frame = 0; frame < 8; ++frame) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(35)); draw();
                }
            };
            draw();
            if (argc > 1) capture((std::string(argv[1]) + "-equipment-tab.ppm").c_str(), pixels(1280,720),1280,720);
            drawer.mouseCaptured = false;
            drawer.freehandPointer = glm::vec2(.5f);
            draw();
            const auto hand = pixels(1280,720);
            if (argc > 1) capture((std::string(argv[1]) + "-freehand.ppm").c_str(), hand,1280,720);
            drawer.freehandPointer.reset();
            draw();
            const auto noHand = pixels(1280,720);
            int handPixels = 0;
            for (int y=360; y<390; ++y) for (int x=626; x<658; ++x)
                handPixels += colorAt(hand,1280,720,x,y) != colorAt(noHand,1280,720,x,y);
            require(handPixels > 120, "Freehand icon must appear at the pointer and clear when handling ends");
            move(1260, 340); draw();
            settle();
            if (argc > 1) capture((std::string(argv[1]) + "-equipment-list.ppm").c_str(), pixels(1280,720),1280,720);
            move(1080, 380); draw(); hud.pointerButton(0, true); draw();
            auto actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions[0].kind == viewer::InventoryDragActionKind::HandPickUp &&
                actions[0].item && !inventory.held(), "Drawer row press must request physical retrieval without taking GUI ownership");
            drawer.handInventoryActive = true;
            move(700, 360); draw();
            settle();
            require(hud.takeInventoryActions().empty(), "Closing the drawer must preserve a continuously held item");
            move(1260, 340); draw();
            settle();
            hud.pointerButton(0, false); draw(); actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions[0].kind == viewer::InventoryDragActionKind::HandStore,
                "Reopening the drawer and releasing inside it must request return to storage");
            drawer.handInventoryActive = false;
            move(700, 360); hud.pointerButton(0, true); draw(); actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions[0].kind == viewer::InventoryDragActionKind::HandGrabWorld,
                "Freehand world presses must grab through the same pointer routing as drawer clicks");
            move(700, 360); hud.pointerButton(0, false); draw(); actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions[0].kind == viewer::InventoryDragActionKind::HandRelease,
                "Releasing outside the equipment drawer must drop the physical item");
            move(1260, 340); draw();
            settle();
            move(1100, 450); draw(); const auto beforeScroll = pixels(1280,720);
            hud.mouseWheel(-5); draw();
            require(beforeScroll != pixels(1280,720) && hud.takeInventoryActions().empty(),
                "The equipment drawer must scroll without transferring inventory");
            const auto rejectionPixels = [&] {
                const auto frame = pixels(1280,720);
                std::size_t red = 0;
                for (int y = 220; y < 520; ++y) for (int x = 1008; x < 1276; ++x)
                    if (isColor(colorAt(frame,1280,720,x,y), {236,105,98})) ++red;
                return red;
            };
            require(rejectionPixels() == 0, "An ordinary drawer must not show a rejection highlight");
            ++drawer.handStoreRejections; draw();
            require(rejectionPixels() > 500, "A rejected return must highlight the scrolling equipment list in red");
            if (argc > 1) capture((std::string(argv[1]) + "-equipment-rejected.ppm").c_str(), pixels(1280,720),1280,720);
            drawer.seconds += 1; draw();
            require(rejectionPixels() > 500, "The rejection highlight must remain visible long enough to read");
            drawer.seconds += .5; draw();
            require(rejectionPixels() == 0, "Repeated snapshots must not restart an expired rejection highlight");
            ++drawer.handStoreRejections; draw();
            require(rejectionPixels() > 500, "A later rejected return must trigger a fresh highlight");
        }
        {
            const auto root = std::filesystem::path(VIEWER_HUD_DIR).parent_path();
            auto contents = viewer::loadInventoryContents(root);
            const auto wire = contents.owned.at(loadoutId("wire_spool"));
            contents.owned.insert_or_assign(loadoutId("wire_spool"), viewer::Item(wire.prototype(), wire.inventory(), {}, {"bind"}).withId(wire.id()));
            viewer::PlayerInventory inventory(viewer::loadStorageLoadout(root / "storage"), std::move(contents));
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            viewer::HudState crafting;
            crafting.screen = viewer::HudScreen::Crafting;
            crafting.objectHandling = true;
            crafting.mode = "OBJECT HANDLING";
            int width = 1280, height = 720;
            const auto draw = [&] {
                glDisable(GL_SCISSOR_TEST); glClearColor(.2f, .3f, .4f, 1); glClear(GL_COLOR_BUFFER_BIT);
                glEnable(GL_SCISSOR_TEST);
                hud.draw(crafting, width, height); checkState();
            };
            const auto page = [&](const char* id) -> Rml::ElementDocument* {
                auto* context = Rml::GetContext("game-hud");
                for (int index = 0; index < context->GetNumDocuments(); ++index) {
                    auto* document = context->GetDocument(index);
                    if (document->IsVisible() && document->GetElementById(id)) return document;
                }
                throw std::runtime_error(std::string("Missing visible crafting test element: ") + id);
            };
            const auto move = [&](float x, float y) { hud.pointerMove(x / width, y / height); };
            const auto moveTo = [&](Rml::Element& element) {
                const auto point = element.GetAbsoluteOffset(Rml::BoxArea::Border);
                const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
                move(point.x + size.x * .5f, point.y + size.y * .5f);
            };
            const auto leaveDrawer = [&](Rml::Element& drawer, bool right) {
                const auto point=drawer.GetAbsoluteOffset(Rml::BoxArea::Border);
                const auto size=drawer.GetBox().GetSize(Rml::BoxArea::Border);
                move(point.x+(right ? size.x+1 : -1),point.y+size.y*.5f);
            };
            const auto moveToHeader = [&](Rml::Element& drawer) {
                const auto point=drawer.GetAbsoluteOffset(Rml::BoxArea::Border);
                const auto size=drawer.GetBox().GetSize(Rml::BoxArea::Border);
                move(point.x+size.x*.5f,point.y+12);
            };
            const auto click = [&](const char* id) {
                moveTo(*page(id)->GetElementById(id));
                hud.pointerButton(0, true); hud.pointerButton(0, false); draw();
            };
            draw(); draw();
            auto* gameplay = page("equipment-drawer");
            auto* equipment = gameplay->GetElementById("equipment-drawer");
            require(equipment->IsVisible(true) && equipment->IsClassSet("expanded"),
                "Crafting must show the inventory drawer on entry even with the cursor captured");
            const auto frame = pixels(width, height);
            for (const auto point : {glm::ivec2{550,300}, glm::ivec2{640,360}, glm::ivec2{740,430}})
                require(isColor(colorAt(frame,width,height,point.x,point.y),{51,77,102}),
                    "Crafting must preserve the visible game area instead of dimming the center");
            auto* mode = gameplay->GetElementById("mode");
            require(mode && mode->IsVisible(true) && mode->GetInnerRML() == "OBJECT HANDLING" &&
                    mode->GetAbsoluteOffset().y > height * .8f,
                "Crafting must retain the existing interaction-mode text at the bottom");
            auto* materials = gameplay->GetElementById("crafting-list");
            std::set<viewer::ItemId> listed;
            for (int index = 1; index < materials->GetNumChildren(); ++index)
                listed.insert(viewer::parseItemId(materials->GetChild(index)->GetAttribute<Rml::String>("data-item", "")));
            std::set<viewer::ItemId> craftingItems;
            for (const auto* key : {"bandages", "rags", "duct_tape", "wire_spool", "nails", "broom", "reference_axe", "cleaver", "knife",
                "screwdriver", "hammer", "paring_knife", "utility_knife", "hunting_knife", "machete", "arming_sword"}) craftingItems.insert(loadoutId(key));
            require(materials->GetNumChildren() == static_cast<int>(craftingItems.size()) + 1 && listed == craftingItems,
                "Crafting must list tagged supplies once each and exclude ordinary inventory");
            require(materials->GetInnerRML().find("10 m") != std::string::npos &&
                    materials->GetInnerRML().find("20 m") != std::string::npos,
                "Crafting must show tape and wire in metres instead of raw quantity quanta");
            require(inventory.setQuantity(loadoutId("duct_tape"), 1250), "Could not set a fractional tape quantity");
            draw();
            require(materials->GetInnerRML().find("1.25 m") != std::string::npos,
                "Crafting quantities must refresh after fractional material consumption");
            require(inventory.setQuantity(loadoutId("duct_tape"), 10000), "Could not restore the tape quantity");
            draw();
            if (argc > 1) capture((std::string(argv[1]) + "-crafting.ppm").c_str(),frame,width,height);

            crafting.mouseCaptured = false;
            draw();
            auto* list = gameplay->GetElementById("equipment-list");
            require(list->GetInnerRML().find("s · ")==std::string::npos,
                "Instant Crafting drawer retrieval must not display the ordinary timed access label");
            auto* row = list->GetChild(0);
            require(row && row->HasAttribute("item"), "Crafting inventory fixture must contain an equippable item");
            moveTo(*row); hud.pointerButton(0,true); draw();
            auto actions = hud.takeInventoryActions();
            require(actions.empty(), "Pressing a Crafting inventory row must wait for the cursor to leave its drawer");
            moveToHeader(*equipment); draw();
            require(hud.takeInventoryActions().empty(), "Dragging within the inventory drawer must not retrieve an item");
            leaveDrawer(*equipment,false); draw();
            actions=hud.takeInventoryActions();
            require(actions.size() == 1 && actions.front().kind == viewer::InventoryDragActionKind::HandPickUp &&
                    actions.front().item && !inventory.held(),
                "Crossing the inventory drawer edge must immediately request the physical item");
            crafting.handInventoryActive = true;
            moveTo(*gameplay->GetElementById("crafting-panel")); hud.pointerButton(0,false); draw();
            actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions.front().kind == viewer::InventoryDragActionKind::HandStore,
                "Releasing an inventory drag inside the Crafting list must return the held item to storage");
            crafting.handInventoryActive = false;
            moveTo(*list->GetChild(0)); hud.pointerButton(0,true); hud.pointerButton(0,false); draw();
            require(hud.takeInventoryActions().empty(), "Clicking an inventory row without leaving its drawer must keep it in storage");
            moveTo(*list->GetChild(0)); hud.pointerButton(0,true);
            leaveDrawer(*equipment,false); hud.pointerButton(0,false); draw();
            actions = hud.takeInventoryActions();
            require(actions.size() == 2 && actions[0].kind == viewer::InventoryDragActionKind::HandPickUp &&
                    actions[1].kind == viewer::InventoryDragActionKind::HandEndDrag,
                "An inventory drag completed in one render frame must retrieve before parking the item");
            crafting.handInventoryActive = true;
            move(width * .5f, height * .5f); draw();
            require(equipment->IsClassSet("expanded") && hud.takeInventoryActions().empty(),
                "Moving into the game area must keep the crafting inventory pinned without releasing a grip");
            moveTo(*gameplay->GetElementById("equipment-tab")); hud.pointerButton(0,true);
            moveTo(*gameplay->GetElementById("crafting-panel")); hud.pointerButton(0,false); draw();
            require(equipment->IsClassSet("expanded") && hud.takeInventoryActions().empty(),
                "Releasing an inventory-tab press over Crafting must clear the gesture without collapsing or releasing a grip");
            click("crafting-collapse");
            require(hud.takeInventoryActions().empty(), "Collapsing Crafting must not release an inventory grip");
            click("crafting-tab-handle");
            require(hud.takeInventoryActions().empty(), "Reopening Crafting must not release an inventory grip");
            click("equipment-close");
            require(!equipment->IsClassSet("expanded") && hud.takeInventoryActions().empty(),
                "Collapsing the crafting inventory must preserve a held item");
            move(width * .5f, height * .5f); draw();
            require(!equipment->IsClassSet("expanded"), "Crafting inventory must stay collapsed until its tab is clicked");
            click("equipment-tab"); draw();
            require(equipment->IsClassSet("expanded") && hud.takeInventoryActions().empty(),
                "The crafting inventory tab must reopen the drawer without releasing a held item");
            moveTo(*list->GetChild(0)); hud.pointerButton(0,false); draw();
            actions = hud.takeInventoryActions();
            require(actions.size() == 1 && actions.front().kind == viewer::InventoryDragActionKind::HandStore,
                "Releasing in the crafting inventory must use the existing storage transaction");
            crafting.handInventoryActive = false;

            require(materials->GetChild(0)->HasAttribute("data-tool"),
                "Set grip must always be the first crafting tool without an inventory item");
            moveTo(*materials->GetChild(0)); hud.pointerButton(0,true); draw();
            require(hud.takeInventoryActions().empty(), "Set grip must wait until its drag leaves the Crafting drawer");
            auto* materialDrawer=gameplay->GetElementById("crafting-drawer");
            leaveDrawer(*materialDrawer,true); draw();
            actions=hud.takeInventoryActions();
            require(actions.size()==1 && actions.front().kind==viewer::InventoryDragActionKind::SetGripBegin &&
                !actions.front().item,"The grip tool must start an independent editor without retrieving inventory");
            move(width*.5f,height*.5f); hud.pointerButton(0,false);
            move(width*.6f,height*.4f); draw();
            actions=hud.takeInventoryActions();
            require(actions.size()==1 && actions.front().kind==viewer::InventoryDragActionKind::HandEndDrag &&
                    actions.front().releasePointer==glm::vec2(.5f,.5f),
                "Set grip must use the release position even if the pointer moves again before drawing");
            moveTo(*materials->GetChild(0)); hud.pointerButton(0,true);
            leaveDrawer(*materialDrawer,true);
            moveToHeader(*materialDrawer); hud.pointerButton(0,false); draw();
            actions=hud.takeInventoryActions();
            require(actions.size()==2 && actions[0].kind==viewer::InventoryDragActionKind::SetGripBegin &&
                actions[1].kind==viewer::InventoryDragActionKind::HandRelease,
                "Returning the grip tool to the drawer must cancel its editor without a storage transaction");

            moveTo(*materials->GetChild(1)); hud.pointerButton(0,true); draw();
            require(hud.takeInventoryActions().empty(), "Pressing a material row must keep it in storage inside its drawer");
            moveToHeader(*materialDrawer); draw();
            require(hud.takeInventoryActions().empty(), "Leaving the material list for its drawer header must not retrieve an item");
            leaveDrawer(*materialDrawer,true); draw();
            actions=hud.takeInventoryActions();
            require(actions.size()==1 && actions.front().kind==viewer::InventoryDragActionKind::HandPickUp &&
                actions.front().item,"Crossing the Crafting drawer edge must immediately request the physical material");
            crafting.handInventoryActive=true;
            move(width*.5f,height*.5f); hud.pointerButton(0,false); draw();
            actions=hud.takeInventoryActions();
            require(actions.size()==1 && actions.front().kind==viewer::InventoryDragActionKind::HandEndDrag,
                "Releasing a Crafting material over the world must finish its drag without dropping it");
            crafting.handInventoryActive=false;
            moveTo(*materials->GetChild(1)); hud.pointerButton(0,true); draw();
            hud.cancelPointerInteraction(); draw();
            require(hud.takeInventoryActions().empty(), "Cancelling a material drag inside its drawer must leave inventory untouched");
            move(width*.5f,height*.5f); hud.pointerButton(0,true); hud.pointerButton(0,false); draw();
            actions=hud.takeInventoryActions();
            require(actions.size()==2 && actions[0].kind==viewer::InventoryDragActionKind::HandGrabWorld &&
                actions[1].kind==viewer::InventoryDragActionKind::HandEndDrag,
                "An unclaimed world click must route a physical grab/drive and a non-dropping release");
            move(width*.5f,height*.5f); hud.pointerButton(0,true); hud.pointerButton(0,false);
            moveTo(*materials->GetChild(1)); hud.pointerButton(0,true);
            leaveDrawer(*materialDrawer,true); hud.pointerButton(0,false); draw();
            actions=hud.takeInventoryActions();
            require(actions.size()==4 && actions[0].kind==viewer::InventoryDragActionKind::HandGrabWorld &&
                actions[1].kind==viewer::InventoryDragActionKind::HandEndDrag &&
                actions[2].kind==viewer::InventoryDragActionKind::HandPickUp && actions[3].kind==viewer::InventoryDragActionKind::HandEndDrag,
                "World and material gestures received together must retain their physical action order");
            for (const auto point:{glm::vec2{600,10},glm::vec2{600,700},glm::vec2{2,300}}) {
                move(point.x,point.y); hud.pointerButton(0,true); hud.pointerButton(0,false); draw();
                require(hud.takeInventoryActions().empty(),"Crafting frame chrome must not grab or drive a world prop");
            }

            width = 640; height = 360; draw(); draw();
            const auto small = pixels(width,height);
            require(isColor(colorAt(small,width,height,320,180),{51,77,102}) && mode->IsVisible(true) &&
                    mode->GetAbsoluteOffset().y > height * .8f,
                "The small crafting frame must retain a clear game center and bottom interaction mode");
            if (argc > 1) capture((std::string(argv[1]) + "-crafting-small.ppm").c_str(),small,width,height);
            width = 1280; height = 720; draw();
            click("equipment-close");
            crafting.screen = viewer::HudScreen::Inventory; draw();
            click("crafting-tab");
            require(hud.takeScreenRequest() == viewer::HudScreen::Crafting && !hud.takeScreenRequest(),
                "The F5 Crafting tab must request the crafting frame exactly once");
            crafting.screen = viewer::HudScreen::Crafting; draw(); draw();
            require(equipment->IsClassSet("expanded"), "Reentering Crafting from another page must reopen the inventory drawer");
            click("inventory-tab");
            require(hud.takeScreenRequest() == viewer::HudScreen::Inventory,
                "Crafting frame navigation must retain the normal menu page tabs");
            click("crafting-tab");
            require(hud.takeScreenRequest() == viewer::HudScreen::Gameplay,
                "Clicking the active F5 tab must close the crafting frame");
            click("crafting-close");
            require(hud.takeScreenRequest() == viewer::HudScreen::Gameplay,
                "Closing the crafting frame must request ordinary gameplay");
            crafting.slot = static_cast<int>(viewer::craftedSlot);
            crafting.equipment = "Reference Broom Stick";
            draw();
            require(gameplay->GetElementById("weapon")->IsClassSet("axe"),
                "Acquiring a crafted item must select its directional melee icon while crafting");
            crafting.screen = viewer::HudScreen::Gameplay;
            crafting.objectHandling = false;
            crafting.mode = "ITEM";
            crafting.mouseCaptured = true;
            draw();
            require(gameplay->GetElementById("weapon")->IsClassSet("axe") &&
                    gameplay->GetElementById("weapon-icon")->IsVisible(true),
                "Closing Crafting with a crafted item equipped must show its directional melee icon");
        }
        {
            auto inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_HUD_DIR).parent_path());
            viewer::Hud hud(VIEWER_HUD_DIR, inventory);
            viewer::HudState menuState; menuState.screen = viewer::HudScreen::MissionMenu;
            const auto draw = [&] { clear(); hud.draw(menuState, 1280,720); checkState(); };
            draw();
            auto* context = Rml::GetContext("game-hud");
            Rml::ElementDocument* page = nullptr;
            for (int i=0; i<context->GetNumDocuments(); ++i)
                if (auto* doc = context->GetDocument(i); doc->GetElementById("mission-panel")) page = doc;
            require(page, "Escape mission menu document is missing");
            const auto click = [&](const char* id) {
                auto* element = page->GetElementById(id);
                const auto low = element->GetAbsoluteOffset(Rml::BoxArea::Border), size = element->GetBox().GetSize(Rml::BoxArea::Border);
                hud.pointerMove((low.x+size.x*.5f)/1280, (low.y+size.y*.5f)/720);
                hud.pointerButton(0,true); hud.pointerButton(0,false); draw();
            };
            require(!hud.takeMissionMenuAction(), "Opening the mission menu must not leave the session");
            require(!page->GetElementById("mission-report")->IsVisible(true), "Local menu offered a report upload");
            menuState.reportsEnabled = true;
            draw();
            click("mission-report");
            require(hud.takeMissionMenuAction() == viewer::MissionMenuAction::Report, "Send report button was unavailable");
            hud.missionMenuKey(viewer::MissionMenuKey::Previous);
            hud.missionMenuKey(viewer::MissionMenuKey::Activate);
            draw();
            require(hud.takeMissionMenuAction() == viewer::MissionMenuAction::Report, "Report keyboard action failed");
            menuState.reportsEnabled = false;
            draw();
            click("mission-abandon");
            require(!hud.takeMissionMenuAction() && page->GetElementById("mission-confirm")->IsVisible(true),
                "Abandon must display a confirmation before leaving");
            if (argc > 1) capture((std::string(argv[1])+"-mission-confirm.ppm").c_str(),pixels(1280,720),1280,720);
            require(hud.cancelMissionConfirmation(), "Escape must cancel abandon confirmation"); draw();
            require(!hud.cancelMissionConfirmation() && !hud.takeMissionMenuAction(), "Cancelling confirmation must keep the session active");
            click("mission-resume"); require(hud.takeMissionMenuAction() == viewer::MissionMenuAction::Resume, "Resume must return to gameplay");
            click("mission-abandon"); click("mission-cancel");
            require(!hud.takeMissionMenuAction(), "Keep playing must cancel abandonment");
            click("mission-abandon"); click("mission-confirm");
            require(hud.takeMissionMenuAction() == viewer::MissionMenuAction::Abandon && !hud.takeMissionMenuAction(),
                "Confirmed abandonment must be emitted once");
            menuState.missionMode=viewer::MissionMenuMode::Campaign;
            menuState.missionName="Supply run";
            menuState.missionNotice="Retreat sends you to briefing. If everyone retreats, the team retries from the mission start.";
            draw();
            require(page->GetElementById("mission-abandon")->GetInnerRML()=="RETREAT TO BRIEFING","Missing personal retreat");
            click("mission-abandon");
            require(hud.takeMissionMenuAction()==viewer::MissionMenuAction::Abandon,"Retreat did not return to briefing");
            require(!page->GetElementById("mission-save-exit")->IsVisible(true),"Guest can end the campaign session");
            menuState.canSaveAndExit=true;
            draw();
            if (argc>1) capture((std::string(argv[1])+"-host-menu.ppm").c_str(),pixels(1280,720),1280,720);
            click("mission-save-exit"); draw();
            require(!hud.takeMissionMenuAction() && page->GetElementById("mission-confirm")->IsVisible(true) &&
                    page->GetElementById("mission-description")->GetInnerRML().find("All players will be disconnected")!=std::string::npos,
                "The host must be warned before disconnecting everyone");
            if (argc>1) capture((std::string(argv[1])+"-host-confirm.ppm").c_str(),pixels(1280,720),1280,720);
            hud.pointerButton(0,true); hud.pointerButton(0,false); draw();
            require(!hud.takeMissionMenuAction(),"A double-click on the exit button disconnected the team");
            hud.missionMenuKey(viewer::MissionMenuKey::Activate);
            draw();
            require(!hud.takeMissionMenuAction() && !page->GetElementById("mission-confirm")->IsVisible(true),
                "Keep playing must be the default");
            hud.missionMenuKey(viewer::MissionMenuKey::Next);
            hud.missionMenuKey(viewer::MissionMenuKey::Next);
            hud.missionMenuKey(viewer::MissionMenuKey::Activate);
            hud.missionMenuKey(viewer::MissionMenuKey::Next);
            hud.missionMenuKey(viewer::MissionMenuKey::Activate);
            draw();
            require(hud.takeMissionMenuAction()==viewer::MissionMenuAction::SaveAndExit && !hud.takeMissionMenuAction(),
                "Confirmed save and exit must be emitted once");
            menuState.canSaveAndExit=false;
            menuState.missionMode=viewer::MissionMenuMode::Victory;
            menuState.missionDebriefing="All sixteen accounted for. Good work.";
            menuState.missionNotice="Accept victory to return to briefing. Stay in the field and all loot, injuries and deaths still count.";
            draw();
            if (argc>1) capture((std::string(argv[1])+"-victory.ppm").c_str(),pixels(1280,720),1280,720);
            menuState.missionNotice="Returning to briefing in 00:30.";
            draw();
            auto* debrief=page->GetElementById("mission-debriefing");
            require(debrief && debrief->IsVisible(true) && debrief->GetInnerRML()==menuState.missionDebriefing &&
                    page->GetElementById("mission-copy")->GetInnerRML()==menuState.missionNotice,
                "The debriefing and recall countdown must be visible together");
            hud.missionMenuKey(viewer::MissionMenuKey::Activate);
            draw();
            require(hud.takeMissionMenuAction()==viewer::MissionMenuAction::Resume,"Keep playing must be the victory default");
            click("mission-abandon");
            require(hud.takeMissionMenuAction()==viewer::MissionMenuAction::Abandon,"Accept victory was unavailable");
            menuState.missionMode=viewer::MissionMenuMode::Death;
            menuState.missionName="Mara";
            menuState.missionNotice="Mission on hold. Your equipment was left where you fell. Choose another operator to retry.";
            draw();
            require(!page->GetElementById("mission-abandon")->IsVisible(true),"Dead players cannot resume");
            require(page->GetElementById("mission-lost-face")->IsVisible(true),"The loss screen needs the fallen face");
            require(!debrief->IsVisible(true),"A victory debriefing must not appear on the loss screen");
            auto& report=menuState.medical.emplace();
            report.addInjury(viewer::PlayerInjury::impact(viewer::InjuryBodyPart::UpperTorso,viewer::InjuryCause::ZombieStrike,.8));
            report.addInjury(viewer::PlayerInjury::impact(viewer::InjuryBodyPart::LeftHand,viewer::InjuryCause::DogBite,.25));
            draw();
            require(debrief->IsVisible(true) && debrief->GetInnerRML().find("Zombie strike · Upper torso")!=std::string::npos,
                "The loss screen should explain the largest injury in the final medical record");
            menuState.health=.9f;
            auto& rounded=menuState.medical.emplace();
            rounded.addInjury({viewer::InjuryBodyPart::LeftHand,viewer::InjuryType::Cut,.1f});
            draw();
            require(!debrief->IsVisible(true),"Do not report a live snapshot while waiting for the fatal wound");
            rounded.addInjury({viewer::InjuryBodyPart::None,viewer::InjuryType::BloodLoss,.9f});
            require(rounded.health()>0,"The compact wounds should leave a rounding residual");
            menuState.health=0;
            draw();
            require(debrief->IsVisible(true) && debrief->GetInnerRML().find("Blood loss")!=std::string::npos,
                "A fatal server snapshot must show the injury summary even when wounds round down");
            if (argc>1) capture((std::string(argv[1])+"-death.ppm").c_str(),pixels(1280,720),1280,720);
        }
        glDeleteSamplers(1, &sampler); glDeleteTextures(1, &texture); glDeleteTextures(1, &color);
        glDeleteTextures(1, &mapTexture);
        glDeleteBuffers(1, &buffer); glDeleteBuffers(1, &unpack); glDeleteVertexArrays(1, &vao);
        glDeleteFramebuffers(1, &framebuffer); glDeleteFramebuffers(1, &readFramebuffer);
        glDeleteRenderbuffers(1, &renderbuffer);
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
