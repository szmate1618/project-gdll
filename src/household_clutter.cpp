#include "household_clutter.hpp"

#include <glm/gtc/constants.hpp>
#include <cmath>
#include <utility>

namespace viewer::household_clutter {
namespace {
void box(ItemModelConfig& model, std::string name, const char* material,
         glm::vec3 center, glm::vec3 size, glm::vec3 color, float mass,
         glm::quat rotation = {1,0,0,0}) {
    ItemModelPart part;
    part.name = std::move(name); part.material = material;
    part.center = center; part.size = size; part.color = color;
    part.massKg = mass; part.rotation = rotation;
    model.parts.push_back(std::move(part)); model.massKg += mass;
}

Item item(const char* id, const char* name, int width, int height, ItemModelConfig model) {
    ItemInventoryConfig inventory;
    inventory.name = name; inventory.type = "equipment";
    inventory.width = width; inventory.height = height;
    inventory.model = std::move(model);
    return Item(id,std::move(inventory),{}, {"furniture","household"});
}
}

Item mug() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 ceramic{.25f,.43f,.51f}, interior{.68f,.73f,.71f};
    box(model,"base","ceramic",{0,.004f,0},{.082f,.008f,.082f},interior,.07f);
    box(model,"left_wall","ceramic",{-.037f,.054f,0},{.008f,.092f,.082f},ceramic,.045f);
    box(model,"right_wall","ceramic",{.037f,.054f,0},{.008f,.092f,.082f},ceramic,.045f);
    box(model,"front_wall","ceramic",{0,.054f,.037f},{.066f,.092f,.008f},ceramic,.045f);
    box(model,"back_wall","ceramic",{0,.054f,-.037f},{.066f,.092f,.008f},ceramic,.045f);
    box(model,"handle_top","ceramic",{.055f,.082f,0},{.040f,.012f,.014f},ceramic,.025f);
    box(model,"handle_bottom","ceramic",{.055f,.025f,0},{.040f,.012f,.014f},ceramic,.025f);
    box(model,"handle_grip","ceramic",{.074f,.054f,0},{.012f,.070f,.014f},ceramic,.03f);
    return item("furniture_mug","Ceramic mug",1,1,std::move(model));
}

Item plate() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 ceramic{.82f,.81f,.72f}, rim{.31f,.47f,.53f};
    box(model,"base_center","ceramic",{0,.004f,0},{.14f,.008f,.14f},ceramic,.07f);
    // Overlapping radial boxes fill the bottom beneath an eight-sided rim.
    // Both the recessed dish and its raised edge remain real solid primitives.
    for (int side = 0; side < 8; ++side) {
        const float angle = glm::two_pi<float>()*float(side)/8;
        const auto rotation = glm::angleAxis(angle,glm::vec3(0,1,0));
        const glm::vec3 radial(std::sin(angle),0,std::cos(angle));
        box(model,"base_panel_"+std::to_string(side),"ceramic",radial*.0675f+glm::vec3(0,.004f,0),
            {.100f,.008f,.095f},ceramic,.01375f,rotation);
        box(model,"rim_"+std::to_string(side),"ceramic",radial*.113f+glm::vec3(0,.0155f,0),
            {.100f,.015f,.012f},rim,.0075f,rotation);
    }
    return item("furniture_plate","Dinner plate",2,2,std::move(model));
}

