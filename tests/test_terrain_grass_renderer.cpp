#include "renderer.hpp"
#include "ground_detail.hpp"
#include "application_paths.hpp"
#include "inventory/item_config.hpp"
#include "item_model_geometry.hpp"
#include "crop_layer.hpp"
#include "file_fingerprint.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int width = 1280, height = 720;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::Primitive plane(float left, float right, int material) {
    viewer::Primitive result;
    result.material = material;
    result.vertices = {
        {{left,0,-6},{0,1,0},{0,0}}, {{right,0,-6},{0,1,0},{1,0}},
        {{right,0,6},{0,1,0},{1,1}}, {{left,0,6},{0,1,0},{0,1}}};
    result.indices = {0,2,1,0,3,2};
    return result;
}

viewer::Model scene() {
    viewer::Model model;
    // Adjacent swatches in the original terrain texture: lush, sparse, red,
    // neutral and blue. The last green panel is a separate, non-terrain prop.
    model.images.push_back({5,1,{70,95,45,255, 91,95,70,255, 125,60,50,255,
                                 95,95,95,255, 50,65,100,255}});
    model.textures.push_back({0});
    viewer::Material terrain;
    terrain.baseColorTexture = 0;
    model.materials.push_back(terrain);
    viewer::Material prop;
    prop.baseColor = {.06f,.14f,.04f,1};
    model.materials.push_back(prop);
    model.primitives = {plane(-12,8,0), plane(8,12,1)};
    model.draws = {{0,glm::mat4(1),"terrain"}, {1,glm::mat4(1),"green_prop"}};
    // Cover several terrain chunks so the daylight draw, full lighting
    // fallback and subsequent ordinary prop all exercise the map paths.
    for (auto& vertex : model.primitives.front().vertices) vertex.position.z *= 25;
    model.boundsMin = {-12,0,-150}; model.boundsMax = {12,0,150};
    return model;
}

std::vector<unsigned char> capture(viewer::Renderer& renderer, const viewer::Camera& camera, bool detail) {
    renderer.setTerrainGrass(detail);
    renderer.render(camera);
    std::vector<unsigned char> pixels(width * height * 3);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    return pixels;
}

double difference(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b,
                  const viewer::Camera& camera, float worldX) {
    const auto center = glm::project(glm::vec3(worldX,0,0),camera.view(),
        camera.projection(float(width)/height),glm::vec4(0,0,width,height));
    double sum = 0;
    for (int y = int(center.y)-16; y < int(center.y)+16; ++y)
        for (int x = int(center.x)-16; x < int(center.x)+16; ++x)
            for (int channel = 0; channel < 3; ++channel) {
                const auto i = static_cast<std::size_t>((y*width+x)*3+channel);
                sum += std::abs(int(a[i])-int(b[i]));
            }
    return sum / (32*32*3);
}

std::vector<float> depth() {
    std::vector<float> values(width*height);
    glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,values.data());
    return values;
}

void checkPlantBlast(viewer::Renderer& renderer, const viewer::Camera& camera, glm::vec3 source,
                     const std::filesystem::path& output, const std::string& name) {
    // On radeonsi the first few stationary frames can differ by one RGB
    // level during shader warm-up. Compare settled frames exactly.
    for (int i=0; i<6; ++i) capture(renderer,camera,false);
    const auto rest = capture(renderer,camera,false);
    const auto restDepth = depth();
    if (!output.empty()) renderer.writeScreenshot(output/(name+"-rest.ppm"));
    renderer.updateVegetationBlasts({{1,source,.1f}});
    const auto pushed = capture(renderer,camera,false);
    require(pushed!=rest && depth()!=restDepth,"Blast must move plant geometry");
    if (!output.empty()) renderer.writeScreenshot(output/(name+"-blast.ppm"));
    renderer.updateVegetationBlasts({{1,source,.35f}});
    const auto rebound = capture(renderer,camera,false);
    require(rebound!=pushed && rebound!=rest,"Plant motion must rebound");
    renderer.updateVegetationBlasts({{1,source,viewer::VegetationBlastMotion::duration}});
    require(capture(renderer,camera,false)==rest && depth()==restDepth,"Plant did not return to rest");
    renderer.updateVegetationBlasts({{2,source+glm::vec3(0,20,0),.1f}});
    require(capture(renderer,camera,false)==rest,"High blast moved plants outside its range");
    renderer.updateVegetationBlasts({});
    viewer::Renderer::checkErrors("crop blast motion");
}

void checkWheatCanopy(viewer::Renderer& renderer) {
    // View the same patch from equal distances, beyond the last strip.
    // Overlapping ears should look brighter than the gaps seen from above.
    const glm::vec3 target(4,viewer::cropCanopy(viewer::Crop::Wheat),-4);
    renderer.setFlashlight(false);
    renderer.setHaze(false);
    const auto sample = [&](float angle) {
        viewer::Camera camera;
        const float radians = glm::radians(angle);
        camera.setPosition(target+27.f*glm::vec3(0,std::sin(radians),std::cos(radians)));
        camera.setOrientation(-90,-angle);
        const auto image = capture(renderer,camera,false);
        require(renderer.cropStats().columns==1 && !renderer.cropStats().strips,
                "Canopy test must see only the continuous field surface");
        int red = 0;
        for (int y=height/2-2;y<height/2+2;++y)
            for (int x=width/2-48;x<width/2+48;++x)
                red += image[(y*width+x)*3];
        return red/(4*96);
    };
    const int grazing = sample(4), overhead = sample(89);
    require(overhead>60 && grazing>overhead+20,"Wheat lost its angle-dependent straw colour");
    // At Z=8.5 the snapped camera used to remove this entire 8 m cell.
    // A submillimetre step can still change individual cutout edge pixels.
    viewer::Camera camera;
    camera.setOrientation(-90,-5);
    camera.setPosition({4,1.65f,8.4999f});
    const auto before = capture(renderer,camera,false);
    camera.setPosition({4,1.65f,8.5001f});
    const auto after = capture(renderer,camera,false);
    int changed = 0;
    for (int y=height/2-32;y<height/2+32;++y)
        for (int x=width/2-120;x<width/2+120;++x) {
            const auto i = (y*width+x)*3;
            if (std::abs(int(before[i])-int(after[i]))>20) ++changed;
        }
    require(changed < 240*64/50,"Wheat popped at a snapped camera boundary");
    viewer::Renderer::checkErrors("wheat canopy");
}

