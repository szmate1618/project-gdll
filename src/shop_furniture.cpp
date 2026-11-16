#include "shop_furniture.hpp"

#include <glm/gtc/constants.hpp>
#include <array>
#include <string>
#include <utility>

namespace viewer::shop_furniture {
namespace {
const glm::vec3 ivory{.76f,.78f,.71f}, lightIvory{.88f,.89f,.82f};
const glm::vec3 teal{.31f,.45f,.42f}, charcoal{.14f,.18f,.18f};
const glm::vec3 steel{.43f,.49f,.48f}, ochre{.73f,.49f,.23f};
const glm::vec3 cardboard{.56f,.40f,.24f}, tape{.72f,.59f,.38f};

void box(ItemModelConfig& model,std::string name,const char* material,
         glm::vec3 center,glm::vec3 size,glm::vec3 color,float mass,
         glm::quat rotation={1,0,0,0}) {
    ItemModelPart part;
    part.name=std::move(name); part.material=material;
    part.center=center; part.size=size; part.color=color;
    part.massKg=mass; part.rotation=rotation;
    model.parts.push_back(std::move(part)); model.massKg+=mass;
}

Item item(const char* id,const char* name,int width,int height,ItemModelConfig model) {
    ItemInventoryConfig inventory;
    inventory.name=name; inventory.type="equipment";
    inventory.width=width; inventory.height=height;
    inventory.model=std::move(model);
    return Item(id,std::move(inventory),{}, {"furniture"});
}

constexpr std::array<const char*,4> shelfNames{{"lower","middle","upper","top"}};
}

Item shelf() {
    ItemModelConfig model; model.massKg=0;
    box(model,"base","steel",{0,.055f,0},{1.20f,.11f,.42f},ivory,8);
    box(model,"back","steel",{0,.95f,-.1925f},{1.16f,1.68f,.025f},ivory,5);
    for (const float side:{-1.f,1.f})
        box(model,side<0 ? "left_upright" : "right_upright","steel",
            {side*.58f,.955f,-.17f},{.04f,1.69f,.05f},teal,1.4f);
    constexpr std::array<float,4> heights{{.18f,.65f,1.12f,1.59f}};
    for (std::size_t i=0;i<heights.size();++i) {
        const auto name=std::string("shelf_")+shelfNames[i];
        box(model,name,"steel",{0,heights[i]-.015f,0},{1.16f,.03f,.38f},lightIvory,2);
        box(model,name+"_price_rail","polymer",{0,heights[i]-.005f,.1975f},
            {1.16f,.03f,.015f},teal,.12f);
    }
    box(model,"header","steel",{0,1.775f,-.17f},{1.20f,.05f,.08f},teal,1.2f);
    box(model,"header_strip","polymer",{0,1.775f,-.125f},{1.08f,.025f,.01f},ochre,.10f);
    return item("furniture_shop_shelf","Retail wall shelf",6,10,std::move(model));
}

Item gondola() {
    ItemModelConfig model; model.massKg=0;
    box(model,"base","steel",{0,.055f,0},{1.25f,.11f,.80f},ivory,12);
    box(model,"spine","steel",{0,.805f,0},{1.17f,1.39f,.035f},ivory,7);
    for (const float side:{-1.f,1.f})
        box(model,side<0 ? "left_upright" : "right_upright","steel",
            {side*.6025f,.805f,0},{.045f,1.39f,.06f},teal,1.5f);
    constexpr std::array<float,4> heights{{.16f,.56f,.96f,1.36f}};
    for (const float side:{-1.f,1.f}) for (std::size_t i=0;i<heights.size();++i) {
        const auto name=std::string(side<0 ? "back_shelf_" : "front_shelf_")+shelfNames[i];
        box(model,name,"steel",{0,heights[i]-.015f,side*.205f},
            {1.17f,.03f,.37f},lightIvory,1.5f);
        box(model,name+"_price_rail","polymer",{0,heights[i]+.0025f,side*.3925f},
            {1.17f,.035f,.015f},teal,.12f);
    }
    box(model,"header","steel",{0,1.48f,0},{1.25f,.04f,.09f},teal,1.3f);
    return item("furniture_shop_gondola","Double-sided retail shelf",7,8,std::move(model));
}

Item checkoutCounter() {
    ItemModelConfig model; model.massKg=0;
    box(model,"plinth","wood",{0,.04f,-.015f},{1.42f,.08f,.62f},charcoal,9);
    box(model,"left_side","wood",{-.69f,.48f,-.005f},{.04f,.80f,.60f},ivory,2.5f);
    box(model,"right_side","wood",{.69f,.48f,-.005f},{.04f,.80f,.60f},ivory,2.5f);
    box(model,"front","wood",{0,.48f,.285f},{1.42f,.80f,.04f},ivory,5);
    box(model,"register_divider","wood",{.33f,.48f,-.005f},{.04f,.80f,.60f},ivory,2);
    box(model,"lower_shelf","wood",{0,.115f,0},{1.34f,.05f,.56f},ivory,2.5f);
    box(model,"register_cabinet","wood",{.51f,.49f,-.10f},{.32f,.66f,.37f},teal,6);
    box(model,"cashier_drawer","wood",{.51f,.56f,-.295f},{.30f,.20f,.025f},ivory,.8f);
    box(model,"drawer_handle","steel",{.51f,.57f,-.32f},{.12f,.018f,.025f},steel,.06f);
    box(model,"countertop","wood",{0,.915f,0},{1.50f,.07f,.70f},lightIvory,7);
    box(model,"conveyor","polymer",{-.24f,.956f,0},{1.02f,.012f,.60f},charcoal,2.3f);
    for (const float side:{-1.f,1.f})
        box(model,side<0 ? "conveyor_rear_trim" : "conveyor_front_trim","steel",
            {-.24f,.961f,side*.32f},{1.05f,.022f,.025f},steel,.20f);
    box(model,"register_top","wood",{.525f,.9625f,0},{.40f,.025f,.68f},teal,1.2f);
    box(model,"front_band","polymer",{0,.725f,.31f},{1.35f,.095f,.01f},teal,.35f);
    box(model,"front_badge","polymer",{-.47f,.53f,.31f},{.115f,.115f,.012f},ochre,.06f);
    return item("furniture_checkout_counter","Shop checkout counter",8,6,std::move(model));
}

Item cashRegister() {
    ItemModelConfig model; model.massKg=0;
    box(model,"base","steel",{0,.03f,0},{.30f,.06f,.32f},charcoal,1.5f);
    box(model,"drawer","steel",{0,.105f,0},{.28f,.09f,.27f},ivory,1.2f);
    box(model,"drawer_front","polymer",{0,.106f,.146f},{.27f,.055f,.018f},teal,.15f);
    box(model,"drawer_lock","steel",{.105f,.106f,.156f},{.013f,.013f,.002f},steel,.015f);
    const auto tilt=glm::angleAxis(glm::radians(12.f),glm::vec3(1,0,0));
    const glm::vec3 keypad(0,.18f,.035f);
    box(model,"keypad","polymer",keypad,{.25f,.018f,.18f},charcoal,.3f,tilt);
    for (int row=0;row<3;++row) for (int column=0;column<4;++column) {
        const auto position=keypad+tilt*glm::vec3((float(column)-1.5f)*.053f,.015f,(float(row)-1)*.047f);
        const auto color=column==3 ? teal : lightIvory;
        box(model,"key_"+std::to_string(row)+"_"+std::to_string(column),"polymer",position,
            {.041f,.012f,.034f},color,.008f,tilt);
    }
    box(model,"display_stem","polymer",{0,.255f,-.1125f},{.035f,.13f,.035f},charcoal,.18f);
    box(model,"display_frame","polymer",{0,.285f,-.1125f},{.22f,.105f,.045f},charcoal,.24f);
    box(model,"display_face","polymer",{0,.285f,-.0875f},{.1875f,.073f,.005f},{.25f,.40f,.34f},.04f);
    box(model,"display_line_long","polymer",{-.015f,.296f,-.084f},{.135f,.006f,.002f},lightIvory,.003f);
    box(model,"display_line_short","polymer",{.030f,.277f,-.084f},{.045f,.006f,.002f},lightIvory,.002f);
    return item("furniture_cash_register","Cash register",2,2,std::move(model));
}

Item refrigerator() {
    ItemModelConfig model; model.massKg=0;
    box(model,"compressor","steel",{0,.14f,0},{.90f,.28f,.65f},ivory,28);
    box(model,"left_side","steel",{-.4275f,1.08f,0},{.045f,1.60f,.65f},ivory,3.7f);
    box(model,"right_side","steel",{.4275f,1.08f,0},{.045f,1.60f,.65f},ivory,3.7f);
    box(model,"back","steel",{0,1.08f,-.3025f},{.81f,1.60f,.045f},charcoal,8);
    box(model,"canopy","steel",{0,1.88f,0},{.90f,.04f,.65f},teal,3);
    constexpr std::array<float,4> heights{{.32f,.73f,1.14f,1.55f}};
    for (std::size_t i=0;i<heights.size();++i) {
        const auto name=std::string("shelf_")+shelfNames[i];
        box(model,name,"steel",{0,heights[i]-.0125f,.035f},{.80f,.025f,.52f},lightIvory,1.4f);
        box(model,name+"_price_rail","polymer",{0,heights[i]+.003f,.30f},
            {.80f,.03f,.015f},teal,.10f);
        for (const float side:{-1.f,1.f})
            box(model,name+(side<0 ? "_left_bracket" : "_right_bracket"),"steel",
                {side*.395f,heights[i]-.04f,0},{.025f,.035f,.56f},steel,.10f);
    }
    box(model,"header","polymer",{0,1.80f,.315f},{.81f,.12f,.02f},teal,.45f);
    box(model,"light_strip","polymer",{0,1.851f,.18f},{.80f,.012f,.05f},lightIvory,.05f);
    box(model,"grille","polymer",{0,.16f,.321f},{.79f,.15f,.008f},charcoal,.35f);
    for (int i=0;i<3;++i)
        box(model,"grille_bar_"+std::to_string(i),"steel",{0,.12f+float(i)*.04f,.323f},
            {.71f,.007f,.002f},steel,.03f);
    return item("furniture_shop_refrigerator","Open-front shop refrigerator",5,10,std::move(model));
}

Item stockCarton() {
    ItemModelConfig model; model.massKg=0;
    box(model,"carton","fiber",{0,.125f,0},{.36f,.25f,.25f},cardboard,3.2f);
    for (const float side:{-1.f,1.f}) {
        box(model,side<0 ? "left_lid" : "right_lid","fiber",{side*.0895f,.251f,0},
            {.179f,.002f,.25f},cardboard,.08f);
        box(model,side<0 ? "rear_tape" : "front_tape","fiber",{0,.13f,side*.1275f},
            {.055f,.25f,.005f},tape,.03f);
    }
    box(model,"top_tape","fiber",{0,.255f,0},{.055f,.01f,.25f},tape,.03f);
    box(model,"shipping_label","fiber",{.085f,.14f,.129f},{.095f,.075f,.002f},lightIvory,.02f);
    box(model,"label_line","fiber",{.085f,.145f,.12975f},{.065f,.007f,.0005f},charcoal,.002f);
    return item("furniture_stock_carton","Stock carton",2,2,std::move(model));
}

Item productPacket() {
    ItemModelConfig model; model.massKg=0;
    box(model,"packet","fiber",{0,.10f,0},{.12f,.20f,.071f},teal,.24f);
    box(model,"front_label","fiber",{0,.1125f,.03675f},{.102f,.125f,.0015f},lightIvory,.025f);
    box(model,"rear_label","fiber",{0,.11f,-.03675f},{.095f,.115f,.0015f},lightIvory,.015f);
    box(model,"color_band","fiber",{0,.04f,.037f},{.102f,.025f,.001f},ochre,.01f);
    box(model,"label_mark","fiber",{0,.14f,.037f},{.065f,.016f,.001f},teal,.01f);
    return item("furniture_product_packet","Packaged shop goods",1,2,std::move(model));
}
}