Item pottedPlant() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 terracotta{.56f,.31f,.20f}, lip{.64f,.37f,.24f};
    const glm::vec3 green{.24f,.39f,.21f}, lightGreen{.32f,.46f,.25f};
    box(model,"pot_base","ceramic",{0,.0075f,0},{.15f,.015f,.15f},terracotta,.12f);
    box(model,"pot_left","ceramic",{-.075f,.08f,0},{.012f,.145f,.15f},terracotta,.12f);
    box(model,"pot_right","ceramic",{.075f,.08f,0},{.012f,.145f,.15f},terracotta,.12f);
    box(model,"pot_front","ceramic",{0,.08f,.075f},{.15f,.145f,.012f},terracotta,.12f);
    box(model,"pot_back","ceramic",{0,.08f,-.075f},{.15f,.145f,.012f},terracotta,.12f);
    box(model,"rim_left","ceramic",{-.08f,.16f,0},{.014f,.025f,.174f},lip,.025f);
    box(model,"rim_right","ceramic",{.08f,.16f,0},{.014f,.025f,.174f},lip,.025f);
    box(model,"rim_front","ceramic",{0,.16f,.08f},{.146f,.025f,.014f},lip,.025f);
    box(model,"rim_back","ceramic",{0,.16f,-.08f},{.146f,.025f,.014f},lip,.025f);
    box(model,"soil","soil",{0,.145f,0},{.142f,.020f,.142f},{.22f,.16f,.10f},.70f);
    box(model,"stem","wood",{0,.25f,0},{.014f,.22f,.014f},{.27f,.34f,.16f},.012f);
    box(model,"leaf_left","fiber",{-.054f,.25f,0},{.14f,.015f,.055f},green,.007f,
        glm::angleAxis(-.50f,glm::vec3(0,0,1)));
    box(model,"leaf_right","fiber",{.054f,.29f,0},{.14f,.015f,.055f},lightGreen,.007f,
        glm::angleAxis(.50f,glm::vec3(0,0,1)));
    box(model,"leaf_back","fiber",{0,.32f,-.05f},{.055f,.015f,.14f},green,.007f,
        glm::angleAxis(.50f,glm::vec3(1,0,0)));
    box(model,"leaf_front","fiber",{0,.355f,.045f},{.055f,.015f,.14f},lightGreen,.007f,
        glm::angleAxis(-.60f,glm::vec3(1,0,0)));
    return item("furniture_potted_plant","Potted houseplant",1,2,std::move(model));
}

Item familyPhotograph() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 walnut{.31f,.20f,.13f};
    box(model,"backing","wood",{0,.11f,0},{.164f,.204f,.008f},walnut,.03f);
    box(model,"frame_left","wood",{-.083f,.11f,.008f},{.014f,.22f,.024f},walnut,.02f);
    box(model,"frame_right","wood",{.083f,.11f,.008f},{.014f,.22f,.024f},walnut,.02f);
    box(model,"frame_top","wood",{0,.213f,.008f},{.152f,.014f,.024f},walnut,.015f);
    box(model,"frame_bottom","wood",{0,.007f,.008f},{.152f,.014f,.024f},walnut,.015f);
    box(model,"picture","paper",{0,.11f,.009f},{.150f,.190f,.004f},{.62f,.70f,.70f},.005f);
    // A small family portrait uses raised colored rectangles, sharing the
    // frame's box-only geometry instead of introducing a texture or decal.
    box(model,"left_person","paper",{-.037f,.084f,.012f},{.041f,.075f,.002f},{.32f,.40f,.51f},.001f);
    box(model,"left_head","paper",{-.037f,.140f,.012f},{.026f,.031f,.002f},{.69f,.50f,.35f},.001f);
    box(model,"right_person","paper",{.037f,.086f,.012f},{.047f,.079f,.002f},{.47f,.29f,.26f},.001f);
    box(model,"right_head","paper",{.037f,.145f,.012f},{.027f,.032f,.002f},{.78f,.60f,.44f},.001f);
    box(model,"child_person","paper",{.001f,.063f,.014f},{.032f,.051f,.002f},{.58f,.52f,.26f},.001f);
    box(model,"child_head","paper",{.001f,.101f,.014f},{.023f,.026f,.002f},{.75f,.55f,.38f},.001f);
    box(model,"rear_support","wood",{0,.065f,-.045f},{.025f,.14f,.012f},walnut,.025f,
        glm::angleAxis(.55f,glm::vec3(1,0,0)));
    box(model,"rear_foot","wood",{0,.005f,-.085f},{.045f,.010f,.035f},walnut,.01f);
    return item("furniture_family_photograph","Framed family photograph",1,2,std::move(model));
}

Item slipper() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 upper{.43f,.24f,.22f}, sole{.17f,.15f,.14f};
    box(model,"sole","rubber",{0,.008f,0},{.105f,.016f,.265f},sole,.09f);
    box(model,"footbed","fiber",{0,.019f,0},{.091f,.006f,.248f},{.60f,.49f,.36f},.025f);
    box(model,"toe_cover","fiber",{0,.062f,.075f},{.10f,.020f,.115f},upper,.055f);
    box(model,"toe_left","fiber",{-.045f,.037f,.075f},{.012f,.030f,.115f},upper,.015f);
    box(model,"toe_right","fiber",{.045f,.037f,.075f},{.012f,.030f,.115f},upper,.015f);
    box(model,"toe_front","fiber",{0,.0375f,.126f},{.10f,.031f,.014f},upper,.015f);
    return item("furniture_slipper","House slipper",1,2,std::move(model));
}
}