void checkOverheadWheat() {
    using viewer::Crop;
    viewer::CropLayout layout;
    layout.ground = [](glm::dvec2) { return 0.f; };
    layout.masks[std::size_t(Crop::Wheat)] =
        std::filesystem::path(VIEWER_SHADER_DIR).parent_path()/"assets/crops/wheat.png";
    auto& field = layout.fields.emplace_back();
    field.crop = Crop::Wheat;
    for (int i=0; i<2; ++i) {
        auto& cell = field.cells.emplace_back();
        cell.grid = {i,1};
        cell.full = true;
        const double x = i*viewer::cropCellMeters;
        cell.footprint.exterior = {{x,8},{x+8,8},{x+8,16},{x,16},{x,8}};
    }
    const auto model = scene();
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.loadCrops(std::move(layout),{});
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setFlashlight(false);
    viewer::Camera camera;
    // Both cell centres are steep enough, but the outer corners of the
    // eastern cell still show ears. The camera is north of the origin.
    camera.setPosition({4,12,-12});
    camera.setOrientation(-90,-89);
    for (int i=0; i<6; ++i) capture(renderer,camera,false);
    const auto split = capture(renderer,camera,false);
    const auto splitDepth = depth();
    require(renderer.cropStats().columns==2 && !renderer.cropStats().strips &&
            renderer.cropStats().drawCalls==3,"Expected two canopy batches and one wall batch");

    // The blast's bounding box touches this block, but its sphere misses
    // every vertex. This forces the full shader on identical geometry.
    renderer.updateVegetationBlasts({{1,{27.5f,1,-22},.1f}});
    const auto full = capture(renderer,camera,false);
    require(renderer.cropStats().drawCalls==2,"Blast should restore the full wheat shader");
    require(full==split && depth()==splitDepth,"Overhead batching changed wheat colour or depth");
    viewer::Renderer::checkErrors("overhead wheat");
}

void checkFieldBlasts(const std::filesystem::path& output) {
    using viewer::Crop;
    const std::pair<Crop,std::string> fields[] = {
        {Crop::Maize,"maize"}, {Crop::Sunflower,"sunflower"}, {Crop::Wheat,"wheat"},
        {Crop::Reedbed,"reedbed"}, {Crop::Hedge,"hedge"}
    };
    for (const auto& [crop,name] : fields) {
        viewer::CropLayout layout;
        layout.ground = [](glm::dvec2) { return 0.f; };
        layout.masks[std::size_t(crop)] = std::filesystem::path(VIEWER_SHADER_DIR).parent_path()/"assets/crops"/(name+".png");
        auto& field = layout.fields.emplace_back();
        field.crop = crop;
        auto& cell = field.cells.emplace_back();
        cell.grid = {0,0};
        cell.full = true;
        cell.footprint.exterior = {{0,0},{8,0},{8,8},{0,8},{0,0}};
        const auto model = scene();
        viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
        renderer.loadCrops(std::move(layout),{});
        renderer.resize(width,height);
        renderer.setShadows(false);
        viewer::Camera camera;
        camera.setPosition({4,1.65f,3});
        camera.setOrientation(-90,-8);
        checkPlantBlast(renderer,camera,{2,1,-1},output,name);
        require(crop==Crop::Hedge ? renderer.cropStats().columns>0 : renderer.cropStats().strips>0,
                "Missing test field");
        if (crop==Crop::Wheat) checkWheatCanopy(renderer);
    }
}

