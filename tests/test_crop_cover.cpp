#include "collision_world.hpp"
#include "crop_cover.hpp"
#include "crop_layer.hpp"
#include "undergrowth.hpp"
#include "zombie_attack.hpp"
#include "zombie_layer.hpp"
#include "zombie_perception.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Masks {
    std::filesystem::path directory = std::filesystem::temp_directory_path() /
        ("crop-sight-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::path solid = directory/"solid.png", gaps = directory/"gaps.png";

    Masks() {
        std::filesystem::create_directories(directory);
        std::vector<unsigned char> pixels(4*4*4,255);
        require(stbi_write_png(solid.u8string().c_str(),4,4,4,pixels.data(),16),"Cannot write solid mask");
        // Upper half just below the alpha cutoff, lower half just above.
        for (int i=0; i<16; ++i) pixels[4*i+3] = i<8 ? 89 : 90;
        require(stbi_write_png(gaps.u8string().c_str(),4,4,4,pixels.data(),16),"Cannot write cutout mask");
    }
    ~Masks() { std::error_code ignored; std::filesystem::remove_all(directory,ignored); }
};

CropLayout field(Crop crop, const std::filesystem::path& mask) {
    CropLayout layout;
    layout.ground = [](glm::dvec2) { return 0.f; };
    layout.masks[std::size_t(crop)] = mask;
    auto& patch = layout.fields.emplace_back();
    patch.crop = crop;
    auto& cell = patch.cells.emplace_back();
    cell.grid = {0,0};
    cell.full = true;
    cell.footprint.exterior = {{0,0},{8,0},{8,8},{0,8},{0,0}};
    return layout;
}

void rowSight(const Masks& masks) {
    CollisionWorld world(Model{});
    ZombieInstance zombie;
    zombie.restRoot[3] = {4,0,-9,1};
    const ZombiePlayer player{{4,0,1}};
    std::size_t rays = 0;
    for (auto crop : {Crop::Maize,Crop::Sunflower,Crop::Reedbed}) {
        world.setCropCover(makeCropCover(field(crop,masks.solid)));
        require(sampleZombieSight(zombie,player,world,rays)==ZombieSight::none,
                "Tall plants must hide all three body points across the rows");
        require(world.perceptionLineOfSight({4,3,-9},{4,3,1}),"Rays above the tallest plant must pass");
        require(world.lineOfSight({4,1,-9},{4,1,1}) && world.contacts({4,0,-4},.3f,1.8f).empty(),
                "Sight cover must leave weapons and movement unchanged");
    }
    world.setCropCover(makeCropCover(field(Crop::Wheat,masks.solid)));
    require(sampleZombieSight(zombie,player,world,rays)==ZombieSight::partial,
            "Wheat hides the player's feet but leaves the head visible");
    require(!world.perceptionLineOfSight({-1,.4f,-4},{9,.4f,-4}),"Low wheat needs its closed base");

    auto maize = field(Crop::Maize,masks.gaps);
    int samples = 0;
    maize.ground = [&](glm::dvec2) { ++samples; return 0.f; };
    UndergrowthIndex undergrowth;
    setCropGameplay(std::move(maize),undergrowth,&world);
    std::vector<std::size_t> scratch;
    require(!undergrowth.contact({{4,0,2}},{{4,0,3}},scratch).touched && samples==0,
            "Walking outside a field must not plant rows");
    require(world.perceptionLineOfSight({4,1,2},{4,1,8}) && samples==0,
            "A ray outside the field must not plant rows");
    require(!world.perceptionLineOfSight({4,.5f,-9},{4,.5f,1}),"Opaque stalks must block");
    const int planted = samples;
    require(undergrowth.contact({{4,0,0}},{{4,0,-1}},scratch).touched && samples==planted,
            "Foot traffic and sight must reuse terrain samples");
    require(!undergrowth.contact({{3.95f,0,-.8f}},{{4.05f,0,-.8f}},scratch).touched,
            "A player fitting between maize rows must stay quiet");
    require(world.perceptionLineOfSight({4,1.8f,1},{4,1.8f,-9}) && planted>0 && samples==planted,
            "The reverse ray must pass through transparent leaves and reuse the cell");
    require(world.perceptionLineOfSight({-1,.5f,-4},{9,.5f,-4}),
            "Looking along an aisle must not hit a distant wall or an unbroken field volume");

    zombie.restRoot[3] = {4,0,-1,1};
    const ZombiePlayer close{{4,0,0}};
    require(canZombieAttack(zombie,close,world,rays),"Visible head should allow attack through a gap");
    world.setCropCover(makeCropCover(field(Crop::Maize,masks.solid)));
    require(!canZombieAttack(zombie,close,world,rays),"Opaque leaves must block attack eligibility");
    world.setCropCover(nullptr);
    require(canZombieAttack(zombie,close,world,rays),"Disabling cover must restore clear sight");
}

