#include "household_furniture.hpp"

#include <glm/gtc/constants.hpp>
#include <cmath>
#include <string>
#include <utility>

namespace viewer::household_furniture {
namespace {
const glm::vec3 oak{.50f,.34f,.19f}, walnut{.29f,.18f,.11f};
const glm::vec3 enamel{.83f,.84f,.79f}, enamelLight{.91f,.91f,.85f};
const glm::vec3 charcoal{.16f,.18f,.18f}, metal{.45f,.48f,.47f};
const glm::vec3 glass{.12f,.19f,.21f}, ceramic{.87f,.86f,.79f};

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
    return Item(id,std::move(inventory),{}, {"furniture"});
}

void applianceFeet(ItemModelConfig& model, float x, float z) {
    for (const float side : {-1.f,1.f}) for (const float end : {-1.f,1.f})
        box(model,std::string(side < 0 ? "left_" : "right_")+(end < 0 ? "rear_foot" : "front_foot"),
            "polymer",{side*x,.02f,end*z},{.07f,.04f,.07f},charcoal,.15f);
}
}

Item makeWardrobe() {
    ItemModelConfig model; model.massKg = 0;
    for (const float x : {-.48f,.48f}) for (const float z : {-.23f,.23f})
        box(model,std::string(x < 0 ? "left_" : "right_")+(z < 0 ? "rear_foot" : "front_foot"),
            "wood",{x,.04f,z},{.09f,.08f,.09f},walnut,.5f);
    box(model,"left_side","wood",{-.575f,1.065f,0},{.05f,1.97f,.56f},oak,7);
    box(model,"right_side","wood",{.575f,1.065f,0},{.05f,1.97f,.56f},oak,7);
    box(model,"bottom","wood",{0,.11f,0},{1.10f,.06f,.56f},walnut,4);
    box(model,"top","wood",{0,2.02f,0},{1.20f,.06f,.56f},oak,4);
    box(model,"back","wood",{0,1.065f,-.27f},{1.10f,1.91f,.02f},walnut,4);
    box(model,"divider","wood",{0,1.065f,0},{.03f,1.85f,.54f},oak,4);
    box(model,"left_door","wood",{-.28125f,1.065f,.2875f},{.5475f,1.89f,.035f},oak,6);
    box(model,"right_door","wood",{.28125f,1.065f,.2875f},{.5475f,1.89f,.035f},oak,6);
    box(model,"left_handle","steel",{-.06f,1.20f,.3225f},{.018f,.17f,.035f},metal,.12f);
    box(model,"right_handle","steel",{.06f,1.20f,.3225f},{.018f,.17f,.035f},metal,.12f);
    return item("furniture_wardrobe","Wooden wardrobe",6,11,std::move(model));
}

Item makeRefrigerator() {
    ItemModelConfig model; model.massKg = 0;
    applianceFeet(model,.24f,.24f);
    box(model,"cabinet","steel",{0,.88f,-.025f},{.61f,1.68f,.59f},enamel,38);
    box(model,"top","steel",{0,1.73f,-.015f},{.62f,.02f,.62f},enamelLight,1);
    box(model,"refrigerator_door","steel",{0,.655f,.3025f},{.60f,1.19f,.055f},enamelLight,7);
    box(model,"freezer_door","steel",{0,1.485f,.3025f},{.60f,.43f,.055f},enamelLight,3.5f);
    box(model,"lower_handle","polymer",{-.225f,.98f,.355f},{.035f,.30f,.05f},charcoal,.20f);
    box(model,"upper_handle","polymer",{-.225f,1.485f,.355f},{.035f,.20f,.05f},charcoal,.15f);
    box(model,"toe_grille","polymer",{0,.065f,.285f},{.53f,.05f,.025f},charcoal,.35f);
    return item("furniture_refrigerator","Refrigerator",4,9,std::move(model));
}

Item makeCooker() {
    ItemModelConfig model; model.massKg = 0;
    applianceFeet(model,.235f,.225f);
    box(model,"carcass","steel",{0,.46f,0},{.58f,.84f,.56f},enamel,30);
    box(model,"hob","steel",{0,.885f,0},{.60f,.03f,.62f},enamelLight,4);
    for (const float x : {-.145f,.145f}) for (const float z : {-.145f,.145f}) {
        const auto name = std::string(x < 0 ? "left_" : "right_")+(z < 0 ? "rear_" : "front_");
        box(model,name+"hotplate","steel",{x,.9075f,z},{.19f,.015f,.19f},charcoal,.55f);
        box(model,name+"hotplate_center","steel",{x,.916f,z},{.13f,.002f,.13f},metal,.05f);
    }
    box(model,"oven_door","steel",{0,.405f,.295f},{.52f,.53f,.03f},enamelLight,5);
    box(model,"oven_window","glass",{0,.395f,.314f},{.405f,.34f,.008f},glass,.55f);
    box(model,"oven_handle","steel",{0,.705f,.335f},{.43f,.025f,.04f},charcoal,.30f);
    box(model,"control_panel","steel",{0,.815f,.295f},{.56f,.105f,.03f},enamelLight,1);
    for (int i = 0; i < 4; ++i)
        box(model,"control_"+std::to_string(i),"polymer",{-.195f+float(i)*.13f,.815f,.3275f},
            {.04f,.04f,.035f},charcoal,.05f);
    return item("furniture_cooker","Freestanding cooker",4,5,std::move(model));
}