void checkScrubDepth(const std::filesystem::path& output) {
    // Two overlapping shrubs on a swatch of grass. Use the actual atlas so
    // both the solid centres and the gaps between leaves exercise depth.
    const auto dir = std::filesystem::current_path() /
        ("scrub-depth-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(std::filesystem::create_directory(dir),"Cannot create scrub fixture");
    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(dir,ec); }
    } cleanup{dir};
    std::filesystem::create_directory(dir/"osm");
    const auto map = dir/"map.glb";
    std::ofstream(map) << "scrub test scene";
    std::ofstream(dir/"osm/crops.json")
        << R"({"schema":"godollo.crop-fields","version":2,"map_sha256":")" << viewer::fileSha256(map)
        << R"(","crs":"EPSG:32634","origin_projected_m":[0,0],"cell_m":8,)"
        << R"("fields":[{"crop":"scrub","shrubs":[[0,2,0.8,1.3,0.1],[0.8,3,1,1.6,0.7]]}]})";
    auto model = scene();
    model.geographicFrame = viewer::Model::GeographicFrame{"EPSG:32634",{0,0}};
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.loadCrops(map,std::filesystem::path(VIEWER_SHADER_DIR).parent_path()/"assets/crops",model);
    renderer.resize(width,height);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setOrientation(-90,-12);
    camera.setPosition({0,1.65f,3});
    checkPlantBlast(renderer,camera,{-2,1,-2},output,"scrub");
    const auto compare = [&](std::size_t draws) {
        renderer.setFastScrub(false);
        const auto color = capture(renderer,camera,false);
        const auto z = depth();
        const auto triangles = renderer.cropStats().scrubTriangles;
        require(renderer.cropStats().drawCalls==1,"Missing shrub reference");
        renderer.setFastScrub(true);
        require(color==capture(renderer,camera,false) && z==depth(),"Scrub changed colour or depth");
        require(renderer.cropStats().drawCalls==draws && renderer.cropStats().scrubTriangles==draws*triangles,
                "Unexpected shrub depth pass");
        require(!glIsEnabled(GL_POLYGON_OFFSET_FILL),"Shrub depth bias leaked into later draws");
        viewer::Renderer::checkErrors("shrub depth and colour");
    };
    for (auto mode : {viewer::SceneDepthMode::Conventional24, viewer::SceneDepthMode::Conventional32,
                      viewer::SceneDepthMode::Reversed32}) {
        if (mode==viewer::SceneDepthMode::Reversed32 && !renderer.reversedDepthSupported()) continue;
        renderer.setSceneDepthMode(mode);
        camera.setPosition({0,1.65f,3});
        renderer.setCropsEnabled(false);
        const auto bare = capture(renderer,camera,false);
        renderer.setCropsEnabled(true);
        require(bare!=capture(renderer,camera,false) && renderer.cropStats().drawCalls==2,
                "Expected depth-first daytime shrubs by default");
        compare(2);
        renderer.updateVegetationBlasts({{1,{-2,1,-2},.1f}});
        compare(2);
        renderer.updateVegetationBlasts({});
        renderer.setNight(true);
        compare(1);
        renderer.setNight(false);
        renderer.setExplosionLights({{{0,2,-1},glm::vec3(1),5}});
        renderer.updateVegetationBlasts({{1,{-2,1,-2},.1f}});
        compare(1);
        renderer.updateVegetationBlasts({});
        renderer.setExplosionLights({});
        camera.setPosition({0,10,50});
        compare(1);
    }
}

void checkLooseLid() {
    auto model=scene();
    model.materials[0]=viewer::Material{};
    model.materials[0].baseColor={.08f,.18f,.05f,1};
    viewer::GroundItems items(std::make_shared<viewer::PhysicsWorld>());
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setGroundItems(items,{});
    // Fill the view with a loose wooden cover, then lift it without moving the camera.
    viewer::Camera camera;
    camera.setPosition({.0625f,.30f,.0625f}); camera.setOrientation(-90,-89);
    const auto flat = capture(renderer,camera,false);
    const auto ground = depth();
    const auto grass = capture(renderer,camera,true);
    require(flat != grass && depth() == ground, "Grass should change colour while retaining the terrain depth");
    const auto lid=viewer::loadItem(viewer::applicationResourceRoot()/"storage/items","supply_firearms_crate_lid");
    const auto bounds=viewer::itemModelBounds(lid.inventory().model);
    const auto id=items.add(lid,0,{},{.0625f,(bounds.maximum.y-bounds.minimum.y)*.5f,.0625f});
    const auto covered = capture(renderer,camera,false);
    const auto lidDepth = depth();
    require(lidDepth != ground && covered == capture(renderer,camera,true) && depth() == lidDepth,
            "Grass pierced the loose crate lid");
    items.erase(id);
    require(capture(renderer,camera,true) == grass && depth() == ground, "Removing the lid left a bare patch");
    viewer::Renderer::checkErrors("loose lid grass coverage");
}

