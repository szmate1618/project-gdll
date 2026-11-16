#include "home_fixtures.hpp"

#include <glm/gtc/constants.hpp>
#include <cmath>
#include <string>
#include <utility>

namespace viewer::home_fixtures {
namespace {
const glm::vec3 walnut{.29f,.18f,.11f}, oak{.50f,.34f,.19f};
const glm::vec3 sage{.39f,.47f,.39f}, cream{.82f,.79f,.67f};
const glm::vec3 ceramic{.87f,.86f,.79f}, metal{.52f,.56f,.55f};
const glm::vec3 darkMetal{.29f,.32f,.31f};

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

// A square-section tap keeps the visual spout and its physical obstruction in
// agreement, including the empty space under its arm.
void faucet(ItemModelConfig& model, float x, float base, float rear, float height, float reach) {
    box(model,"tap_base","steel",{x,base+.01f,rear},{.065f,.02f,.065f},metal,.10f);
    box(model,"tap_stem","steel",{x,base+height*.5f,rear},{.025f,height,.025f},metal,.25f);
    box(model,"tap_arm","steel",{x,base+height,rear+reach*.5f},{.025f,.025f,reach+.025f},metal,.12f);
    box(model,"tap_spout","steel",{x,base+height-.035f,rear+reach},{.025f,.07f,.025f},metal,.08f);
    box(model,"tap_lever","steel",{x+.045f,base+.055f,rear},{.07f,.015f,.025f},darkMetal,.04f);
}
}

Item kitchenSink() {
    ItemModelConfig model; model.massKg = 0;
    box(model,"plinth","wood",{0,.06f,0},{1.12f,.12f,.48f},walnut,3);
    box(model,"left_side","wood",{-.58f,.475f,0},{.04f,.71f,.56f},oak,3);
    box(model,"right_side","wood",{.58f,.475f,0},{.04f,.71f,.56f},oak,3);
    box(model,"bottom","wood",{0,.14f,0},{1.12f,.04f,.56f},oak,2.5f);
    box(model,"back","wood",{0,.475f,-.27f},{1.12f,.71f,.02f},oak,2);
    box(model,"front_apron","wood",{0,.80f,.26f},{1.12f,.06f,.04f},oak,.8f);
    box(model,"left_door","wood",{-.2925f,.445f,.2875f},{.565f,.65f,.035f},sage,3);
    box(model,"right_door","wood",{.2925f,.445f,.2875f},{.565f,.65f,.035f},sage,3);
    box(model,"left_handle","steel",{-.055f,.61f,.325f},{.015f,.13f,.04f},metal,.08f);
    box(model,"right_handle","steel",{.055f,.61f,.325f},{.015f,.13f,.04f},metal,.08f);
    // Four worktop slabs surround the bowl. The right slab is a complete
    // draining/work surface; there is no collider across the basin opening.
    box(model,"counter_left","wood",{-.55f,.865f,0},{.14f,.07f,.64f},cream,1);
    box(model,"counter_right","wood",{.33f,.865f,0},{.58f,.07f,.64f},cream,3.5f);
    box(model,"counter_front","wood",{-.22f,.865f,.255f},{.52f,.07f,.13f},cream,.75f);
    box(model,"counter_back","wood",{-.22f,.865f,-.255f},{.52f,.07f,.13f},cream,.75f);
    box(model,"basin_bottom","steel",{-.22f,.695f,0},{.52f,.03f,.38f},metal,1.2f);
    box(model,"basin_left","steel",{-.465f,.80f,0},{.03f,.20f,.38f},metal,.45f);
    box(model,"basin_right","steel",{.025f,.80f,0},{.03f,.20f,.38f},metal,.45f);
    box(model,"basin_front","steel",{-.22f,.80f,.175f},{.46f,.20f,.03f},metal,.45f);
    box(model,"basin_rear","steel",{-.22f,.80f,-.175f},{.46f,.20f,.03f},metal,.45f);
    box(model,"rim_left","steel",{-.48f,.90f,0},{.025f,.015f,.405f},metal,.12f);
    box(model,"rim_right","steel",{.04f,.90f,0},{.025f,.015f,.405f},metal,.12f);
    box(model,"rim_front","steel",{-.22f,.90f,.19f},{.52f,.015f,.025f},metal,.12f);
    box(model,"rim_rear","steel",{-.22f,.90f,-.19f},{.52f,.015f,.025f},metal,.12f);
    box(model,"drain","steel",{-.22f,.711f,0},{.045f,.002f,.045f},darkMetal,.06f);
    faucet(model,-.22f,.91f,-.255f,.22f,.215f);
    return item("furniture_kitchen_sink","Kitchen sink cabinet",6,6,std::move(model));
}

Item washbasin() {
    ItemModelConfig model; model.massKg = 0;
    box(model,"foot","ceramic",{0,.035f,0},{.30f,.07f,.30f},ceramic,6);
    box(model,"pedestal","ceramic",{0,.375f,-.05f},{.18f,.61f,.18f},ceramic,8);
    box(model,"basin_bottom","ceramic",{0,.69f,0},{.52f,.04f,.40f},ceramic,3);
    box(model,"basin_left","ceramic",{-.245f,.77f,0},{.03f,.14f,.40f},ceramic,1.25f);
    box(model,"basin_right","ceramic",{.245f,.77f,0},{.03f,.14f,.40f},ceramic,1.25f);
    box(model,"basin_front","ceramic",{0,.77f,.185f},{.46f,.14f,.03f},ceramic,1.25f);
    box(model,"basin_rear","ceramic",{0,.77f,-.185f},{.46f,.14f,.03f},ceramic,1.25f);
    box(model,"tap_deck","ceramic",{0,.825f,-.215f},{.52f,.04f,.07f},ceramic,.8f);
    box(model,"rim_left","ceramic",{-.26f,.85f,-.005f},{.025f,.025f,.43f},ceramic,.4f);
    box(model,"rim_right","ceramic",{.26f,.85f,-.005f},{.025f,.025f,.43f},ceramic,.4f);
    box(model,"rim_front","ceramic",{0,.85f,.20f},{.49f,.025f,.025f},ceramic,.4f);
    box(model,"rim_rear","ceramic",{0,.85f,-.20f},{.49f,.025f,.025f},ceramic,.4f);
    box(model,"drain","steel",{0,.711f,0},{.045f,.002f,.045f},darkMetal,.06f);
    faucet(model,0,.86f,-.215f,.18f,.175f);
    return item("furniture_washbasin","Pedestal washbasin",3,6,std::move(model));
}

Item bedsideCabinet() {
    ItemModelConfig model; model.massKg = 0;
    for (const float x : {-.19f,.19f}) for (const float z : {-.14f,.14f})
        box(model,std::string(x < 0 ? "left_" : "right_")+(z < 0 ? "rear_foot" : "front_foot"),
            "wood",{x,.04f,z},{.06f,.08f,.06f},walnut,.15f);
    box(model,"left_side","wood",{-.23f,.315f,0},{.04f,.47f,.38f},walnut,1.1f);
    box(model,"right_side","wood",{.23f,.315f,0},{.04f,.47f,.38f},walnut,1.1f);
    box(model,"bottom","wood",{0,.10f,0},{.42f,.04f,.38f},walnut,.8f);
    box(model,"back","wood",{0,.315f,-.18f},{.42f,.43f,.02f},walnut,.6f);
    box(model,"top","wood",{0,.565f,0},{.52f,.03f,.42f},oak,1.2f);
    box(model,"drawer_front","wood",{0,.455f,.1975f},{.42f,.15f,.035f},oak,.65f);
    box(model,"lower_door","wood",{0,.245f,.1975f},{.42f,.235f,.035f},oak,.9f);
    box(model,"drawer_handle","steel",{0,.455f,.228f},{.10f,.015f,.025f},metal,.05f);
    box(model,"door_knob","steel",{.13f,.255f,.228f},{.025f,.025f,.025f},metal,.03f);
    return item("furniture_bedside_cabinet","Bedside cabinet",3,3,std::move(model));
}

Item radiator() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 paint{.75f,.77f,.70f};
    for (int i = 0; i < 9; ++i)
        box(model,"fin_"+std::to_string(i),"steel",{-.36f+float(i)*.09f,.32f,0},
            {.05f,.50f,.10f},paint,1.1f);
    box(model,"lower_manifold","steel",{0,.08f,-.025f},{.79f,.035f,.035f},paint,.55f);
    box(model,"upper_manifold","steel",{0,.54f,-.025f},{.79f,.035f,.035f},paint,.55f);
    for (const float side : {-1.f,1.f}) {
        const std::string name = side < 0 ? "left_" : "right_";
        box(model,name+"wall_bracket","steel",{side*.25f,.32f,-.075f},{.045f,.40f,.06f},darkMetal,.25f);
        box(model,name+"connection","steel",{side*.4175f,.08f,-.025f},{.065f,.035f,.035f},metal,.15f);
        box(model,name+"inlet","steel",{side*.425f,.04f,-.025f},{.025f,.08f,.03f},metal,.20f);
    }
    box(model,"valve","polymer",{.45f,.12f,-.025f},{.07f,.06f,.055f},ceramic,.12f);
    return item("furniture_radiator","Sectional radiator",3,5,std::move(model));
}