Item makeWashingMachine() {
    ItemModelConfig model; model.massKg = 0;
    applianceFeet(model,.235f,.225f);
    box(model,"cabinet","steel",{0,.4375f,0},{.59f,.795f,.54f},enamel,58);
    box(model,"top","steel",{0,.8475f,0},{.62f,.025f,.62f},enamelLight,2);
    box(model,"control_panel","polymer",{0,.775f,.285f},{.56f,.10f,.03f},enamelLight,.8f);
    box(model,"detergent_drawer","polymer",{-.145f,.775f,.305f},{.235f,.065f,.01f},metal,.3f);
    box(model,"program_knob","polymer",{.19f,.775f,.3225f},{.055f,.055f,.035f},charcoal,.10f);
    box(model,"window_middle","glass",{0,.425f,.289f},{.32f,.14f,.018f},glass,.45f);
    box(model,"window_upper","glass",{0,.535f,.289f},{.22f,.08f,.018f},glass,.15f);
    box(model,"window_lower","glass",{0,.315f,.289f},{.22f,.08f,.018f},glass,.15f);
    // Tangential box segments form a physical octagonal door ring.
    const float radius = .185f;
    const float length = 2*radius*std::tan(glm::pi<float>()/8)+.008f;
    for (int i = 0; i < 8; ++i) {
        const float angle = float(i)*glm::pi<float>()/4;
        box(model,"door_ring_"+std::to_string(i),"polymer",
            {std::cos(angle)*radius,.425f+std::sin(angle)*radius,.3125f},
            {.03f,length,.045f},enamelLight,.16f,
            glm::angleAxis(angle,glm::vec3(0,0,1)));
    }
    box(model,"door_latch","polymer",{.215f,.425f,.325f},{.045f,.09f,.04f},charcoal,.10f);
    box(model,"toe_panel","steel",{0,.08f,.285f},{.56f,.07f,.03f},enamelLight,.8f);
    return item("furniture_washing_machine","Washing machine",4,5,std::move(model));
}

Item makeToilet() {
    ItemModelConfig model; model.massKg = 0;
    box(model,"foot","ceramic",{0,.03f,.07f},{.30f,.06f,.46f},ceramic,4);
    box(model,"pedestal","ceramic",{0,.16f,-.01f},{.20f,.26f,.26f},ceramic,7);
    box(model,"rear_support","ceramic",{0,.235f,-.24f},{.18f,.47f,.14f},ceramic,6);
    box(model,"bowl_bottom","ceramic",{0,.2775f,.08f},{.34f,.035f,.46f},ceramic,3);
    box(model,"bowl_left","ceramic",{-.1725f,.36f,.08f},{.045f,.13f,.45f},ceramic,2);
    box(model,"bowl_right","ceramic",{.1725f,.36f,.08f},{.045f,.13f,.45f},ceramic,2);
    box(model,"bowl_front","ceramic",{0,.36f,.3275f},{.30f,.13f,.045f},ceramic,2);
    box(model,"bowl_rear","ceramic",{0,.36f,-.1675f},{.30f,.13f,.045f},ceramic,2);
    const glm::vec3 seat{.94f,.93f,.86f};
    box(model,"seat_left","polymer",{-.185f,.445f,.08f},{.05f,.035f,.49f},seat,.35f);
    box(model,"seat_right","polymer",{.185f,.445f,.08f},{.05f,.035f,.49f},seat,.35f);
    box(model,"seat_front","polymer",{0,.445f,.33f},{.32f,.035f,.05f},seat,.30f);
    box(model,"seat_rear","polymer",{0,.445f,-.17f},{.32f,.035f,.05f},seat,.30f);
    box(model,"cistern","ceramic",{0,.61f,-.28f},{.38f,.38f,.19f},ceramic,9);
    box(model,"cistern_lid","ceramic",{0,.8175f,-.28f},{.41f,.035f,.22f},seat,2);
    box(model,"flush_button","steel",{0,.84f,-.28f},{.055f,.01f,.035f},metal,.05f);
    return item("furniture_toilet","Toilet",3,5,std::move(model));
}

Item makeShelvingUnit() {
    ItemModelConfig model; model.massKg = 0;
    for (const float x : {-.47f,.47f}) for (const float z : {-.17f,.17f}) {
        const auto name = std::string(x < 0 ? "left_" : "right_")+(z < 0 ? "rear_" : "front_");
        box(model,name+"foot","wood",{x,.035f,z},{.10f,.07f,.10f},walnut,.35f);
        box(model,name+"post","wood",{x,.935f,z},{.05f,1.73f,.05f},oak,1.25f);
    }
    constexpr const char* names[]{"shelf_lower","shelf_middle","shelf_upper","shelf_top"};
    constexpr float heights[]{.175f,.675f,1.175f,1.775f};
    for (int i = 0; i < 4; ++i)
        box(model,names[i],"wood",{0,heights[i],0},{.90f,.05f,.36f},oak,1.8f);
    const float diagonal = std::sqrt(1.45f*1.45f+.85f*.85f);
    const float angle = std::atan2(.85f,1.45f);
    for (const float direction : {-1.f,1.f})
        box(model,direction < 0 ? "back_brace_left" : "back_brace_right","wood",
            {0,.95f,-.185f},{.035f,diagonal,.025f},walnut,.65f,
            glm::angleAxis(direction*angle,glm::vec3(0,0,1)));
    return item("furniture_shelving_unit","Freestanding shelving unit",6,9,std::move(model));
}
}