void checkGround(const std::filesystem::path& output) {
    viewer::Model model;
    viewer::Material lawn, road;
    lawn.baseColor = {.08f,.18f,.05f,1};
    road.baseColor = {.18f,.18f,.18f,1};
    model.materials = {lawn,road};
    // Adjacent strips share their base colour to isolate material detail.
    model.primitives = {plane(-10,10,0), plane(-1,1,1)};
    model.draws = {{0,glm::mat4(1),"terrain"},
                   {1,glm::translate(glm::mat4(1),{-2,.01f,0}),"roads_asphalt"},
                   {1,glm::translate(glm::mat4(1),{0,.01f,0}),"roads_dirt"},
                   {1,glm::translate(glm::mat4(1),{2,.01f,0}),"roads_gravel"}};
    viewer::TreeLayer trees;
    // Empty cards isolate the soil under a trunk and a nonblocking shrub.
    trees.assets.push_back({"test",{},{}});
    for (float x : {-5.f,5.f}) {
        auto& instance = trees.instances.emplace_back();
        instance.transform = glm::translate(glm::mat4(1),{x,0,0});
        instance.dimensions = {5,12,5};
        instance.boundsMin = {x-2,0,-2};
        instance.boundsMax = {x+2,12,2};
        instance.collidable = x < 0;
    }
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,&trees);
    renderer.resize(width,height);
    renderer.setShadows(false); renderer.setGroundFog(false); renderer.setHaze(false);
    viewer::Camera camera;
    camera.setPosition({0,7,0}); camera.setOrientation(-90,-89);
    const auto off = capture(renderer,camera,false);
    const auto flat = depth();
    if (!output.empty()) renderer.writeScreenshot(output / "materials-off.ppm");
    const auto on = capture(renderer,camera,true);
    require(depth() == flat, "Grass and roadside detail must preserve terrain and paving depth");
    if (!output.empty()) renderer.writeScreenshot(output / "materials-on.ppm");
    for (float x : {-2.f,0.f,2.f})
        require(difference(off,on,camera,x) > 1., "Road surface lacks visible detail");
    const auto column = [&](float x) {
        return int(glm::project(glm::vec3(x,0,0),camera.view(),camera.projection(float(width)/height),
                                glm::vec4(0,0,width,height)).x);
    };
    const auto mean = [&](float x, int channel) {
        double sum = 0;
        for (int y=height/2-24; y<height/2+24; ++y)
            for (int i=column(x)-4; i<column(x)+4; ++i) sum += on[3*(y*width+i)+channel];
        return sum/(48*8);
    };
    require(mean(-5,1) < mean(5,1)*.86, "Trunk soil must darken more than a shrub footprint");
    require(mean(-2.94f,0)-mean(-2.94f,2) > mean(-1.f,0)-mean(-1.f,2)+5,
            "Dust should follow the outside shoulder, not the joint between road meshes");
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Off,model);
    require(capture(renderer,camera,true) == off && depth() == flat, "Off must bypass all local ground treatment");
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Low,model);
    const auto low = capture(renderer,camera,true);
    require(depth() == flat && difference(off,low,camera,-2) > 1., "Low needs road grain without extra grass");
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Full,model);
    require(capture(renderer,camera,true) == on && depth() == flat, "Full must restore ground detail in place");
    // Sample the same meadow from two different whole-metre field origins.
    // The second trip refreshes the field, then returns within its reuse range.
    camera.setPosition({-1.125f, 7, .375f});
    const auto firstMeadow = capture(renderer,camera,true);
    camera.setPosition({-8, 7, 0});
    renderer.render(camera);
    camera.setPosition({-1.125f, 7, .375f});
    const auto revisit = capture(renderer,camera,true);
    // Compare the open grass exactly. Filtered shoulder pixels can differ
    // by one output level after subtracting another field origin.
    for (float x : {-4.f, 4.f, 5.f})
        require(difference(firstMeadow,revisit,camera,x) == 0, "Moving the ground field shifted the grass");
    for (std::size_t i = 0; i < revisit.size(); ++i)
        require(std::abs(int(revisit[i])-int(firstMeadow[i])) <= 1, "Local masks moved after a field refresh");
    camera.setPosition({-46,7,38});
    renderer.render(camera);
    camera.setPosition({0,7,0});
    require(on == capture(renderer,camera,true), "Ground changed after leaving and revisiting a tile");
    viewer::SunLighting sun;
    sun.direction = {1,1,0}; renderer.setLighting(sun);
    const auto east = capture(renderer,camera,true);
    sun.direction.x = -1; renderer.setLighting(sun);
    const auto west = capture(renderer,camera,true);
    require(difference(east,west,camera,2) > .3, "Ground relief did not respond to directional light");
    viewer::Renderer cached(model,VIEWER_SHADER_DIR,&trees);
    cached.resize(width,height);
    cached.setShadows(false); cached.setGroundFog(false); cached.setHaze(false);
    cached.warmMaterials(camera, model);
    cached.setWorldShadingCache(true, model);
    cached.render(camera);
    require(cached.sceneStats().world.filledGround && depth()==flat,
            "First ground material page changed scene depth");
    const auto paved = capture(cached,camera,true);
    require(cached.sceneStats().world.filledGround && depth()==flat && difference(on,paved,camera,0)==0,
            "Asphalt page changed depth or crossed onto dirt");
    require(difference(on,paved,camera,-2) < 1., "Cached asphalt lost its fine grain");
    require(capture(cached,camera,true)==paved && !cached.sceneStats().world.filledGround,
            "Stationary ground cache should be stable after two frames");
    camera.setOrientation(0,0);
    cached.render(camera);
    require(!cached.sceneStats().world.ground, "Level gaze should bypass the ground cache");
    camera.setOrientation(-90,-89);
    require(capture(cached,camera,true)==paved && !cached.sceneStats().world.filledGround,
            "Changing gaze invalidated a ground page");
    cached.setCosmeticDetail(viewer::CosmeticDetail::Off, model);
    require(capture(cached,camera,true)==off && depth()==flat && !cached.sceneStats().world.ground,
            "Off used a retained ground page");
    cached.setCosmeticDetail(viewer::CosmeticDetail::Cached, model);
    cached.render(camera);
    require(cached.sceneStats().world.filledGround, "Re-entering Cached must refill the first ground page");
    require(capture(cached,camera,true)==paved && cached.sceneStats().world.filledGround,
            "The second ground page did not recover after switching back to Cached");
    cached.setLighting(sun);
    const auto relit = capture(cached,camera,true);
    require(!cached.sceneStats().world.filledGround && difference(west,relit,camera,-2) < 1. &&
            difference(paved,relit,camera,-2) > .3, "Ground relief should follow the sun without a refill");
    camera.setPosition({4,7,0});
    cached.render(camera);
    require(cached.sceneStats().world.filledGround, "Walking beyond the ground margin did not refresh it");
    capture(cached,camera,false);
    require(!cached.sceneStats().world.ground, "Disabling ground detail left the material cache active");
    viewer::Renderer::checkErrors("road surfaces, soil and grass blades");
}

// Replace only the grass samples in this fixture. Two RG texels per row
// keep the default four-byte unpack alignment.
using ProbeViews = std::array<glm::u8vec2, 2 * viewer::GrassViews::count>;
void setGrassProbe(const ProbeViews& layers) {
    glActiveTexture(GL_TEXTURE0 + viewer::GroundDetail::grassUnit);
    GLint texture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &texture);
    require(texture != 0, "Missing grass view array");
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RG8, 2, 1, viewer::GrassViews::count, 0,
                 GL_RG, GL_UNSIGNED_BYTE, layers.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, 0);
    glActiveTexture(GL_TEXTURE0);
}

// Changing just the brightness isolates blades from road dust and stone shading.
std::vector<unsigned char> grassProbe(viewer::Renderer& renderer, const viewer::Camera& camera,
                                      unsigned char value) {
    ProbeViews layers;
    layers.fill(glm::u8vec2(value));
    setGrassProbe(layers);
    return capture(renderer,camera,true);
}

