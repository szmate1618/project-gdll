#include "collision_world.hpp"
#include "crop_cover.hpp"
#include "crop_layer.hpp"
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
    world.setCropCover(makeCropCover(std::move(maize)));
    require(world.perceptionLineOfSight({4,1,2},{4,1,8}) && samples==0,
            "A ray outside the field must not plant rows");
    require(!world.perceptionLineOfSight({4,.5f,-9},{4,.5f,1}),"Opaque stalks must block");
    const int planted = samples;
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

void terrainAndOpenings(const Masks& masks) {
    for (auto crop : {Crop::Maize,Crop::Reedbed,Crop::Wheat,Crop::Hedge}) {
        auto layout = field(crop,masks.solid);
        layout.ground = [](glm::dvec2 p) { return float(5+.25*p.x); };
        auto& cell = layout.fields.front().cells.front();
        cell.full = false;
        cell.footprint.holes = {{{2,2},{2,6},{6,6},{6,2},{2,2}}};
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
    terrainAndOpenings(masks);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