Item wallClock() {
    ItemModelConfig model; model.massKg = 0;
    const glm::vec3 face{.90f,.88f,.78f}, ink{.12f,.14f,.13f};
    box(model,"back","wood",{0,.17f,-.015f},{.32f,.32f,.01f},walnut,.18f);
    box(model,"face","fiber",{0,.17f,0},{.30f,.30f,.02f},face,.08f);
    box(model,"left_frame","wood",{-.16f,.17f,0},{.02f,.34f,.045f},walnut,.08f);
    box(model,"right_frame","wood",{.16f,.17f,0},{.02f,.34f,.045f},walnut,.08f);
    box(model,"bottom_frame","wood",{0,.01f,0},{.30f,.02f,.045f},walnut,.08f);
    box(model,"top_frame","wood",{0,.33f,0},{.30f,.02f,.045f},walnut,.08f);
    for (int i = 0; i < 12; ++i) {
        const float angle = float(i)*glm::pi<float>()/6;
        box(model,"hour_marker_"+std::to_string(i),"polymer",
            {std::sin(angle)*.118f,.17f+std::cos(angle)*.118f,.013f},
            {.009f,.022f,.004f},ink,.001f,glm::angleAxis(-angle,glm::vec3(0,0,1)));
    }
    // Static 10:10 hands are geometry, with no clockwork or texture dependency.
    for (int hand = 0; hand < 2; ++hand) {
        const float angle = (hand ? 1.f : -1.f)*glm::pi<float>()/3;
        const float length = hand ? .105f : .073f;
        box(model,hand ? "minute_hand" : "hour_hand","polymer",
            {std::sin(angle)*length*.5f,.17f+std::cos(angle)*length*.5f,.0215f},
            {hand ? .008f : .012f,length,.005f},ink,.004f,
            glm::angleAxis(-angle,glm::vec3(0,0,1)));
    }
    box(model,"hand_pin","steel",{0,.17f,.027f},{.018f,.018f,.008f},metal,.005f);
    return item("furniture_wall_clock","Wall clock",2,2,std::move(model));
}
}