void checkGrassDirections() {
    const auto views = viewer::loadGrassViews(VIEWER_SHADER_DIR);
    constexpr int area = viewer::GrassViews::side * viewer::GrassViews::side;
    constexpr int sides = viewer::GrassViews::azimuths;
    require(views.pixels.size() == (sides+1)*area, "Grass array is missing the overhead tile");
    double sideSum = 0, topSum = 0;
    for (int view = 0; view < sides; ++view) {
        int changed = 0;
        for (int pixel = 0; pixel < area; ++pixel) {
            const auto pair = views.pixels[view*area + pixel];
            const auto next = views.pixels[((view+1)%sides)*area + pixel];
            require(pair.g == next.r, "Broken interpolation across neighboring grass views");
            sideSum += pair.r;
            changed += pair.r != pair.g;
        }
        require(changed > area/2, "Two grass directions use the same texture");
    }
    for (int i = 0; i < area; ++i) topSum += views.pixels[sides*area+i].r;
    require(std::abs(topSum - sideSum/sides) < area, "Overhead grass shifted the average terrain brightness");

    auto model = scene();
    model.materials[0] = viewer::Material{};
    model.materials[0].baseColor = {.08f,.18f,.05f,1};
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    // Odd dimensions put the same point on the ground at the centre of one pixel.
    renderer.resize(width-1,height-1);
    renderer.setTerrainMaterial(viewer::TerrainMaterial::Full);
    renderer.setShadows(false);
    renderer.setGroundFog(false);
    renderer.setHaze(false);
    const auto green = [&](glm::vec3 eye) {
        viewer::Camera camera;
        camera.setPosition(eye);
        renderer.render(camera.aimed(-camera.position()));
        std::array<unsigned char,4> sample{};
        glReadPixels(width/2-1,height/2-1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,sample.data());
        return int(sample[1]);
    };
    const auto side = [&](float z) { return green({-2.f,1.f,z}); };
    side(0);
    // East alone is bright. Crossing north of east must reach that same
    // value through the last pair, without a jump at layer 15 -> 0.
    ProbeViews layers;
    layers.fill(glm::u8vec2(60));
    layers[0].r = layers[1].r = layers[2*sides-1].g = layers[2*sides-2].g = 150;
    setGrassProbe(layers);
    for (const auto detail : {viewer::CosmeticDetail::Full, viewer::CosmeticDetail::Cached}) {
        renderer.setCosmeticDetail(detail,model);
        const int east = side(0);
        require(std::abs(side(-.0001f)-east) <= 1 && std::abs(side(.0001f)-east) <= 1,
                "Grass brightness jumped when crossing east");
        const int between = side(-.35f), turned = side(-.9f);
        require(east > between+5 && between > turned+5, "Grass did not blend between neighboring views");
    }

    // Orbit the same point at a constant distance. Compare identical poses
    // with one layer changed, since terrain filtering also varies with angle.
    const auto elevation = [&](float degrees) {
        const float angle = glm::radians(degrees);
        return green({-2.f*std::cos(angle), 2.f*std::sin(angle), 0.f});
    };
    for (const auto detail : {viewer::CosmeticDetail::Full, viewer::CosmeticDetail::Cached}) {
        renderer.setCosmeticDetail(detail,model);
        layers.fill(glm::u8vec2(60));
        setGrassProbe(layers);
        const int shallow = elevation(39), middle = elevation(55), steep = elevation(71), feet = elevation(89);
        layers[2*sides].r = layers[2*sides+1].r = 120;
        setGrassProbe(layers);
        const int blend = elevation(55), top = elevation(71), underfoot = elevation(89);
        require(elevation(39) == shallow && blend > middle+5 && top-steep > blend-middle+5 &&
                underfoot > feet+5, "Grass did not blend into the overhead tile");
        layers.fill(glm::u8vec2(120));
        setGrassProbe(layers);
        require(elevation(39) > shallow+5 && elevation(55) > blend+5 &&
                elevation(71) == top && elevation(89) == underfoot, "Side views leaked into overhead grass");
        // The world origin sits halfway between the two wrapping texels.
        // Their average must remain fixed as the eye moves above that point.
        layers[2*sides].r = 80;
        layers[2*sides+1].r = 160;
        setGrassProbe(layers);
        require(std::abs(elevation(71)-top) <= 1 && std::abs(elevation(89)-underfoot) <= 1,
                "Overhead grass slid across the ground with the camera");
    }
    viewer::Renderer::checkErrors("directional grass");
}

void checkVergeGrass() {
    // Neutral ground gets blades only on the two outside shoulders.
    viewer::Model model;
    model.materials.resize(1);
    model.materials.front().baseColor = {.15f,.15f,.15f,1};
    model.primitives = {plane(-10,10,0), plane(-1,1,0)};
    model.draws = {{0,glm::mat4(1),"terrain"},
                   {1,glm::translate(glm::mat4(1),{-1,.01f,0}),"roads_asphalt"},
                   {1,glm::translate(glm::mat4(1),{1,.01f,0}),"roads_dirt"},
                   {1,glm::translate(glm::mat4(1),{5,.01f,0}),"railways_track"}};
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setPosition({0,7,0});
    camera.setOrientation(-90,-89);
    capture(renderer,camera,false);
    const auto flat = depth();
    capture(renderer,camera,true);
    const auto dim = grassProbe(renderer,camera,60);
    const auto light = grassProbe(renderer,camera,140);
    require(depth() == flat, "Verge grass changed the depth buffer");
    const auto project = [&](float x) {
        return glm::project(glm::vec3(x,0,0),camera.view(),camera.projection(float(width)/height),
                            glm::vec4(0,0,width,height)).x;
    };
    const float inner = project(1.7f)-width/2, outer = project(2.8f)-width/2;
    int left = 0, right = 0;
    for (int y=100; y<height-100; ++y) for (int x=0; x<width; ++x) {
        const auto i = 3*(y*width+x);
        if (dim[i] == light[i]) continue;
        const int distance = std::abs(x-width/2);
        require(distance > inner && distance < outer, "Extra blades grew outside the verge");
        ++(x < width/2 ? left : right);
    }
    require(left > 50 && right > 50, "Missing verge grass on neutral ground");
    viewer::Renderer::checkErrors("roadside grass coverage");
}

