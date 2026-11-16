#include "home_decor.hpp"

#include <glm/gtc/constants.hpp>
#include <utility>

namespace viewer::home_decor {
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

Item tableLamp() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 brass{.48f,.40f,.23f}, linen{.78f,.72f,.57f};
    box(model,"base","ceramic",{0,.011f,0},{.18f,.022f,.15f},{.32f,.39f,.32f},.90f);
    box(model,"stem","steel",{0,.127f,0},{.024f,.21f,.024f},brass,.12f);
    box(model,"socket","steel",{0,.2375f,0},{.035f,.025f,.035f},brass,.06f);
    box(model,"bulb","glass",{0,.2675f,0},{.035f,.035f,.035f},{.86f,.83f,.67f},.03f);
    box(model,"shade_left","fiber",{-.105f,.31f,0},{.01f,.16f,.18f},linen,.06f);
    box(model,"shade_right","fiber",{.105f,.31f,0},{.01f,.16f,.18f},linen,.06f);
    box(model,"shade_front","fiber",{0,.31f,.085f},{.20f,.16f,.01f},linen,.06f);
    box(model,"shade_back","fiber",{0,.31f,-.085f},{.20f,.16f,.01f},linen,.06f);
    box(model,"shade_top","fiber",{0,.394f,0},{.22f,.008f,.18f},linen,.04f);
    return item("furniture_table_lamp","Table lamp",2,2,std::move(model));
}

Item television() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 housing{.23f,.24f,.22f}, bezel{.13f,.14f,.13f}, dark{.065f,.07f,.065f};
    box(model,"base","polymer",{0,.02f,0},{.42f,.04f,.28f},housing,.8f);
    box(model,"neck","polymer",{0,.05f,0},{.28f,.02f,.20f},housing,.3f);
    box(model,"rear_housing","polymer",{0,.27f,-.02f},{.60f,.42f,.36f},housing,18);
    box(model,"screen","glass",{-.035f,.28f,.165f},{.43f,.31f,.014f},{.035f,.05f,.055f},2);
    box(model,"bezel_left","polymer",{-.28f,.28f,.172f},{.04f,.39f,.025f},bezel,.15f);
    box(model,"bezel_right","polymer",{.21f,.28f,.172f},{.035f,.39f,.025f},bezel,.15f);
    box(model,"bezel_top","polymer",{-.035f,.455f,.172f},{.49f,.04f,.025f},bezel,.15f);
    box(model,"bezel_bottom","polymer",{-.035f,.105f,.172f},{.49f,.04f,.025f},bezel,.15f);
    box(model,"control_panel","polymer",{.252f,.28f,.174f},{.075f,.35f,.034f},bezel,.15f);
    box(model,"power_button","polymer",{.252f,.15f,.20f},{.026f,.024f,.018f},dark,.03f);
    box(model,"tuning_knob","polymer",{.252f,.39f,.20f},{.032f,.032f,.018f},dark,.03f);
    for (int vent = 0; vent < 4; ++vent)
        box(model,"speaker_slot_"+std::to_string(vent),"polymer",
            {.252f,.235f+float(vent)*.025f,.193f},{.052f,.006f,.004f},dark,.0075f);
    return item("furniture_television","Old CRT television",3,3,std::move(model));
}

Item rug() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 cream{.68f,.61f,.47f}, rust{.52f,.32f,.24f}, green{.28f,.38f,.36f};
    box(model,"woven_base","fiber",{0,.006f,0},{1.60f,.012f,2.20f},{.39f,.35f,.29f},2.2f);
    // The pattern is only two millimetres above the backing. Every stripe is
    // also a physical box, keeping the complete rug below ordinary step height.
    box(model,"border_left","fiber",{-.73f,.013f,0},{.055f,.002f,2.08f},cream,.05f);
    box(model,"border_right","fiber",{.73f,.013f,0},{.055f,.002f,2.08f},cream,.05f);
    box(model,"border_front","fiber",{0,.013f,1.03f},{1.405f,.002f,.055f},cream,.05f);
    box(model,"border_back","fiber",{0,.013f,-1.03f},{1.405f,.002f,.055f},cream,.05f);
    box(model,"stripe_front","fiber",{0,.013f,.62f},{1.24f,.002f,.10f},rust,.04f);
    // Leave space around the diamond so differently colored top faces never
    // overlap in the same plane.
    box(model,"stripe_middle_left","fiber",{-.3775f,.013f,0},{.485f,.002f,.10f},green,.02f);
    box(model,"stripe_middle_right","fiber",{.3775f,.013f,0},{.485f,.002f,.10f},green,.02f);
    box(model,"stripe_back","fiber",{0,.013f,-.62f},{1.24f,.002f,.10f},rust,.04f);
    box(model,"center_diamond","fiber",{0,.013f,0},{.19f,.002f,.19f},cream,.025f,
        glm::angleAxis(glm::quarter_pi<float>(),glm::vec3(0,1,0)));
    return item("furniture_rug","Patterned rug",8,11,std::move(model));
}

