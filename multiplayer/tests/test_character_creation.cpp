#include "client/character_creation.hpp"
#include "renderer.hpp"
#include "resources.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width = 640, height = 480;
std::vector<unsigned char> pixels() {
    std::vector<unsigned char> image(width * height * 3);
    glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,image.data());
    return image;
}
void save(const std::filesystem::path& path, const std::vector<unsigned char>& image) {
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = height-1; y >= 0; --y)
        file.write(reinterpret_cast<const char*>(image.data() + y * width * 3), width * 3);
    if (!file) throw std::runtime_error("Cannot save character preview capture");
}
void check(const std::filesystem::path& capture) {
    const auto root = std::filesystem::path("character-creation-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto profile = root / "character.json";
    multiplayer::CharacterCreation creation(profile);
    const auto libraryId=creation.library().libraryId();
    for (int i=0;i<8;++i) {
        creation.randomCharacter();
        if (creation.name().empty() || !creation.dirty() || !creation.selectedId().empty() ||
            !creation.library().characters().empty() || creation.faceIndex()>=creation.faces().size())
            throw std::runtime_error("Random drafts must use a real face and stay unsaved");
    }
    if (libraryId.empty() || multiplayer::CharacterLibrary(profile).libraryId()!=libraryId)
        throw std::runtime_error("Character library identity changed on reopen");
    creation.newCharacter();
    const auto draw = [&](glm::vec2 pointer, bool paint = false, bool orbit = false) {
        glClearColor(.045f,.065f,.085f,1); glClearDepth(1); glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        creation.draw({0,0,width,height}, pointer, paint, orbit);
    };
    draw({-1,-1}); const auto before = pixels();
    if (!capture.empty()) save(capture.string() + "-before.ppm", before);
    if (!creation.showingModel()) throw std::runtime_error("Expected the embedded model in a new draft");
    for (int x = 0; x < width; ++x) for (int y : {0, height-1}) {
        const auto i = (y * width + x) * 3;
        if (!std::equal(before.begin(), before.begin()+3, before.begin()+i))
            throw std::runtime_error("The preview clips the character's head or feet");
    }
    draw({.5f,.78f}, true); // Empty space between the shins, inside the old box.
    draw({.605f,.51f}, true); // Glove beside the hip.
    if (creation.dirty()) throw std::runtime_error("A gap or a covered hand received paint");
    draw({.5f,.36f});
    if (pixels() == before || creation.dirty()) throw std::runtime_error("Hover must show the brush without painting");
    if (!capture.empty()) save(capture.string() + "-hover.ppm", pixels());
    creation.setName("GPU survivor");
    draw({.5f,.55f}, true);
    draw({-1,-1}); const auto painted = pixels();
    constexpr int cursorY = int(height * .45f); // GL reads from the bottom.
    std::size_t changed = 0;
    for (std::size_t i = 0; i < before.size(); i += 3) {
        if (before[i] == painted[i] && before[i+1] == painted[i+1] && before[i+2] == painted[i+2]) continue;
        ++changed;
        // The inner thigh and the far side of the other leg used to share UVs.
        if (std::abs(int(i / 3 % width) - width / 2) > 16 || std::abs(int(i / 3 / width) - cursorY) > 16)
            throw std::runtime_error("The brush also painted a distant body part");
    }
    if (changed < 30) throw std::runtime_error("Camera-through-cursor painting did not change the player");
    const auto cursorPixel = (cursorY * width + width/2) * 3;
    if (std::equal(before.begin() + cursorPixel, before.begin() + cursorPixel + 3, painted.begin() + cursorPixel))
        throw std::runtime_error("Paint appeared away from the cursor's visible surface");
    draw({-1,-1}, true);
    if (pixels() != painted) throw std::runtime_error("Painting outside the preview changed the player");
    if (!capture.empty()) save(capture.string() + "-painted.ppm", painted);
    if (!creation.save()) throw std::runtime_error("Painted character failed to save");
    {
        multiplayer::CharacterCreation restored(profile);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        restored.draw({0,0,width,height}, {-1,-1}, false, false);
        if (pixels() != painted) throw std::runtime_error("Saved character did not restore the rendered paint and icon");
    }
    creation.toggleView();
    draw({-1,-1}); const auto box = pixels();
    if (box == painted || creation.dirty()) throw std::runtime_error("The box must be an alternate view of the same draft");
    draw({.5f,.48f}, true); draw({-1,-1});
    if (pixels() == box || !creation.dirty()) throw std::runtime_error("Box painting stopped working");
    creation.toggleView();
    draw({-1,-1});
    if (pixels() == painted) throw std::runtime_error("The model did not pick up a box stroke");
    creation.discardChanges();
    draw({-1,-1});
    if (pixels() != painted) throw std::runtime_error("Discard did not restore the model after switching views");
    // Two distant samples of one fast drag must leave a continuous stroke.
    draw({.46f,.34f}, true); draw({.54f,.34f}, true); draw({-1,-1});
    const auto stroke = pixels();
    for (int x = int(.46f * width); x < int(.54f * width); ++x) {
        const auto i = (int(.66f * height) * width + x) * 3;
        if (stroke[i] <= stroke[i+1]) throw std::runtime_error("Gap in a drag across the chest");
    }
    if (!capture.empty()) save(capture.string() + "-stroke.ppm", stroke);
    creation.discardChanges();
    creation.setClothesTab(true);
    creation.remove(viewer::ClothingSlot::Hands);
    if (!creation.save()) throw std::runtime_error("Unable to save empty outfit");
    draw({-1,-1});
    const auto bare = pixels();
    for (const auto& style : viewer::clothingStyles) {
        creation.tryOn(style);
        draw({.5f,.5f}, true);
        draw({-1,-1});
        const auto worn = pixels();
        if (worn == bare || creation.dirty()) throw std::runtime_error("Invalid try-on for " + std::string(style.id));
        for (int channel = 0; channel < style.channels(); ++channel) {
            creation.recolor(style.slot, channel, viewer::dye(0xff00ff));
            draw({-1,-1});
            if (pixels() == worn) {
                // Some hat brims and glove grips are primarily visible from behind.
                creation.rotate(3.14f);
                draw({-1,-1}); const auto dyed = pixels();
                creation.restoreDyes(style.slot);
                draw({-1,-1});
                if (pixels() == dyed) throw std::runtime_error("Invisible dye on " + std::string(style.id) + " " + std::string(style.parts[channel]));
                creation.rotate(-3.14f);
            } else creation.restoreDyes(style.slot);
        }
        creation.cancelPreview();
        if (creation.dirty()) throw std::runtime_error("A trial color changed the saved outfit");
    }
    creation.tryOn(*viewer::clothingStyle("summit"));
    creation.equip();
    creation.setClothesTab(false);
    creation.toggleClothes();
    draw({-1,-1});
    if (pixels() != bare) throw std::runtime_error("Hiding clothes must expose the same painted skin");
    creation.toggleClothes();
    creation.undo();
    draw({-1,-1});
    if (pixels() != bare || creation.dirty()) throw std::runtime_error("Undo did not restore the clean, empty outfit");
    creation.setEraser(true);
    draw({.5f,.55f}, true); draw({-1,-1});
    if (pixels() == bare) throw std::runtime_error("Erasing a painted patch had no effect");
    creation.undo();
    draw({-1,-1});
    if (pixels() != bare) throw std::runtime_error("Undo did not restore erased paint");
    std::filesystem::remove_all(root);
    draw({.5f,.5f}, true, true); draw({.8f,.5f}, true, true);
    draw({-1,-1});
    if (pixels() == bare || creation.dirty()) throw std::runtime_error("Orbit must rotate the model without painting");
    if (!capture.empty()) save(capture.string() + "-rotated.ppm", pixels());
    viewer::Renderer::checkErrors("Character creation preview and painting");
    std::cout << "Character model, box, face (" << creation.faceName() << "), painting, reload and orbit passed\n";
}
}
int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3); glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width,height,"Character creation regression",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << '\n';
        check(argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path{});
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