void checkFoundationGrass() {
    // Two opaque roofs above otherwise neutral soil. The left has pristine
    // paint and the right has almost no original finish left.
    viewer::Model model;
    model.materials.resize(1);
    model.materials.front().baseColor = {.15f,.15f,.15f,1};
    model.primitives = {plane(-10,10,0), plane(-3,-2,0), plane(2,3,0)};
    for (auto& vertex : model.primitives.back().vertices) vertex.color.a = .05f;
    const auto high = glm::translate(glm::mat4(1),{0,10,0});
    model.draws = {{0,glm::mat4(1),"terrain"}, {1,high,"building_clean_roof"}, {2,high,"building_old_roof"}};
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setPosition({0,7,0});
    camera.setOrientation(-90,-89);
    const auto plain = capture(renderer,camera,false);
    const auto flat = depth();
    const auto aged = capture(renderer,camera,true);
    require(depth() == flat, "Foundation grass changed the depth buffer");
    const auto dim = grassProbe(renderer,camera,60);
    const auto light = grassProbe(renderer,camera,140);
    int left = 0, right = 0;
    for (int i=0; i<width*height; ++i)
        if (dim[3*i] != light[3*i]) ++(i%width < width/2 ? left : right);
    require(left == 0 && right > 50, "Extra weeds should follow the worn roof footprint alone");
    require(difference(plain,aged,camera,-1.8f) == 0 && difference(plain,aged,camera,1.8f) > 1.,
            "The dirt border must follow the building finish");
}

void checkDeferredTerrain() {
    auto model = scene();
    model.primitives.push_back(plane(-2,2,1));
    model.draws.push_back({2,glm::translate(glm::mat4(1),{-4,.001f,0}),"roads_asphalt"});
    model.draws.push_back({2,glm::mat4(1),"coplanar"});
    viewer::Camera camera;
    camera.setPosition({0,11,0});
    camera.setOrientation(-90,-80);
    for (auto mode : {viewer::SceneDepthMode::Conventional24, viewer::SceneDepthMode::Conventional32,
                      viewer::SceneDepthMode::Reversed32}) {
        viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
        renderer.resize(width,height);
        if (mode == viewer::SceneDepthMode::Reversed32 && !renderer.reversedDepthSupported()) continue;
        renderer.setSceneDepthMode(mode);
        renderer.setDeferredTerrain(false);
        const auto reference = capture(renderer,camera,true);
        const auto originalDepth = depth();
        renderer.setDeferredTerrain(true);
        // Exercise the shared renderer default before using a forced resolution.
        GLuint outer = 0;
        glGenQueries(1,&outer);
        glBeginQuery(GL_SAMPLES_PASSED,outer);
        renderer.render(camera);
        glEndQuery(GL_SAMPLES_PASSED);
        glDeleteQueries(1,&outer);
        require(!renderer.sceneStats().terrainQueryIssued,
                "Adaptive terrain interfered with a caller's visibility measurement");
        require(capture(renderer,camera,true)==reference && renderer.sceneStats().terrainQueryIssued &&
                renderer.sceneStats().terrainCoverage < 0, "Adaptive terrain needs an initial native sample");
        // The capture readback above completes the asynchronous query.
        const auto half = capture(renderer,camera,true);
        require(half != reference && renderer.sceneStats().halfResolutionTerrain &&
                renderer.sceneStats().terrainQueryLag==1 &&
                renderer.sceneStats().terrainCoverage > .2f && depth()==originalDepth,
                "Visible terrain did not select half resolution with exact depth");
        require(difference(reference,half,camera,-4)==0, "Reduced terrain colour changed opaque paving");
        require(capture(renderer,camera,true)==half && !renderer.sceneStats().terrainQueryIssued,
                "Adaptive terrain repeated its query too early");
        int samples = 0;
        for (int i=0; i<24; ++i) {
            renderer.render(camera);
            samples += renderer.sceneStats().terrainQueryIssued;
            require(renderer.sceneStats().halfResolutionTerrain,
                    "A steady camera lost its valid terrain measurement");
        }
        require(samples == 1, "A stationary camera should sample coverage less often");
        renderer.resize(width+1,height+1);
        renderer.render(camera);
        require(renderer.sceneStats().terrainCoverage < 0 && !renderer.sceneStats().halfResolutionTerrain,
                "A resized target inherited the old coverage fraction");
        renderer.resize(width,height);
        capture(renderer,camera,true);
        capture(renderer,camera,true);
        require(capture(renderer,camera,true)==half && renderer.sceneStats().terrainCoverage > .2f,
                "Adaptive terrain failed to resample after resizing");
        auto cut = camera;
        cut.setPosition({0,11,12});
        capture(renderer,cut,true);
        require(!renderer.sceneStats().halfResolutionTerrain &&
                renderer.sceneStats().terrainCoverage < 0, "Camera cut reused stale terrain visibility");
        renderer.setDeferredTerrain(false);
        renderer.render(camera);
        renderer.setDeferredTerrain(true);
        require(capture(renderer,camera,true)==reference && renderer.sceneStats().terrainCoverage < 0,
                "Resumed terrain accepted a result from before a skipped pass");
        renderer.setTerrainMaterial(viewer::TerrainMaterial::Half);
        require(capture(renderer,camera,true)==half && depth()==originalDepth &&
                !renderer.sceneStats().terrainQueryIssued, "Forced half resolution changed colour or depth");
        renderer.setTerrainMaterial(viewer::TerrainMaterial::Full);
        require(capture(renderer,camera,true)==reference && depth()==originalDepth &&
                !renderer.sceneStats().terrainQueryIssued,
                "Late terrain shading changed road coverage or depth ties");
        require(renderer.sceneStats().deferredTerrain, "Terrain depth pass was bypassed");
        renderer.setDistantSceneCache(true);
        renderer.setDeferredTerrain(std::nullopt);
        require(capture(renderer,camera,true)==reference && depth()==originalDepth,
                "Looking down a road changed color or depth without a distant capture");
        require(!renderer.distantCacheStats().active && renderer.sceneStats().deferredTerrain,
                "Nearby road coverage should still reject hidden terrain when the cache is bypassed");
        renderer.setDistantSceneCache(false);
        renderer.setTerrainMaterial(viewer::TerrainMaterial::Adaptive);
        renderer.setDeferredTerrain(true);
        renderer.setNight(true);
        renderer.render(camera);
        require(!renderer.sceneStats().deferredTerrain && !renderer.sceneStats().terrainQueryIssued,
                "Deferred terrain bypassed night lighting");
    }
    viewer::Renderer::checkErrors("deferred terrain");
}