Item laundryBasket() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 frame{.67f,.63f,.48f}, slat{.61f,.58f,.45f};
    box(model,"bottom","polymer",{0,.01f,0},{.42f,.02f,.33f},{.56f,.54f,.42f},.25f);
    for (const float x : {-.204f,.204f}) for (const float z : {-.159f,.159f}) {
        const auto name = std::string(x < 0 ? "left_" : "right_")+(z < 0 ? "back_post" : "front_post");
        box(model,name,"polymer",{x,.205f,z},{.022f,.37f,.022f},frame,.045f);
    }
    box(model,"rim_front","polymer",{0,.39f,.159f},{.43f,.025f,.022f},frame,.04f);
    box(model,"rim_back","polymer",{0,.39f,-.159f},{.43f,.025f,.022f},frame,.04f);
    box(model,"rim_left","polymer",{-.204f,.39f,0},{.022f,.025f,.296f},frame,.04f);
    box(model,"rim_right","polymer",{.204f,.39f,0},{.022f,.025f,.296f},frame,.04f);
    for (int level = 0; level < 3; ++level) {
        const float y = .10f+float(level)*.09f;
        const auto suffix = std::to_string(level);
        box(model,"front_slat_"+suffix,"polymer",{0,y,.159f},{.388f,.025f,.015f},slat,.025f);
        box(model,"back_slat_"+suffix,"polymer",{0,y,-.159f},{.388f,.025f,.015f},slat,.025f);
        box(model,"left_slat_"+suffix,"polymer",{-.204f,y,0},{.015f,.025f,.296f},slat,.025f);
        box(model,"right_slat_"+suffix,"polymer",{.204f,y,0},{.015f,.025f,.296f},slat,.025f);
    }
    return item("furniture_laundry_basket","Laundry basket",2,2,std::move(model));
}

Item teddyBear() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 brown{.49f,.33f,.20f}, lighter{.57f,.40f,.25f}, cream{.70f,.55f,.35f};
    box(model,"seat","fiber",{0,.0225f,-.015f},{.14f,.045f,.13f},brown,.055f);
    box(model,"body","fiber",{0,.135f,0},{.13f,.16f,.10f},brown,.13f);
    box(model,"belly","fiber",{0,.095f,.025f},{.14f,.105f,.12f},lighter,.055f);
    box(model,"head","fiber",{0,.246f,.005f},{.13f,.105f,.11f},lighter,.065f);
    box(model,"left_ear","fiber",{-.068f,.296f,-.005f},{.045f,.045f,.04f},brown,.005f);
    box(model,"right_ear","fiber",{.068f,.296f,-.005f},{.045f,.045f,.04f},brown,.005f);
    box(model,"left_arm","fiber",{-.09f,.145f,.012f},{.055f,.135f,.06f},brown,.02f,
        glm::angleAxis(-.30f,glm::vec3(0,0,1)));
    box(model,"right_arm","fiber",{.09f,.145f,.012f},{.055f,.135f,.06f},brown,.02f,
        glm::angleAxis(.30f,glm::vec3(0,0,1)));
    box(model,"left_foot","fiber",{-.055f,.025f,.065f},{.075f,.05f,.11f},lighter,.025f);
    box(model,"right_foot","fiber",{.055f,.025f,.065f},{.075f,.05f,.11f},lighter,.025f);
    box(model,"muzzle","fiber",{0,.229f,.068f},{.065f,.045f,.030f},cream,.012f);
    box(model,"nose","fiber",{0,.237f,.087f},{.019f,.014f,.010f},{.16f,.12f,.08f},.001f);
    box(model,"left_eye","polymer",{-.032f,.265f,.062f},{.010f,.012f,.006f},{.10f,.09f,.07f},.0005f);
    box(model,"right_eye","polymer",{.032f,.265f,.062f},{.010f,.012f,.006f},{.10f,.09f,.07f},.0005f);
    return item("furniture_teddy_bear","Teddy bear",2,2,std::move(model));
}
}
