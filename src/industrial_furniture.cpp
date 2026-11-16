#include "industrial_furniture.hpp"

#include <array>
#include <string>
#include <utility>

namespace viewer::industrial_furniture {
namespace {
const glm::vec3 blue{.20f,.32f,.39f}, lightBlue{.31f,.46f,.53f};
const glm::vec3 red{.57f,.23f,.17f}, darkRed{.39f,.16f,.12f};
const glm::vec3 steel{.47f,.51f,.49f}, charcoal{.13f,.16f,.16f};
const glm::vec3 timber{.59f,.43f,.27f}, lightTimber{.70f,.55f,.36f};
const glm::vec3 orange{.73f,.42f,.17f}, label{.83f,.82f,.69f};

void box(ItemModelConfig& model,std::string name,const char* material,
         glm::vec3 center,glm::vec3 size,glm::vec3 color,float mass) {
    ItemModelPart part;
    part.name=std::move(name); part.material=material;
    part.center=center; part.size=size; part.color=color; part.massKg=mass;
    model.parts.push_back(std::move(part)); model.massKg+=mass;
}

Item item(const char* id,const char* name,int width,int height,ItemModelConfig model) {
    ItemInventoryConfig inventory;
    inventory.name=name; inventory.type="equipment";
    inventory.width=width; inventory.height=height; inventory.model=std::move(model);
    return Item(id,std::move(inventory),{}, {"furniture"});
}
}

Item workbench() {
    ItemModelConfig model; model.massKg=0;
    box(model,"worktop","wood",{0,.865f,0},{1.80f,.07f,.70f},lightTimber,17);
    box(model,"front_apron","steel",{0,.79f,.285f},{1.64f,.08f,.04f},blue,2.5f);
    box(model,"rear_apron","steel",{0,.79f,-.285f},{1.64f,.08f,.04f},blue,2.5f);
    for (const float side:{-1.f,1.f}) {
        const auto prefix=std::string(side<0 ? "left_" : "right_");
        box(model,prefix+"apron","steel",{side*.78f,.79f,0},{.04f,.08f,.54f},blue,.9f);
        for (const float end:{-1.f,1.f}) {
            const auto name=prefix+(end<0 ? "rear_" : "front_");
            box(model,name+"leg","steel",{side*.78f,.425f,end*.25f},{.07f,.81f,.07f},blue,1.5f);
            box(model,name+"foot","polymer",{side*.78f,.01f,end*.25f},{.09f,.02f,.09f},charcoal,.06f);
        }
    }
    box(model,"lower_shelf","wood",{0,.21f,0},{1.49f,.04f,.48f},timber,5);
    box(model,"lower_front_rail","steel",{0,.175f,.235f},{1.56f,.03f,.04f},blue,.7f);
    box(model,"lower_rear_rail","steel",{0,.175f,-.235f},{1.56f,.03f,.04f},blue,.7f);
    return item("furniture_workbench","Workshop workbench",9,5,std::move(model));
}

Item toolCabinet() {
    ItemModelConfig model; model.massKg=0;
    for (const float side:{-1.f,1.f}) for (const float end:{-1.f,1.f})
        box(model,std::string(side<0 ? "left_" : "right_")+(end<0 ? "rear_foot" : "front_foot"),
            "polymer",{side*.32f,.025f,end*.18f},{.09f,.05f,.09f},charcoal,.10f);
    box(model,"base","steel",{0,.055f,0},{.80f,.03f,.50f},darkRed,3);
    box(model,"left_side","steel",{-.385f,.52f,0},{.03f,.90f,.50f},red,2.5f);
    box(model,"right_side","steel",{.385f,.52f,0},{.03f,.90f,.50f},red,2.5f);
    box(model,"back","steel",{0,.52f,-.235f},{.74f,.90f,.03f},darkRed,3.5f);
    box(model,"cabinet_top","steel",{0,.985f,0},{.80f,.03f,.50f},steel,4);
    // Separate drawer fronts leave their seams visible without a textured face.
    for (int row=0;row<5;++row) {
        const float y=.16f+float(row)*.17f;
        const auto prefix=std::string("drawer_")+std::to_string(row);
        box(model,prefix+"_body","steel",{0,y,-.005f},{.72f,.145f,.43f},darkRed,2.3f);
        box(model,prefix+"_front","steel",{0,y,.2325f},{.73f,.15f,.025f},red,.65f);
        box(model,prefix+"_handle","steel",{0,y+.035f,.265f},{.34f,.025f,.03f},steel,.09f);
    }
    box(model,"lock","steel",{.325f,.93f,.246f},{.02f,.02f,.008f},charcoal,.02f);
    return item("furniture_tool_cabinet","Freestanding tool cabinet",4,6,std::move(model));
}

Item toolbox() {
    ItemModelConfig model; model.massKg=0;
    box(model,"body","steel",{0,.095f,0},{.45f,.19f,.25f},red,3.5f);
    box(model,"lid","steel",{0,.2025f,0},{.45f,.025f,.25f},darkRed,.7f);
    for (const float side:{-1.f,1.f}) {
        const auto prefix=std::string(side<0 ? "left_" : "right_");
        box(model,prefix+"handle_mount","steel",{side*.08f,.2275f,0},{.015f,.03f,.022f},steel,.025f);
        box(model,prefix+"clasp","steel",{side*.14f,.165f,.121f},{.025f,.06f,.008f},steel,.025f);
    }
    box(model,"handle","polymer",{0,.2425f,0},{.175f,.015f,.028f},charcoal,.07f);
    return item("furniture_toolbox","Portable toolbox",3,2,std::move(model));
}

Item palletRack() {
    ItemModelConfig model; model.massKg=0;
    for (const float side:{-1.f,1.f}) for (const float end:{-1.f,1.f}) {
        const auto prefix=std::string(side<0 ? "left_" : "right_")+(end<0 ? "rear_" : "front_");
        box(model,prefix+"upright","steel",{side*1.065f,1.20f,end*.515f},{.07f,2.40f,.07f},blue,5);
        // Foot plates stay within the rack footprint so a row has predictable gaps.
        box(model,prefix+"foot","steel",{side*1.05f,.0125f,end*.50f},{.10f,.025f,.10f},steel,.25f);
    }
    constexpr std::array<const char*,3> names{{"lower","middle","upper"}};
    constexpr std::array<float,3> heights{{.20f,.98f,1.76f}};
    for (std::size_t level=0;level<heights.size();++level) {
        const auto prefix=std::string("shelf_")+names[level];
        box(model,prefix,"wood",{0,heights[level],0},{2.04f,.06f,.96f},timber,13);
        for (const float end:{-1.f,1.f})
            box(model,prefix+(end<0 ? "_rear_beam" : "_front_beam"),"steel",
                {0,heights[level]-.02f,end*.50f},{2.13f,.10f,.06f},orange,2.2f);
    }
    for (const float side:{-1.f,1.f}) for (int level=0;level<3;++level)
        box(model,std::string(side<0 ? "left_" : "right_")+"tie_"+std::to_string(level),"steel",
            {side*1.065f,.35f+float(level)*.89f,0},{.045f,.035f,1.03f},blue,.6f);
    return item("furniture_pallet_rack","Warehouse pallet rack",11,12,std::move(model));
}

Item woodenPallet() {
    ItemModelConfig model; model.massKg=0;
    // Three runners support the top boards, preserving the two fork channels.
    for (int runner=0;runner<3;++runner) {
        const auto suffix=std::to_string(runner);
        const float x=(float(runner)-1)*.50f;
        box(model,"runner_"+suffix,"wood",{x,.061f,0},{.10f,.122f,.80f},timber,3.0f);
    }
    box(model,"pallet_deck","wood",{0,.133f,0},{1.20f,.022f,.40f},lightTimber,3.0f);
    for (const float end:{-1.f,1.f})
        box(model,end<0 ? "rear_deck" : "front_deck","wood",{0,.133f,end*.32f},
            {1.20f,.022f,.16f},lightTimber,1.2f);
    return item("furniture_wooden_pallet","Wooden pallet",6,4,std::move(model));
}

Item partsBin() {
    ItemModelConfig model; model.massKg=0;
    box(model,"base","polymer",{0,.0125f,0},{.30f,.025f,.40f},blue,.40f);
    box(model,"left_side","polymer",{-.138f,.1025f,0},{.024f,.155f,.40f},lightBlue,.17f);
    box(model,"right_side","polymer",{.138f,.1025f,0},{.024f,.155f,.40f},lightBlue,.17f);
    box(model,"back","polymer",{0,.1025f,-.188f},{.252f,.155f,.024f},lightBlue,.11f);
    box(model,"front","polymer",{0,.0625f,.188f},{.252f,.075f,.024f},blue,.06f);
    box(model,"label","fiber",{0,.065f,.199f},{.13f,.045f,.002f},label,.005f);
    return item("furniture_parts_bin","Open parts bin",2,2,std::move(model));
}

Item shippingCrate() {
    ItemModelConfig model; model.massKg=0;
    box(model,"box","wood",{0,.35f,0},{.76f,.66f,.61f},timber,16);
    box(model,"bottom","wood",{0,.01f,0},{.80f,.02f,.65f},lightTimber,1.5f);
    box(model,"lid","wood",{0,.69f,0},{.80f,.02f,.65f},lightTimber,1.5f);
    for (const float side:{-1.f,1.f}) for (const float end:{-1.f,1.f})
        box(model,std::string(side<0 ? "left_" : "right_")+(end<0 ? "rear_batten" : "front_batten"),
            "wood",{side*.39f,.35f,end*.3075f},{.02f,.66f,.035f},lightTimber,.25f);
    for (const float end:{-1.f,1.f}) {
        const auto prefix=std::string(end<0 ? "rear_" : "front_");
        for (const float side:{-1.f,1.f})
            box(model,prefix+(side<0 ? "left_batten" : "right_batten"),"wood",
                {side*.25f,.35f,end*.315f},{.06f,.66f,.02f},lightTimber,.3f);
        box(model,prefix+"shipping_label","fiber",{0,.41f,end*.3075f},{.17f,.13f,.005f},label,.01f);
    }
    return item("furniture_shipping_crate","Wooden shipping crate",4,4,std::move(model));
}

Item handTruck() {
    ItemModelConfig model; model.massKg=0;
    box(model,"toe_plate","steel",{0,.02f,.03f},{.45f,.04f,.44f},orange,3.2f);
    box(model,"axle","steel",{0,.10f,-.16f},{.45f,.035f,.035f},steel,.5f);
    for (const float side:{-1.f,1.f}) {
        const auto prefix=std::string(side<0 ? "left_" : "right_");
        // These are deliberately solid box wheels, matching their visible
        // primitive silhouette and contact shape rather than hidden cylinders.
        box(model,prefix+"wheel","polymer",{side*.20f,.10f,-.16f},{.10f,.20f,.18f},charcoal,.7f);
        box(model,prefix+"wheel_hub","steel",{side*.246f,.10f,-.16f},{.008f,.07f,.08f},steel,.07f);
        box(model,prefix+"upright","steel",{side*.17f,.65f,-.17f},{.04f,1.10f,.04f},orange,1.0f);
        box(model,prefix+"grip","polymer",{side*.19f,1.16f,-.17f},{.08f,.04f,.10f},charcoal,.06f);
    }
    box(model,"handle_bar","steel",{0,1.17f,-.17f},{.40f,.06f,.04f},orange,.5f);
    box(model,"lower_crossbar","steel",{0,.30f,-.17f},{.34f,.04f,.04f},orange,.4f);
    box(model,"upper_crossbar","steel",{0,.72f,-.17f},{.34f,.04f,.04f},orange,.4f);
    return item("furniture_hand_truck","Hand truck",3,6,std::move(model));
}
}