void checkAdaptiveCoverage() {
    viewer::Renderer renderer(scene(),VIEWER_SHADER_DIR);
    renderer.resize(321,181); // Exercise rounding of the half-size target.
    renderer.setDistantSceneCache(true);
    viewer::Camera camera;
    camera.setOrientation(-90,-89);
    // Slide across the edge of the terrain. Each step stays within a camera
    // cut, so the middle view should retain the resolution we arrived with.
    const auto sample = [&](float x, bool half) {
        camera.setPosition({x,11,0});
        for (int i=0; i<10; ++i) {
            renderer.render(camera);
            const auto& stats = renderer.sceneStats();
            if (stats.terrainQueryIssued) glFinish(); // Complete this test's measurement.
            if (!stats.terrainQueryLag) continue;
            require(stats.halfResolutionTerrain == half, "Wrong resolution approaching the terrain edge");
            return stats.terrainCoverage;
        }
        throw std::runtime_error("Moving camera did not get a fresh coverage result");
    };
    require(sample(13.f,true) > .2f, "Expected exposed terrain");
    const float middle = sample(15.7f,true);
    require(middle > .12f && middle < .2f, "Expected partial terrain coverage");
    require(sample(18.f,false) < .12f, "Expected little visible terrain");
    require(sample(15.7f,false)==middle, "Terrain coverage changed with shading resolution");
    viewer::Renderer::checkErrors("adaptive terrain coverage");
}

void checkPlainShaders() {
    viewer::MaterialPrograms plain(true);
    plain.loadScene(VIEWER_SHADER_DIR, true, true, true);
    plain.loadVehicles(VIEWER_SHADER_DIR);
    for (const auto* shader : {&plain.general, &plain.town, &plain.daylightTown, &plain.terrain,
                               &plain.buildings, &plain.vehicles}) {
        require(shader->id != 0, "Missing Off shader");
        for (const auto* uniform : {"uCosmeticDetail", "uGroundTexture", "uGroundField", "uGroundEdges",
                                    "uGravel", "uFoundation", "uVehicleFinishMap"})
            require(glGetUniformLocation(shader->id, uniform) == -1, "Off retained a cosmetic shader input");
    }
    require(plain.town.uniforms.groundSurfaceLocation_ >= 0 && plain.buildings.uniforms.wallFloorLocation_ >= 0 &&
            plain.vehicles.uniforms.vehicleFinish_ >= 0, "Off lost water, structural shading or vehicle colours");
}

void checkDistantPalette() {
    // Two neutral swatches at the same distance. With fog and direct light
    // disabled, only the material treatment can separate their colours.
    viewer::Model model;
    viewer::Material grey;
    grey.baseColor = {.18f, .18f, .18f, 1};
    model.materials = {grey};
    model.primitives = {plane(-30, 0, 0), plane(0, 30, 0)};
    model.draws = {{0, glm::mat4(1), "terrain"}, {1, glm::mat4(1), "roads_asphalt"}};
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setSky(true);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setShadows(false);
    renderer.setFlashlight(false);
    viewer::SunLighting light;
    light.color = glm::vec3(0);
    light.skyAmbient = light.groundAmbient = glm::vec3(1);
    renderer.setLighting(light);
    viewer::Camera camera;
    camera.setPosition({0, 150, 0});
    camera.setOrientation(-90, -89);
    const auto sample = [&](int x) {
        std::array<unsigned char, 3> pixel{};
        glReadPixels(x, height / 2, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, pixel.data());
        return glm::vec3(pixel[0], pixel[1], pixel[2]);
    };
    renderer.setTerrainGrass(true);
    for (bool compact : {false, true}) {
        renderer.setSurfaceBuffer(compact);
        renderer.render(camera);
        const auto grass = sample(width / 2 - 40), path = sample(width / 2 + 40);
        require(renderer.sceneStats().surfaces.active == compact, "Wrong ground lighting pass");
        require(grass.g > grass.r + 6 && grass.g > grass.b + 10, "Distant grass lost its meadow colour");
        require(path.b > path.r + 5 && path.b > path.g, "Distant roads must keep a cool tint");
    }
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Off, model);
    renderer.render(camera);
    require(sample(width / 2 - 40) == sample(width / 2 + 40), "Off must retain the original ground colour");
    viewer::Renderer::checkErrors("distant ground palette");
}

