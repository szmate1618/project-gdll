#include "inventory/item_config.hpp"
#include "inventory/item_model_config.hpp"
#include "item_model_geometry.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool close(float a, float b) { return std::abs(a-b) < 1e-6f; }
void closedGeometry(const viewer::Model& model, const viewer::ItemModelConfig& config) {
    require(model.primitives.size() == config.parts.size() && model.draws.size() == config.parts.size(),
        "Each authored part must retain a separate named draw");
    for (std::size_t index = 0; index < model.primitives.size(); ++index) {
        const auto& primitive = model.primitives[index];
        require(model.draws[index].name == config.parts[index].name, "An authored part name was lost");
        using Point = std::array<float, 3>;
        using Edge = std::pair<Point, Point>;
        std::map<Edge, std::pair<int, int>> edges;
        double volume = 0;
        for (std::size_t triangle = 0; triangle < primitive.indices.size(); triangle += 3) {
            const auto& a = primitive.vertices.at(primitive.indices[triangle]);
            const auto& b = primitive.vertices.at(primitive.indices[triangle + 1]);
            const auto& c = primitive.vertices.at(primitive.indices[triangle + 2]);
            const auto cross = glm::cross(b.position-a.position, c.position-a.position);
            require(glm::dot(cross, (a.position+b.position+c.position)/3.f-config.parts[index].center) > 0,
                "A part triangle has inward or degenerate winding");
            require(glm::dot(glm::normalize(cross), a.normal) > .999f && close(glm::length(a.normal),1),
                "A part normal is invalid or disagrees with its triangle");
            volume += glm::dot(glm::dvec3(a.position), glm::cross(glm::dvec3(b.position),glm::dvec3(c.position))) / 6;
            const std::array<glm::vec3,3> points{a.position,b.position,c.position};
            for (std::size_t side=0; side<3; ++side) {
                const auto first=points[side], second=points[(side+1)%3];
                Point from{first.x,first.y,first.z}, to{second.x,second.y,second.z};
                const int direction=from<to ? 1 : -1;
                if (to<from) std::swap(from,to);
                auto& edge=edges[{from,to}]; ++edge.first; edge.second+=direction;
            }
        }
        require(volume>0,"An item part has no outward closed volume");
        for (const auto& [edge, counts] : edges) {
            (void)edge;
            require(counts.first==2 && counts.second==0,"Item model contains an open or inconsistently wound edge");
        }
        for (const auto& vertex : primitive.vertices)
            require(glm::all(glm::greaterThanEqual(vertex.position,model.boundsMin-glm::vec3(1e-7f))) &&
                glm::all(glm::lessThanEqual(vertex.position,model.boundsMax+glm::vec3(1e-7f))),
                "Item model bounds exclude a rendered vertex");
    }
}
void invalidModels() {
    const auto directory=std::filesystem::current_path()/
        ("item-model-fixture-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::filesystem::remove_all(path); } } cleanup{directory};
    const auto file=directory/"item.inventory.toml";
    { std::ofstream output(file); output<<"[model]\nmass_kg=0.8\n"; }
    const auto massOnly=viewer::loadItemModelConfig(file);
    require(massOnly.massKg==.8f && massOnly.parts.empty(),
        "A mass-only descriptor must retain its mass and the generic rendering path");
    for (const auto* fields : {"", "mass_kg=0", "mass_kg=-1", "mass_kg=nan", "mass_kg='heavy'",
                              "mass_kg=0.8\nparts=[]", "mass_kg=0.8\nparts='body'"}) {
        { std::ofstream output(file); output<<"[model]\n"<<fields<<'\n'; }
        bool rejected=false;
        try { (void)viewer::loadItemModelConfig(file); }
        catch (const std::runtime_error&) { rejected=true; }
        require(rejected,"An invalid mass-only descriptor or explicitly invalid parts were accepted");
    }
    const std::string valid=R"([model]
mass_kg=0.2
[[model.parts]]
name="body"
shape="box"
material="wood"
center=[0,0,0]
size=[0.1,0.2,0.3]
color=[0.4,0.3,0.2]
)";
    for (const auto& [before,after] : std::array<std::pair<std::string,std::string>,8>{{
        {"mass_kg=0.2","mass_kg=nan"}, {"mass_kg=0.2","mass_kg=0"},
        {"shape=\"box\"","shape=\"sphere\""}, {"size=[0.1,0.2,0.3]","size=[0.1,0,0.3]"},
        {"center=[0,0,0]","center=[0,inf,0]"}, {"color=[0.4,0.3,0.2]","color=[2,0.3,0.2]"},
        {"shape=\"box\"","shape=\"frustum\"\ntop_size=[0.2,-0.1]"},
        {"[[model.parts]]","parts=[]\n[[unused]]"}}}) {
        auto text=valid;
        text.replace(text.find(before),before.size(),after);
        { std::ofstream output(file); output<<text; }
        bool rejected=false;
        try { (void)viewer::loadItemModelConfig(file); }
        catch (const std::runtime_error& error) {
            rejected=true;
            require(std::string(error.what()).find(file.string())!=std::string::npos,"Model validation error omitted its input path");
        }
        require(rejected,"Invalid item geometry was accepted");
    }
    for (const auto* field : {"blade_edges=[]", "blade_edges=[[0,0,0],[0,0.1,0]]",
            "blade_edges=[[[0,0,0],[0,0,0]]]", "blade_edges=[[[0,0,0],[0,0.11,0]]]",
            "blade_edges=[[[0,0,0],[0,nan,0]]]", "thrust_point=[0,0]", "thrust_point=[0.06,0,0]",
            "thrust_point=[0,inf,0]"}) {
        { std::ofstream output(file); output<<valid<<field<<"\n"; }
        bool rejected=false;
        try { (void)viewer::loadItemModelConfig(file); }
        catch (const std::runtime_error&) { rejected=true; }
        require(rejected,"Invalid blade or thrust geometry was accepted");
    }
    auto authored=valid;
    authored.insert(authored.find("name=\"body\"")+std::string("name=\"body\"").size(),"\nmass_kg=0.2");
    { std::ofstream output(file); output<<authored; }
    require(viewer::loadItemModelConfig(file).parts[0].massKg==.2f,
        "An explicitly authored part mass must reach the physical model");
    for (const auto* mass : {"0", "-0.1", "nan", "inf", "'heavy'", "0.1"}) {
        auto text=authored;
        const auto field=text.find("mass_kg=0.2",text.find("[[model.parts]]"));
        text.replace(field,std::string("mass_kg=0.2").size(),std::string("mass_kg=")+mass);
        { std::ofstream output(file); output<<text; }
        bool rejected=false;
        try { (void)viewer::loadItemModelConfig(file); }
        catch (const std::runtime_error&) { rejected=true; }
        require(rejected,"Invalid or mismatched per-part masses were accepted");
    }
    auto unweighted=valid.substr(valid.find("[[model.parts]]"));
    unweighted.replace(unweighted.find("body"),4,"second");
    { std::ofstream output(file); output<<authored<<unweighted; }
    bool partialRejected=false;
    try { (void)viewer::loadItemModelConfig(file); }
    catch (const std::runtime_error&) { partialRejected=true; }
    require(partialRejected,"An incomplete mixture of authored and inferred part masses must be rejected");
}
} // namespace