void movement(const Masks& masks) {
    std::vector<std::size_t> scratch;
    for (auto crop : {Crop::Maize,Crop::Sunflower,Crop::Reedbed,Crop::Wheat,Crop::Hedge,Crop::Scrub}) {
        auto layout = field(crop,masks.directory/"missing.png");
        auto& patch = layout.fields.front();
        if (crop==Crop::Scrub) {
            patch.cells.clear();
            patch.shrubs.push_back({{4,0,-4},.5f,1.4f,1.2f});
        }
        UndergrowthIndex index;
        setCropGameplay(std::move(layout),index,nullptr); // Replica must not decode alpha masks.
        const auto crossed = index.contact({{4,0,-2}},{{4,0,-6}},scratch);
        require(crossed.touched && !crossed.dry && crossed.distance>.05f && crossed.distance<=4,
                "A swept player must brush mapped foliage once");
        require(!index.contact({{4,3,-2}},{{4,3,-6}},scratch).touched &&
                !index.contact({{4,-3,-2}},{{4,-3,-6}},scratch).touched,
                "Movement above the leaves or below the roots must be silent");
        for (const bool running : {false,true}) {
            UndergrowthEmitter emitter;
            bool heard = false;
            UndergrowthMotion before{{4,0,-2}};
            before.running = running;
            for (int step=0; step<20; ++step) {
                auto after = before;
                after.feet.z -= .2f;
                if (auto event = emitter.update(.05f,before,after,index)) {
                    require(event->noise.kind==NoiseEvent::Kind::rustle &&
                            event->noise.decibels==(running ? 52 : 45),
                            "Mapped foliage must use leafy bush noise levels");
                    heard = true;
                }
                before = after;
            }
            require(heard,"Moving through plants failed to trigger a rustle");
        }
    }

    TreeLayer trees;
    auto& model = trees.assets.emplace_back().model;
    model.boundsMin = {-2,0,-2};
    model.boundsMax = {2,1,2};
    trees.instances.emplace_back().undergrowth = UndergrowthKind::dry;
    UndergrowthIndex mixed(trees);
    setCropGameplay(field(Crop::Hedge,masks.solid),mixed,nullptr);
    const auto brush = mixed.contact({{.1f,0,-.2f}},{{.1f,0,-.6f}},scratch);
    require(brush.dry && std::abs(brush.distance-.4f)<.001f,
            "Overlapping hedge and dry shrub must preserve dry sound and count distance once");
}

void terrainAndOpenings(const Masks& masks) {
    for (auto crop : {Crop::Maize,Crop::Reedbed,Crop::Wheat,Crop::Hedge}) {
        auto layout = field(crop,masks.solid);
        layout.ground = [](glm::dvec2 p) { return float(5+.25*p.x); };
        auto& cell = layout.fields.front().cells.front();
        cell.full = false;
        cell.footprint.holes = {{{2,2},{2,6},{6,6},{6,2},{2,2}}};
        UndergrowthIndex index;
        setCropGameplay(layout,index,nullptr);
        std::vector<std::size_t> scratch;
        require(!index.contact({{4,6,-3}},{{4,6,-5}},scratch).touched &&
                index.contact({{7,6.75f,-3}},{{7,6.75f,-5}},scratch).touched,
                "Rustling must follow the slope and respect cleared paths");
        const auto cover = makeCropCover(std::move(layout));
        require(!cover->blocksSight({4,6.4f,-3},{4,6.4f,-5}),"A hole must stay open");
        require(cover->blocksSight({7,7.15f,-9},{7,7.15f,1}),"A slope must lift the cover with the ground");
        require(!cover->blocksSight({7,4,-9},{7,4,1}),"Elevated plants must not block below their roots");
        if (crop==Crop::Hedge || crop==Crop::Wheat) {
            require(cover->blocksSight({7,10,-4},{7,6.8f,-4}),"Vertical sight must intersect the canopy");
            require(!cover->blocksSight({4,10,-4},{4,6.1f,-4}),"Canopy must preserve holes");
        }
    }
    const auto hedge = makeCropCover(field(Crop::Hedge,masks.gaps));
    require(hedge->blocksSight({4,1,-9},{4,1,1}),"A hedge must have a dense core");
    require(!hedge->blocksSight({4,1.65f,-9},{4,1.65f,1}),"Hedge fringe must respect leaf gaps");
    const auto solid = makeCropCover(field(Crop::Hedge,masks.solid));
    require(solid->blocksSight({4,1.65f,-9},{4,1.65f,1}),"Opaque hedge fringe lost its height");
    require(!solid->blocksSight({4,1.65f,-9},{4,1.65f,-8}),"Endpoint contact must not count");
}
} // namespace

int main() try {
    const Masks masks;
    rowSight(masks);
    movement(masks);
    terrainAndOpenings(masks);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