void checkLakeTerrain() {
    auto model = scene();
    viewer::Primitive water;
    water.material = 1;
    water.vertices = {{{-40,0,-30},{0,1,0}}, {{0,0,50},{0,1,0}}, {{40,0,-30},{0,1,0}}};
    water.indices = {0,1,2};
    model.primitives.push_back(water);
    model.draws.push_back({2,glm::translate(glm::mat4(1),{0,1,0}),"water_surface_lake"});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    viewer::Camera camera;
    camera.setOrientation(-90,-80);
    // Inside the batch bounds, but on land beside the narrow end of the triangle.
    camera.setPosition({7,5,48});
    renderer.render(camera);
    require(!renderer.sceneStats().deferredTerrain, "Dry corner of the lake bounds triggered late terrain");
    camera.setPosition({0,6,0});
    const auto lake = capture(renderer,camera,true);
    const auto lakeDepth = depth();
    require(renderer.sceneStats().deferredTerrain, "Open lake did not defer the submerged terrain");
    renderer.setDeferredTerrain(false);
    require(capture(renderer,camera,true) == lake && depth() == lakeDepth && !renderer.sceneStats().deferredTerrain,
            "Automatic lake pass changed water color or depth");
    renderer.setSurfaceBuffer(true);
    const auto compact = capture(renderer,camera,true);
    require(renderer.sceneStats().surfaces.active && depth() == lakeDepth, "Surface lighting lost lake depth");
    for (std::size_t i=0; i<lake.size(); ++i)
        require(std::abs(int(compact[i])-int(lake[i]))<=1, "The surface pass changed water reflection");
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Off, model);
    require(capture(renderer,camera,true) == compact && depth() == lakeDepth, "Off lost the lake reflection");
    renderer.setAmbientOcclusion(true);
    const auto shadedLake = capture(renderer,camera,true);
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Full, model);
    require(capture(renderer,camera,true) == shadedLake && depth() == lakeDepth,
            "Switching surface shaders with AO changed the lake");
    renderer.setAmbientOcclusion(false);
    require(capture(renderer,camera,true) == compact, "Restoring the detailed surface shader changed the lake");
    viewer::Renderer::checkErrors("open lake terrain");
}

void check(const std::filesystem::path& output) {
    viewer::Renderer renderer(scene(),VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    viewer::SunLighting lighting;
    lighting.color = {0,0,0}; lighting.skyAmbient = lighting.groundAmbient = {1,1,1};
    renderer.setLighting(lighting);
    viewer::Camera camera;
    camera.setPosition({0,14,0}); camera.setOrientation(-90,-89);
    const auto off = capture(renderer,camera,false);
    if (!output.empty()) renderer.writeScreenshot(output / "swatches-off.ppm");
    const auto on = capture(renderer,camera,true);
    if (!output.empty()) renderer.writeScreenshot(output / "swatches-on.ppm");
    const auto green = difference(off,on,camera,-10), sparse = difference(off,on,camera,-6);
    require(green > .5, "Green terrain must gain visible grass detail");
    require(sparse > 0 && sparse < green * .7, "Sparse grass must fade smoothly with weaker green dominance");
    for (float x : {-2.f,2.f,6.f,10.f})
        require(difference(off,on,camera,x) == 0, "Red, neutral, blue terrain and green props must remain unchanged");
    renderer.setExplosionLights({{{-10,1,0}, glm::vec3(1), 3}});
    const auto lit = capture(renderer,camera,true);
    require(difference(on,lit,camera,-10) > 1, "A daytime point light must illuminate nearby grass");
    require(difference(on,lit,camera,-6) == 0, "Grass outside the light must keep its detail");
    renderer.setExplosionLights({});
    require(on == capture(renderer,camera,true), "Grass must return to daylight when the point light ends");
    renderer.setMuzzleFlash({{-10,1,0}, glm::vec3(1), 3});
    const auto muzzle = capture(renderer,camera,true);
    require(difference(on,muzzle,camera,-10) > 1 && difference(on,muzzle,camera,-6) == 0,
            "Muzzle flash must illuminate only the nearby grass");
    // The daylight and general programs can round differently at an 8-bit boundary.
    for (std::size_t i=0; i<lit.size(); ++i)
        require(std::abs(int(muzzle[i])-int(lit[i]))<=1, "Muzzle and explosion falloff differ on grass");
    renderer.setMuzzleFlash({});
    require(off == capture(renderer,camera,false), "Disabling grass must restore the original terrain exactly");
    camera.setPosition({0,80,0});
    require(capture(renderer,camera,false) == capture(renderer,camera,true), "Distant terrain must retain the original color");
    viewer::Renderer::checkErrors("terrain grass coverage and draw state");
    std::cout << "Grass coverage: green difference=" << green << ", sparse=" << sparse << '\n';
}
} // namespace

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width,height,"Terrain grass regression",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result = 0;
    try {
        const std::filesystem::path output = argc > 1 ? argv[1] : "";
        if (!output.empty()) std::filesystem::create_directories(output);
        check(output);
        checkLooseLid();
        checkGround(output);
        checkGrassDirections();
        checkVergeGrass();
        checkFoundationGrass();
        checkDeferredTerrain();
        checkAdaptiveCoverage();
        checkScrubDepth(output);
        checkFieldBlasts(output);
        checkOverheadWheat();
        checkPlainShaders();
        checkDistantPalette();
        checkLakeTerrain();
        std::cout << "Terrain grass tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