int main() {
    try {
        const std::filesystem::path items=std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/items";
        for (const auto* id : {"duct_tape","wire_spool","nail","broom","reference_axe","arming_sword","cleaver","knife",
                              "screwdriver","hammer","paring_knife","utility_knife","hunting_knife","machete",
                              "rolling_pin","chopping_board","furniture_slat","wooden_spoon","hardback_book",
                              "metal_ruler","wrench","metal_spatula","plastic_dustpan","baking_tray","twine_spool"}) {
            const auto item=viewer::loadItem(items,id);
            const auto& config=item.inventory().model;
            require(!config.parts.empty() && config.massKg>0,"An authored item model was not loaded");
            const std::string tool(id);
            for (const auto& part:config.parts) {
                const bool blade=std::find(part.tags.begin(),part.tags.end(),"blade")!=part.tags.end();
                const bool longBlade=tool=="arming_sword" || tool=="machete" || tool=="hunting_knife";
                const bool knife=tool=="knife" || tool=="paring_knife" || tool=="utility_knife";
                const bool cutting=(longBlade && (part.name=="blade" || part.name=="point")) ||
                    (knife && part.name=="blade") || (tool=="cleaver" && part.name=="edge");
                require(blade==cutting,"Only the catalog's actual cutting components should carry blade tags");
                const bool axeEdge=tool=="reference_axe" && part.name=="head";
                const bool pointed=(longBlade && part.name=="point") || (knife && part.name=="blade");
                const std::size_t edgeCount=tool=="arming_sword" && cutting ? 2 : (cutting || axeEdge ? 1 : 0);
                require(part.bladeEdges.size()==edgeCount && part.thrustPoint.has_value()==pointed,
                    "Each cutting side needs a line and only a sharpened tip should have a thrust point");
                if (pointed) require(*part.thrustPoint==glm::vec3(0,part.size.y*.5f,0),
                    "Thrust points must sit at the centre of the terminal face");
                for (const auto& edge:part.bladeEdges) {
                    if (tool=="cleaver") {
                        require(edge[0]==glm::vec3(-.1f,.0125f,0) && edge[1]==glm::vec3(.1f,.0125f,0),
                            "The rotated cleaver bevel must cut across its full thin side");
                    } else {
                        require(edge[0].y==-part.size.y*.5f && edge[1].y==part.size.y*.5f &&
                                std::abs(edge[0].x)==part.size.x*.5f && std::abs(edge[1].x)==part.topSize.x*.5f &&
                                edge[0].x*edge[1].x>0 && edge[0].z==0 && edge[1].z==0,
                            "Cutting lines must run the full length and follow the taper of the blade");
                    }
                }
            }
            const auto model=viewer::buildItemModel(config);
            closedGeometry(model,config);
            require(viewer::itemModelGeometryKey(config)==viewer::itemModelGeometryKey(item.renamed("transferred").inventory().model),
                "Renaming a transferred item must retain its model batch");
            auto recolored=config; recolored.parts[0].color.x+=.01f;
            require(viewer::itemModelGeometryKey(config)!=viewer::itemModelGeometryKey(recolored),"Different material colors must not share a GPU model");
            if (std::string(id)=="nail") {
                require(close(model.boundsMax.y-model.boundsMin.y,.1f),"The nail must be ten centimetres long");
                require(config.parts[0].shape==viewer::ItemModelShape::Frustum,"The nail shaft must retain its tapered rectangular frustum");
            }
            if (std::string(id)=="arming_sword") {
                const auto& parts=config.parts;
                require(parts.size()==4 && parts[0].name=="handle" && parts[0].shape==viewer::ItemModelShape::Box &&
                    parts[1].name=="guard" && parts[1].shape==viewer::ItemModelShape::Box &&
                    parts[1].size.x>parts[0].size.x && item.grips().at(0).position==parts[0].center,
                    "The Arming Sword needs a centered handle grip and a wider box crossguard");
                require(parts[2].name=="blade" && parts[2].shape==viewer::ItemModelShape::Frustum &&
                    parts[3].shape==viewer::ItemModelShape::Frustum && parts[3].topSize.x<parts[2].size.x &&
                    close(model.boundsMax.y-model.boundsMin.y,1.02f), "The sword must taper to its full reach");
            }
            if (std::string(id)=="broom") {
                require(close(model.boundsMax.y-model.boundsMin.y,1.3f),"The broom must retain its authored 1.3 metre height");
                int woodenParts=0;
                for (const auto& part:config.parts) if (part.material=="wood") ++woodenParts;
                require(woodenParts==2,"The broom head and handle must retain separate wood-material parts");
                require(config.parts[0].massKg==.12f && config.parts[1].massKg==.11f && config.parts[2].massKg==.40f,
                    "Broom brush, head and handle weights must be authored independently");
            }
        }
        require(viewer::loadItemModelConfig(items/"support_stake.inventory.toml").parts.empty(),
            "Items without model parts must retain their existing rendering path");
        invalidModels();
        std::cout<<"Item model parsing and geometry checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
