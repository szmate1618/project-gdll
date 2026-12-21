#include "renderer.hpp"
#include "terrain_horizon.hpp"
#include "scenery_occlusion.hpp"
#include "tree_billboard_fixture.hpp"
#include <GLFW/glfw3.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void quad(viewer::Model& model, glm::vec3 center, glm::vec3 right, glm::vec3 up, glm::vec4 color) {
    viewer::Material material; material.baseColor = color; material.unlit = true; material.doubleSided = true;
    viewer::Primitive primitive; primitive.material = static_cast<int>(model.materials.size());
    for (const auto offset : {-right-up, right-up, right+up, -right+up}) {
        viewer::Vertex vertex; vertex.position = center + offset; vertex.normal = {0,0,1};
        primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0,1,2,0,2,3};
    viewer::DrawInstance draw; draw.primitive = model.primitives.size();
    model.draws.push_back(draw); model.materials.push_back(material); model.primitives.push_back(primitive);
}
std::vector<unsigned char> pixels(int width, int height) {
    std::vector<unsigned char> result(static_cast<std::size_t>(width * height * 3));
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,result.data());
    return result;
}
float depth(int x, int y) {
    float value = 0;
    glReadPixels(x,y,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&value);
    return value;
}
void depthState(viewer::SceneDepthMode mode) {
    GLint function = 0;
    GLboolean write = GL_FALSE;
    GLdouble clear = -1, range[2]{};
    glGetDoublev(GL_DEPTH_RANGE, range);
    require(range[0] == 0 && range[1] == 1, "The background pass must restore the scene depth range");
    glGetIntegerv(GL_DEPTH_FUNC,&function);
    glGetBooleanv(GL_DEPTH_WRITEMASK,&write);
    glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clear);
    const bool reversed = mode == viewer::SceneDepthMode::Reversed32;
    require(function == (reversed ? GL_GREATER : GL_LESS) && write == GL_TRUE,
            "Cache composition must restore foreground depth comparison and writes");
    require(clear == (reversed ? 0 : 1), "Cache capture must preserve the scene depth clear value");
}
void compare(viewer::Renderer& renderer, const viewer::Camera& camera, double seconds, int width, int height) {
    renderer.setDistantSceneCache(true);
    renderer.render(camera,seconds,{},seconds);
    const auto cached = pixels(width, height);
    const auto visible = renderer.sceneStats().visible;
    renderer.setDistantSceneCache(false);
    renderer.render(camera,seconds,{},seconds);
    const auto reference = pixels(width, height);
    require(renderer.sceneStats().visible == visible,
            "Cached and direct rendering must retain the same visible source count");
    std::size_t errors = 0, foreground = 0;
    for (std::size_t i = 0; i < cached.size(); i += 3) {
        if (reference[i] == 255 || reference[i+1] == 255 || reference[i+2] == 255) ++foreground;
        if (std::abs(int(cached[i])-reference[i]) + std::abs(int(cached[i+1])-reference[i+1]) +
            std::abs(int(cached[i+2])-reference[i+2]) > 30) ++errors;
    }
    require(foreground > 100, "Reference must contain useful colored geometry");
    require(errors < static_cast<std::size_t>(width*height/50), "A fresh rectangle must match direct static rendering");
    renderer.setDistantSceneCache(true);
}
void batchPair(viewer::Model& model, float x, float firstZ, float secondZ, const char* suffix) {
    quad(model,{40,0,0},{40,0,0},{0,40,0},{.25f,.25f,.25f,1});
    model.materials.back().unlit = false;
    auto& first = model.draws.back();
    first.name = std::string("building_first_") + suffix;
    first.transform[3] = {x,0,firstZ,1};
    auto second = first;
    second.name = std::string("building_second_") + suffix;
    second.transform[3] = {x+60,0,secondZ,1};
    model.draws.push_back(second);
}
glm::vec3 pixel(const viewer::Camera& camera, glm::vec3 point) {
    const auto clip = camera.projection(320.f/180) * camera.view() * glm::vec4(point,1);
    const int x = static_cast<int>((clip.x/clip.w*.5f+.5f)*320);
    const int y = static_cast<int>((clip.y/clip.w*.5f+.5f)*180);
    require(x >= 0 && x < 320 && y >= 0 && y < 180, "Cache fixture sample must be onscreen");
    unsigned char color[3]{};
    glReadPixels(x,y,1,1,GL_RGB,GL_UNSIGNED_BYTE,color);
    return {float(color[0]),float(color[1]),float(color[2])};
}
void checkBatchedTown(viewer::SceneDepthMode mode) {
    viewer::Camera camera; camera.setPosition({0,0,0}); camera.setOrientation(-90,0);
    for (const auto* suffix : {"roof","entrances","balcony_railings","walls"}) {
        viewer::Model model;
        // Both centers share a 128 m cell. The representative is beyond 1 km,
        // but the complete batch touches the full-rate near region.
        batchPair(model,0,-1010,-960,suffix);
        viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
        renderer.setSceneDepthMode(mode); renderer.resize(320,180); renderer.setShadows(false);
        renderer.setDistantSceneCache(true); renderer.render(camera,0,{},0);
        require(!renderer.distantCacheStats().active && renderer.sceneStats().drawCalls == 1,
                "A near-only building batch must not activate an empty distant capture");
        require(renderer.sceneStats().visible == 2, "A batch representative must retain both visible sources");
        renderer.setDistantSceneDistance(750); renderer.render(camera, .001, {}, .001);
        require(renderer.distantCacheStats().active && renderer.distantCacheStats().refreshed,
                "Reducing cache distance must immediately capture newly distant scenery");
        renderer.setDistantSceneDistance(1000); renderer.render(camera, .002, {}, .002);
        require(!renderer.distantCacheStats().active,
                "Increasing cache distance must immediately restore nearby scenery to full-rate rendering");
    }
    viewer::Model model;
    batchPair(model,0,-1500,-1500,"roof");
    batchPair(model,256,-1540,-1540,"walls");
    quad(model,{50,0,-500},{10,0,0},{0,40,0},{0,1,0,1});
    viewer::TreeLayer trees; trees.assets.push_back({"tree",{},billboard_test::asset()});
    for (const auto placement : {glm::vec4(-400,-160,-1400,70),glm::vec4(150,-60,-450,30)}) {
        const auto transform = glm::scale(glm::translate(glm::mat4(1),glm::vec3(placement)),glm::vec3(placement.w));
        trees.instances.push_back(billboard_test::instance(trees.assets[0].model,transform));
    }
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,&trees);
    renderer.setSceneDepthMode(mode); renderer.resize(320,180); renderer.setShadows(false);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.setTreeCanopyShading(false);
    renderer.setTreeBillboardDistance(0);
    int frame = 0;
    for (const float ambient : {1.f,.25f,1.f}) {
        viewer::SunLighting lighting; lighting.color = glm::vec3(0);
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(ambient);
        renderer.setLighting(lighting);
        if (frame == 1) { camera.setPosition({100,0,0}); camera.setOrientation(-86,-1); }
        for (const bool cached : {true,false}) {
            renderer.setDistantSceneCache(cached); renderer.render(camera,frame*.1,{},frame*.1);
            require(renderer.sceneStats().visible == 5,
                    "Cached/direct town queries must count all compressed roof and wall sources");
            require(renderer.distantCacheStats().active == cached,
                    "Wholly distant building batches must participate in the requested cache");
            const float encoded = ambient == 1.f ? 137.f : 71.f;
            require(glm::length(pixel(camera,{100,0,-1500})-glm::vec3(encoded)) < 3 &&
                    glm::length(pixel(camera,{390,0,-1540})-glm::vec3(encoded)) < 3,
                    "Fresh far captures must use this frame's town lighting and camera matrices");
            require(glm::length(pixel(camera,{-440,0,-1400})-glm::vec3(255,0,0)) < 3 &&
                    glm::length(pixel(camera,{130,-10,-450})-glm::vec3(255,0,0)) < 3,
                    "Town draws must restore the instanced foliage shader in both far and near passes");
        }
        ++frame;
    }
    renderer.setDistantSceneCache(true);
    renderer.setSceneryAtlas(true);
    for (const float ambient : {1.f, .25f}) {
        viewer::SunLighting lighting;
        lighting.color = glm::vec3(0);
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(ambient);
        renderer.setLighting(lighting);
        renderer.render(camera, 1, {}, 1);
        require(renderer.distantCacheStats().atlasUpdates > 0 && renderer.treeStats().visible == 1,
                "Atlas must recapture lighting changes and leave the nearby tree live");
        const float encoded = ambient == 1.f ? 137.f : 71.f;
        require(glm::length(pixel(camera,{100,0,-1500})-glm::vec3(encoded)) < 3 &&
                glm::length(pixel(camera,{390,0,-1540})-glm::vec3(encoded)) < 3 &&
                glm::length(pixel(camera,{-440,0,-1400})-glm::vec3(255,0,0)) < 3 &&
                glm::length(pixel(camera,{130,-10,-450})-glm::vec3(255,0,0)) < 3,
                "Atlas must retain batched walls, roofs and both near and far foliage");
    }
    viewer::Renderer::checkErrors("batched town distant cache integration");
}
viewer::Model ridgeModel() {
    viewer::Model model;
    auto& terrain = model.primitives.emplace_back();
    model.draws.push_back({0,glm::mat4(1),"terrain"});
    constexpr unsigned cols = 81, rows = 151;
    for (unsigned z=0; z<rows; ++z) for (unsigned x=0; x<cols; ++x) {
        const float depth = 1400.f-10.f*z;
        const float h = depth >= 590 && depth <= 750 ? 85.f : 0.f;
        terrain.vertices.push_back({{10.f*x-400,h,-depth},{0,1,0}});
    }
    for (int half=0; half<2; ++half) for (unsigned z=0; z+1<rows; ++z) for (unsigned x=0; x+1<cols; ++x) {
        const auto i = z*cols+x;
        if (half==0) terrain.indices.insert(terrain.indices.end(),{i,i+cols,i+cols+1});
        else terrain.indices.insert(terrain.indices.end(),{i,i+cols+1,i+1});
    }
    return model;
}
void checkLiveTown(viewer::SceneDepthMode mode) {
    auto model = ridgeModel();
    quad(model, {-4,2,-14}, {2,0,0}, {0,2,0}, {.8f,.3f,.1f,1});
    model.draws.back().name = "building_test_walls";
    // The first strip must cover the ground. The second ties it exactly.
    for (float height : {.01f, 0.f}) {
        quad(model, {height > 0 ? 0.f : 5.f,height,-12}, {2,0,0}, {0,0,-6}, {.2f,.2f,.2f,1});
        model.draws.back().name = "roads_asphalt";
    }
    viewer::TerrainHorizon ridge(model);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setTerrainHorizon(&ridge);
    renderer.setDistantSceneDistance(250);
    renderer.setSceneDepthMode(mode);
    renderer.resize(320,180);
    viewer::Camera camera;
    camera.setOrientation(-90,-13);
    std::array<std::vector<unsigned char>,2> color;
    std::array<std::vector<float>,2> depth;
    // Isolate draw order and cache coverage from adaptive colour resolution.
    renderer.setTerrainMaterial(viewer::TerrainMaterial::Full);
    for (int pass = 0; pass < 3; ++pass) {
        renderer.setDistantSceneCache(true);
        if (pass == 1) renderer.setDeferredTerrain(false);
        if (pass == 2) {
            renderer.setDeferredTerrain(std::nullopt);
            renderer.setCachedTerrainShader(false);
        }
        for (int frame = 0; frame < 2; ++frame) {
            camera.setPosition({.1f*frame,4,0});
            renderer.render(camera, frame/60., [&] { depthState(mode); }, frame/60.);
            require(renderer.distantCacheStats().active && renderer.distantCacheStats().refreshed == (frame == 0),
                    "Live town must exercise both capture and reuse");
            require(renderer.sceneStats().deferredTerrain == (pass == 0), "Unexpected live terrain shading order");
            std::vector<float> z(320*180);
            glReadPixels(0,0,320,180,GL_DEPTH_COMPONENT,GL_FLOAT,z.data());
            if (pass == 0) {
                color[frame] = pixels(320,180);
                depth[frame] = std::move(z);
            } else {
                require(color[frame] == pixels(320,180) && depth[frame] == z,
                        "Live terrain or building shading changed color or depth");
            }
        }
    }
    viewer::Renderer::checkErrors("live town");
}
void checkTerrainOrder(viewer::SceneDepthMode mode) {
    auto model = ridgeModel();
    quad(model, {-4,2,-14}, {2,0,0}, {0,2,0}, {.8f,.3f,.1f,1});
    model.draws.back().name = "building_test_walls";
    // A foundation ties the ground, while the paving is just above it.
    quad(model, {-4,0,-12}, {2,0,0}, {0,0,-3}, {1,0,1,1});
    model.draws.back().name = "building_test_floor";
    quad(model, {0,.01f,-13}, {1,0,0}, {0,0,-6}, {.2f,.2f,.2f,1});
    model.draws.back().name = "roads_asphalt";
    viewer::TreeLayer trees;
    trees.assets.push_back({"tree",{},billboard_test::asset()});
    trees.instances.push_back(billboard_test::instance(trees.assets.front().model,
        glm::translate(glm::mat4(1),{3,0,-11})));
    viewer::ForestLayer forest;
    forest.detailDistance = 10;
    quad(forest.volumes, {0,3,-23}, {10,0,0}, {0,3,0}, {0,.5f,0,1});
    forest.patches.push_back({"distant",{{-10,0,-24},{10,6,-23}},0,0,0,1,{}});
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,&trees,nullptr,&forest);
    renderer.setSceneDepthMode(mode);
    renderer.setDistantSceneDistance(250);
    renderer.resize(320,180);
    viewer::Camera camera;
    camera.setPosition({0,4,0});
    camera.setOrientation(-90,-13);
    // Both clients inherit the renderer default unless explicitly overridden.
    for (bool cached : {true,false}) {
        renderer.setDistantSceneCache(cached);
        renderer.render(camera, 0, {}, 0);
        const auto expected = cached ? viewer::TreeCardOrder::BeforeShading : viewer::TreeCardOrder::Normal;
        require(renderer.sceneStats().treeCardOrder == expected && !renderer.sceneStats().earlyBuildingDraws,
                "Default tree order must follow deferred terrain shading");
    }
    renderer.setTerrainMaterial(viewer::TerrainMaterial::Full);
    for (bool cached : {false,true}) {
        std::vector<unsigned char> reference;
        std::vector<float> depth(320*180), z(depth.size());
        for (const auto& trial : viewer::terrainOrderModes) {
            renderer.setBeforeTerrain(trial.order);
            renderer.setDistantSceneCache(cached);
            for (int i=0; i<2; ++i) {
                renderer.render(camera, i/60., [&]{ depthState(mode); }, i/60.);
                const auto color = pixels(320,180);
                glReadPixels(0,0,320,180,GL_DEPTH_COMPONENT,GL_FLOAT,z.data());
                if (reference.empty()) { reference = color; depth = z; }
                require(reference==color && depth==z,"Early draws changed terrain ties, colour or depth");
                require((renderer.sceneStats().earlyBuildingDraws>0)==trial.order.buildings &&
                        renderer.treeStats().visible==1 && renderer.forestStats().volumes==1,
                        "Draw order omitted the building, tree or forest volume");
                require(renderer.sceneStats().deferredTerrain==cached,"Draw order changed terrain shading policy");
                if (trial.order.cards == viewer::TreeCardOrder::Normal)
                    require(renderer.sceneStats().treeCardOrder == viewer::TreeCardOrder::Normal,
                            "Explicit late trees must override the default");
            }
        }
    }
    viewer::Renderer::checkErrors("early forest and building draws");
}

void checkSparseCapture(viewer::SceneDepthMode mode) {
    auto model=ridgeModel();
    // A window leaves the green far surface visible. The red one is wholly
    // behind masonry and belongs to a different batch.
    quad(model,{-8,5,-12},{6,0,0},{0,10,0},{.4f,.4f,.4f,1});
    model.draws.back().name="building_left_detailed_walls";
    quad(model,{8,5,-12},{6,0,0},{0,10,0},{.4f,.4f,.4f,1});
    model.draws.back().name="building_right_detailed_walls";
    quad(model,{-140,5,-320},{10,0,0},{0,10,0},{1,0,0,1});
    model.draws.back().name="building_red_roof";
    quad(model,{0,5,-320},{10,0,0},{0,10,0},{0,1,0,1});
    model.draws.back().name="building_green_roof";
    viewer::TerrainHorizon ridge(model);
    viewer::SceneryOcclusion mask(model);
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.setTerrainMaterial(viewer::TerrainMaterial::Full);
    renderer.setTerrainHorizon(&ridge);
    renderer.setDistantSceneDistance(250);
    renderer.setSceneDepthMode(mode);
    renderer.resize(320,180);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    viewer::Camera camera;
    std::array<std::vector<unsigned char>,2> reference;
    for (bool enabled:{false,true}) {
        renderer.setDistantSceneCache(true);
        if (enabled) renderer.setSceneryOcclusion(&mask,viewer::SceneryStage::Merged);
        for (int i=0; i<3; ++i) {
            camera.setPosition({.18f*i,5,0});
            camera.setOrientation(-90.f+i,0);
            renderer.render(camera,i/60.,{},i/60.);
            const auto stats=renderer.distantCacheStats();
            require(stats.refreshed==(i==0 || (enabled && i==2)),"Sparse cache reused outside the certified box");
            if (i==0 && enabled) require(stats.hiddenRanges>0 && stats.covered>0,"No distant wall coverage");
            if (!enabled) require(stats.hiddenRanges==0 && stats.covered==0,"Default rendering activated foreground occlusion");
            if (i<2) {
                if (!enabled) reference[i]=pixels(320,180);
                else require(reference[i]==pixels(320,180),"Culling changed visible pixels on capture or reuse");
            }
            require(pixel(camera,{0,5,-320}).g>240,"The distant view through the window was lost");
        }
    }
    renderer.setSceneryOcclusion(&mask,viewer::SceneryStage::Off);
    renderer.render(camera,.04,{},.04);
    const auto off=renderer.distantCacheStats();
    require(off.refreshed && off.covered==0 && off.hiddenRanges==0,
            "Turning occlusion off must replace the sparse capture with a full background");
    renderer.setSceneryOcclusion(&mask,viewer::SceneryStage::Merged);
    // Every chunk is ahead from this edge of the map. A previously eligible
    // chunk must pass both the current frustum and the current cache split.
    camera.setPosition({0,5,140});
    camera.setOrientation(-90,0);
    renderer.render(camera,1,{},1);
    require(renderer.distantCacheStats().active, "Expected visible distant terrain");
    camera.setOrientation(90,0);
    renderer.render(camera,1.01,{},1.01);
    require(!renderer.distantCacheStats().active, "An offscreen chunk kept the cache active");
    camera.setOrientation(-90,0);
    renderer.setDistantSceneDistance(3000);
    renderer.render(camera,1.02,{},1.02);
    require(!renderer.distantCacheStats().active, "A nearby chunk kept the cache active after a distance change");
    renderer.setDistantSceneDistance(250);
    renderer.render(camera,1.03,{},1.03);
    require(renderer.distantCacheStats().refreshed, "Returning to the street did not find distant terrain");
    renderer.setSceneryOcclusion(nullptr,viewer::SceneryStage::Off);
    renderer.render(camera,2,{},2);
    require(renderer.distantCacheStats().active, "Unmasked view lost distant terrain");
    camera.setOrientation(90,0);
    renderer.render(camera,2.01,{},2.01);
    require(!renderer.distantCacheStats().active, "Unmasked view retained an offscreen chunk");
    camera.setOrientation(-90,0);
    renderer.setDistantSceneDistance(3000);
    renderer.render(camera,2.02,{},2.02);
    require(!renderer.distantCacheStats().active, "Unmasked view retained a now-near chunk");
    viewer::Renderer::checkErrors("sparse scenery capture");
}
enum class Ground { Grid, Water, Unknown };
void checkCachedRidge(viewer::SceneDepthMode mode, Ground ground) {
    auto model=ridgeModel();
    if (ground != Ground::Grid) {
        // Keep all original grid samples, but cut a depression into one
        // triangle with a new vertex, as a water terrain patch can do.
        auto& terrain = model.primitives.front();
        auto& indices = terrain.indices;
        const auto a = indices[0], b = indices[1], c = indices[2];
        auto& vertices = terrain.vertices;
        const auto center = (vertices[a].position + vertices[b].position + vertices[c].position) / 3.f;
        const auto bed = static_cast<std::uint32_t>(vertices.size());
        if (ground == Ground::Water) model.terrainPatch = viewer::Model::TerrainPatch{0,bed,b};
        vertices.push_back({center - glm::vec3(0,3,0), {0,1,0}});
        indices.erase(indices.begin(),indices.begin()+3);
        indices.insert(indices.end(), {a,b,bed, b,c,bed, c,a,bed});
    }
    quad(model,{0,40,-1100},{40,0,0},{0,30,0},{1,0,0,1});
    model.draws.back().name = "building_hidden_roof";
    quad(model,{130,135,-1100},{40,0,0},{0,120,0},{0,1,0,1});
    model.draws.back().name = "building_visible_walls";
    // Inside the first split, but outside it from the next camera position.
    // It must stay live until the capture origin actually moves.
    quad(model,{-40,18,-247},{10,0,0},{0,10,0},{0,0,1,1});
    model.draws.back().name = "building_edge_roof";
    // A second island in the same primitive makes this a chunked draw.
    // The magenta island starts inside the 250 m split and crosses it
    // relative to the moving camera before the next capture.
    quad(model,{24,18,-247},{10,0,0},{0,10,0},{1,0,1,1});
    auto& edge = model.primitives.back();
    for (int i=0; i<4; ++i) {
        auto vertex = edge.vertices[i];
        vertex.position += glm::vec3(500,0,-500);
        edge.vertices.push_back(vertex);
    }
    edge.indices.insert(edge.indices.end(), {4,5,6,4,6,7});
    viewer::TerrainHorizon ridge(model);
    const bool canCullRidge = ground != Ground::Unknown;
    require(ridge.supported() == canCullRidge && ridge.completeGrid() == (ground == Ground::Grid),
            "Unexpected terrain grid eligibility");
    viewer::SceneryOcclusion mask(model);
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.setTerrainMaterial(viewer::TerrainMaterial::Full);
    renderer.setSceneDepthMode(mode);
    renderer.resize(320,180);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    viewer::Camera camera;
    std::vector<std::vector<unsigned char>> reference;
    std::vector<std::size_t> selected;
    for (int pass = 0; pass < 3; ++pass) {
        const bool enabled = pass != 0;
        renderer.setCachedTerrainShader(pass == 2);
        if (ground != Ground::Grid && pass == 2) renderer.setSceneryOcclusion(&mask,viewer::SceneryStage::Merged);
        renderer.setTerrainHorizon(enabled ? &ridge : nullptr);
        renderer.setDistantSceneCache(true);
        renderer.setDistantSceneDistance(250);
        for (int frame=0; frame<6; ++frame) {
            if (frame==5) renderer.setDistantSceneDistance(1000);
            camera.setPosition({float(frame),5,4.f*frame});
            camera.setOrientation(-90.f+frame,0);
            renderer.render(camera,frame/60.,{},frame/60.);
            const auto stats = renderer.distantCacheStats();
            require(stats.active && stats.refreshed == (frame==0 || frame>=4),
                    "Ridge test changed cache refresh cadence");
            require(renderer.sceneStats().horizonBatches == (enabled && canCullRidge && (frame==0 || frame==4) ? 1u : 0u),
                    "Only a ridge drawn into this capture may hide a cached building");
            require(!stats.covered && !stats.hiddenNodes && !stats.hiddenRanges,
                    "Patched terrain must not enable foreground occlusion");
            if (frame<4) require(pixel(camera,{-40,18,-247}).b > 240,
                                 "Movement lost a live building at the cache boundary");
            if (frame<4) {
                const auto color = pixel(camera,{24,18,-247});
                require(color.r > 240 && color.b > 240 && color.g < 10,
                        "A chunk must stay live relative to the capture origin");
            }
            const auto visible = renderer.sceneStats().visible;
            if (!enabled) {
                reference.push_back(pixels(320,180));
                selected.push_back(visible);
            } else {
                require(reference[frame]==pixels(320,180), "Building culling changed a fresh or reused rectangle");
                if (!stats.refreshed)
                    require(visible < selected[frame], "Reuse still selected distant building batches");
                else if (!canCullRidge)
                    require(visible == selected[frame], "Unverified terrain lost buildings during capture");
            }
        }
    }
    if (ground == Ground::Grid) {
        renderer.setDistantSceneDistance(250);
        renderer.setAdaptiveScenery(true);
        camera.setPosition({0,5,0});
        for (int frame = 0; frame <= 5; ++frame) {
            camera.setOrientation(-94.f + frame, 0);
            renderer.render(camera, frame/60., [&] { depthState(mode); }, frame/60.);
            if (frame < 4) continue;
            const auto stats = renderer.distantCacheStats();
            require(stats.expanded && stats.refreshed == (frame == 4), "Expected a predicted capture then reuse");
            require(renderer.sceneStats().horizonBatches == (stats.refreshed ? 1u : 0u),
                    "The live query must preserve horizon rejections from the predicted capture");
            // The 85 m ridge at 590 m hides the wall's centre from a 5 m eye.
            require(pixel(camera, {130,200,-1100}).g > 240, "Lost the distant wall above the ridge");
            require(pixel(camera, {-40,18,-247}).b > 240, "Lost the live roof during prediction");
        }
        std::vector<float> predicted(320*180), ordinary(320*180);
        glReadPixels(0,0,320,180,GL_DEPTH_COMPONENT,GL_FLOAT,predicted.data());
        renderer.setPredictiveScenery(false);
        renderer.render(camera, 5/60., {}, 5/60.);
        require(renderer.distantCacheStats().refreshed && !renderer.distantCacheStats().expanded,
                "Disabling prediction must replace the wide image immediately");
        glReadPixels(0,0,320,180,GL_DEPTH_COMPONENT,GL_FLOAT,ordinary.data());
        require(predicted == ordinary, "Predicting the background must preserve live geometry depth");
    }
    viewer::Renderer::checkErrors("cached terrain horizon");
}

void checkPredictiveCoverage() {
    viewer::DistantSceneCache cache(VIEWER_SHADER_DIR);
    cache.setAdaptive(true);
    viewer::Camera camera;
    camera.setPosition({2354,30,-1250});
    const auto step = [&](int frame, float yaw, bool enabled = true) {
        camera.setOrientation(yaw, -4);
        const auto lens = camera.projection(320.f/180);
        const auto actual = camera.view();
        cache.allowPrediction(enabled);
        cache.update(camera, lens, 320, 180, frame/60., [&](const auto& view, const auto& projection) {
            if (!cache.stats.expanded) return;
            const glm::mat3 rotation = glm::mat3(view) * glm::transpose(glm::mat3(actual));
            for (float x : {-1.f,1.f}) for (float y : {-1.f,1.f}) {
                const auto ray = rotation * glm::vec3(x/lens[0][0], y/lens[1][1], -1);
                const auto clip = projection * glm::vec4(ray,1);
                require(clip.w > std::abs(clip.x) && clip.w > std::abs(clip.y), "Capture missed current corner");
            }
            require(actual != view, "Smooth yaw should lead the live view");
        });
        require(actual == camera.view(), "Prediction changed gameplay aim");
        return cache.stats;
    };
    for (int i = 0; i < 4; ++i) step(i, 178.f+i);
    const auto turn = step(4, 182);
    require(turn.refreshed && turn.expanded, "Smooth turn across yaw wrap must widen the distant view");
    require(!step(5, 183).refreshed, "Covered view should reuse");
    camera.setPosition({2364,30,-1250});
    const auto rapid = step(6, 184);
    require(rapid.refreshed && !rapid.expanded, "Travel must invalidate stale parallax");
    const auto snap = step(7, -55);
    require(snap.refreshed && !snap.expanded, "Abrupt turn needs a fresh unpredicted view");
    require(step(8, -55, false).refreshed, "Restricted views must discard prediction history");
    step(9, -55);
    const auto stationary = step(21, -55);
    require(stationary.refreshed && !stationary.expanded, "Stationary view must expire at ordinary size");
    for (int i = 22; i <= 25; ++i) step(i, -55.f+i-21);
    require(cache.stats.expanded, "Slow turn should re-enable prediction");
    camera.setPosition(camera.position()+glm::vec3(.15f,0,0));
    const auto accelerated = step(26, -50);
    require(accelerated.refreshed && !accelerated.expanded, "Do not retain a wide image at 9 m/s");
    for (int i = 27; i <= 30; ++i) {
        camera.setPosition(camera.position()+glm::vec3(5.f/60,0,0));
        require(!step(i, -50.f+i-26).expanded, "Stay with normal captures at 5 m/s after accelerating");
    }
    for (int i = 31; i <= 34; ++i) {
        camera.setPosition(camera.position()+glm::vec3(3.f/60,0,0));
        step(i, -50.f+i-26);
    }
    require(cache.stats.expanded, "Walking should restore prediction");
    const auto reversal = step(35, -72);
    require(reversal.refreshed && !reversal.expanded, "Leaving the wide image must refresh before its deadline");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    viewer::Renderer::checkErrors("predictive coverage");
}
void checkMovingTrees() {
    viewer::Model model;
    quad(model,{0,0,-1500},{1400,0,0},{0,400,0},{0,0,1,1});
    viewer::TreeLayer trees;
    trees.assets.push_back({"tree",{},billboard_test::asset()});
    // The first crown crosses the capture radius. The second enters the
    // frustum on a turn between refreshes. The last belongs to the far image.
    for (const auto root : {glm::vec3(0,-60,-1035), glm::vec3(600,-60,-400), glm::vec3(-300,-60,-1300)}) {
        const auto transform = glm::scale(glm::translate(glm::mat4(1),root),glm::vec3(30));
        trees.instances.push_back(billboard_test::instance(trees.assets[0].model,transform));
    }
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,&trees);
    renderer.resize(320,180);
    renderer.setShadows(false);
    renderer.setDistantSceneCache(true);
    viewer::Camera camera;
    camera.setPosition({0,0,0});
    camera.setOrientation(-90,0);
    renderer.render(camera,0,{},0);
    require(renderer.distantCacheStats().refreshed && renderer.treeStats().visible == 1,
            "The near pass must retain the crossing crown on refresh");
    camera.setPosition({0,0,15});
    camera.setOrientation(-60,0);
    renderer.render(camera,.02,{},.02);
    require(!renderer.distantCacheStats().refreshed && renderer.treeStats().visible == 2,
            "Moving between captures must use the current frustum and the previous capture origin");
    renderer.render(camera,.08,{},.08);
    require(renderer.distantCacheStats().refreshed && renderer.treeStats().visible == 1,
            "The next refresh must update foreground membership from the new origin");
    viewer::Renderer::checkErrors("moving tree cache");
}
void checkAtlas(viewer::SceneDepthMode mode) {
    viewer::Model model;
    for (int i = -6; i <= 6; ++i)
        quad(model, {512.f*i,0,-3500}, {125,0,0}, {0,130,0}, {1,0,0,1});
    quad(model, {0,0,-150}, {8,0,0}, {0,8,0}, {0,1,0,1});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setSceneDepthMode(mode);
    renderer.resize(320,180);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setDistantSceneDistance(250);
    renderer.setDistantSceneCache(true);
    renderer.setSceneryAtlas(true);
    viewer::Camera camera;
    camera.setPosition({0,0,0});
    camera.setOrientation(-90,0);
    const auto frame = [&] {
        renderer.render(camera, 0, [&] { depthState(mode); }, 0);
        return renderer.distantCacheStats();
    };
    const auto first = frame();
    require(first.atlasUpdates == 8 && first.atlasFallbacks == 5 && renderer.sceneStats().visible == 6,
            "Missing tiles beyond the refresh budget must stay live");
    for (int i = -6; i <= 6; ++i)
        require(pixel(camera, {512.f*i,0,-3500}) == (i ? glm::vec3(255,0,0) : glm::vec3(0,255,0)),
                "Cold-start fallback and cached geometry must be visible behind the near layer");
    require(frame().atlasUpdates == 5 && renderer.sceneStats().visible == 1,
            "Remaining groups must be cached on the next frame");
    require(frame().atlasUpdates == 0 && renderer.distantCacheStats().atlasGroups == 13,
            "A stationary camera must reuse all tiles");
    require(depth(183,90) != (mode == viewer::SceneDepthMode::Reversed32 ? 0 : 1),
            "An atlas tile must publish depth for later geometry");
    camera.setOrientation(-88,0);
    require(!frame().refreshed && pixel(camera, {512,0,-3500}).r == 255, "Turning in place must reuse visible tiles");
    camera.setPosition({700,0,0});
    require(frame().refreshed, "Large sideways movement must refresh the visible tiles");
    camera.cycleViewMode();
    require(!frame().active, "Scoped views must bypass the atlas");
    camera.cycleViewMode();
    camera.cycleViewMode();
    require(frame().refreshed, "Returning from a scope must repopulate the atlas");
    renderer.resize(400,220);
    require(frame().refreshed, "Resolution changes must refresh atlas sampling");
    renderer.setSceneryAtlas(false);
    const auto single = frame();
    require(single.active && single.refreshed && !single.atlasGroups, "Switching back must rebuild the rectangle");
    renderer.setSceneryAtlas(true);
    require(frame().atlasUpdates > 0, "Switching to the atlas must discard old captures");
    renderer.setDistantSceneCache(false);
    require(!frame().active && renderer.sceneStats().visible > 8, "Disabling must restore direct rendering");
    viewer::Renderer::checkErrors("scenery atlas");
}

void checkAtlasOverlap(viewer::SceneDepthMode mode) {
    // The farther group and a movable source overlap a cached red surface.
    // Moving forward turns the red surface into live geometry.
    viewer::Model model;
    quad(model, {0,0,-800}, {110,0,0}, {0,100,0}, {1,0,0,1});
    quad(model, {0,0,-1600}, {400,0,0}, {0,300,0}, {0,0,1,1});
    quad(model, {0,0,-1000}, {55,0,0}, {0,60,0}, {0,1,0,1});
    model.draws.back().horizontalMotionRadius = 1;
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setSceneDepthMode(mode);
    renderer.resize(320,180);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setShadows(false);
    renderer.setDistantSceneDistance(750);
    renderer.setDistantSceneCache(true);
    renderer.setSceneryAtlas(true);
    viewer::Camera camera;
    camera.setOrientation(-90,0);
    for (const float z : {0.f, -2.f, -60.f, -65.f}) {
        camera.setPosition({0,0,z});
        renderer.render(camera, 0, {}, 0);
        const auto stats = renderer.distantCacheStats();
        // The large blue source remains in the broad query even when all
        // its chunks are cached. Count live GL submissions after filtering.
        require(stats.atlasGroups == (z > -50 ? 2 : 1) && renderer.sceneStats().drawCalls == 3 - stats.atlasGroups,
                "The full group must return to the live query when it crosses the cache radius");
        require(pixel(camera, {0,0,-800}) == glm::vec3(255,0,0) &&
                pixel(camera, {360,0,-1600}) == glm::vec3(0,0,255),
                "Packed depth must order overlapping groups against each other and live geometry");
    }
    renderer.setHaze(true);
    renderer.render(camera, 0, {}, 0);
    require(renderer.distantCacheStats().refreshed, "Atmosphere changes must invalidate retained tiles");
    viewer::Renderer::checkErrors("atlas overlap");
}

void run(viewer::SceneDepthMode mode) {
    viewer::Model model;
    quad(model, {0,0,-1500}, {650,0,0}, {0,350,0}, {1,0,0,1});
    quad(model, {0,0,-1700}, {800,0,0}, {0,400,0}, {1,0,1,1});
    quad(model, {1700,0,0}, {0,0,600}, {0,350,0}, {0,0,1,1});
    quad(model, {0,0,1800}, {650,0,0}, {0,350,0}, {1,1,0,1});
    quad(model, {0,0,-500}, {60,0,0}, {0,60,0}, {0,1,0,1});
    quad(model, {0,1700,0}, {650,0,0}, {0,0,650}, {1,1,1,1});
    // A transformed map-wide surface spans both sides of the 1 km boundary.
    quad(model, {0,-200,0}, {2400,0,0}, {0,0,2400}, {0,1,1,1});
    model.draws.back().name = "roads_transformed";
    model.draws.back().transform[3] = {80,0,-70,1};
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setSceneDepthMode(mode);
    renderer.resize(320,180); renderer.setShadows(false); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setDistantSceneCache(true);
    viewer::Camera camera; camera.setPosition({0,0,0}); camera.setOrientation(-90,0);
    renderer.render(camera,0,[&] { depthState(mode); },0);
    require(renderer.distantCacheStats().refreshed && renderer.distantCacheStats().active, "First draw must populate cache");
    const auto center = pixels(320,180);
    const auto index = static_cast<std::size_t>((90*320+160)*3);
    require(center[index] == 0 && center[index+1] == 255, "Near geometry must occlude cached geometry");
    const auto farIndex = static_cast<std::size_t>((90*320+200)*3);
    require(center[farIndex] == 255 && center[farIndex+1] == 0 && center[farIndex+2] == 0,
            "Cache capture must keep the nearer of overlapping distant surfaces");
    const float clear = mode == viewer::SceneDepthMode::Reversed32 ? 0 : 1;
    require(depth(200,90) == clear, "Cached scenery must not publish its proxy depth into the scene");
    require(std::abs(depth(160,90)-clear) > 1e-7f, "Following foreground geometry must write scene depth");
    renderer.render(camera,.001,{},.001);
    require(!renderer.distantCacheStats().refreshed,
            "Stationary reuse must avoid distant redraws");
    camera.setOrientation(0,0); renderer.render(camera,.002,{},.002);
    require(!renderer.distantCacheStats().refreshed && renderer.distantCacheStats().active,
            "A turn must reuse the rectangle and accept gaps until the next refresh");
    camera.setOrientation(-90,0); renderer.render(camera,.003,{},.003);
    require(!renderer.distantCacheStats().refreshed, "Returning must reuse the same captured rectangle");
    renderer.setSky(true);
    renderer.render(camera, .0035, {}, .0035);
    const auto sky = pixels(320,180);
    const auto above = static_cast<std::size_t>((170*320+160)*3);
    require(!renderer.distantCacheStats().refreshed && sky[above] + 30 < center[above],
            "A reused capture must leave the live sky visible above distant scenery");
    require(sky[index+1] == 255 && sky[farIndex] == 255 && sky[farIndex+1] == 0,
            "The live sky must stay behind both foreground and cached surfaces");
    for (const float yaw : {-90.0f,45.0f}) {
        camera.setOrientation(yaw,-5); compare(renderer,camera,.004,320,180);
    }
    camera.setOrientation(45,89); compare(renderer,camera,.005,320,180);
    camera.setOrientation(-90,0); renderer.render(camera,1,{},1);
    camera.setPosition({.1f,0,0}); renderer.render(camera,1.03,{},1.03);
    require(!renderer.distantCacheStats().refreshed, "Small walking movement must wait for scheduled refresh");
    renderer.render(camera,1.067,{},1.067);
    require(renderer.distantCacheStats().refreshed, "15 Hz deadline must refresh position");
    renderer.render(camera,0,{},1.135);
    require(renderer.distantCacheStats().refreshed, "Frozen animation must not freeze the independent scenery clock");
    renderer.render(camera,.5,{},.5);
    require(renderer.distantCacheStats().refreshed, "A reset presentation clock must invalidate cache");
    camera.setPosition({100,0,0}); renderer.render(camera,.501,{},.501);
    require(renderer.distantCacheStats().refreshed, "Teleport must invalidate cache immediately");
    renderer.setAdaptiveScenery(true);
    renderer.render(camera,1,{},1);
    require(renderer.distantCacheStats().refreshed, "Changing refresh policy must start a fresh capture");
    camera.setPosition({100.1f,0,0});
    renderer.render(camera,1.1,{},1.1);
    require(!renderer.distantCacheStats().refreshed, "Subpixel motion should extend the capture interval");
    renderer.render(camera,1.2,{},1.2);
    require(renderer.distantCacheStats().refreshed, "Adaptive capture must cap image age at 200 ms");
    camera.setOrientation(-63,0);
    renderer.render(camera,1.21,{},1.21);
    require(renderer.distantCacheStats().refreshed, "A sharp turn should immediately replace the old view");
    camera.setOrientation(-90,0);
    renderer.setAdaptiveScenery(false);
    renderer.resize(400,240); compare(renderer,camera,.51,400,240);
    for (int scope = 0; scope < 2; ++scope) {
        camera.cycleViewMode(); renderer.render(camera,.52 + scope*.001,{},.52 + scope*.001);
        require(!renderer.distantCacheStats().active, "Magnified scopes must use direct geometry");
        compare(renderer,camera,.53 + scope*.001,400,240);
    }
    {
        viewer::Model nearOnly;
        quad(nearOnly,{0,0,-500},{60,0,0},{0,60,0},{0,1,0,1});
        viewer::Renderer emptyCache(nearOnly,VIEWER_SHADER_DIR);
        emptyCache.setSceneDepthMode(mode);
        emptyCache.resize(320,180); emptyCache.setShadows(false);
        emptyCache.setDistantSceneCache(true);
        viewer::Camera walking; walking.setPosition({0,0,0}); walking.setOrientation(-90,0);
        emptyCache.render(walking,0,{},0);
        require(!emptyCache.distantCacheStats().active && emptyCache.sceneStats().drawCalls == 1,
                "A near-only view must bypass cache allocation and composition");
        walking.setPosition({0,0,2000}); emptyCache.render(walking,.01,{},.01);
        require(emptyCache.distantCacheStats().refreshed && emptyCache.distantCacheStats().active,
                "Moving into a view with distant work must activate the cache");
        walking.setPosition({0,0,0}); emptyCache.render(walking,.02,{},.02);
        require(!emptyCache.distantCacheStats().active && emptyCache.sceneStats().drawCalls == 1,
                "Returning to a near-only view must restore direct rendering");
    }
    if (mode == viewer::SceneDepthMode::Reversed32) {
        viewer::Model closeSurfaces;
        quad(closeSurfaces,{0,0,-1500.001f},{650,0,0},{0,350,0},{1,0,1,1});
        quad(closeSurfaces,{0,0,-1500},{650,0,0},{0,350,0},{1,0,0,1});
        viewer::Renderer precise(closeSurfaces,VIEWER_SHADER_DIR);
        precise.setSceneDepthMode(mode); precise.resize(320,180); precise.setShadows(false);
        precise.setHaze(false); precise.setGroundFog(false); precise.setDistantSceneCache(true);
        viewer::Camera view; view.setPosition({0,0,0}); view.setOrientation(-90,0);
        precise.render(view,0,{},0);
        const auto image = pixels(320,180);
        require(image[index] == 255 && image[index+1] == 0 && image[index+2] == 0,
                "Reversed cache capture must resolve distant surfaces separated by one millimeter");
        compare(precise,view,.001,320,180);
        // Change the convention while the rectangle is reusable and its size is
        // unchanged. Private capture depth must be reallocated and refreshed.
        precise.setSceneDepthMode(viewer::SceneDepthMode::Conventional24);
        precise.render(view,.002,[&] { depthState(viewer::SceneDepthMode::Conventional24); },.002);
        require(precise.distantCacheStats().refreshed, "Changing capture depth convention must refresh the cache");
        precise.setSceneDepthMode(mode);
        precise.render(view,.003,[&] { depthState(mode); },.003);
        require(precise.distantCacheStats().refreshed, "Returning to reversed depth must refresh the cache");
        const auto restored = pixels(320,180);
        require(restored[index] == 255 && restored[index+1] == 0 && restored[index+2] == 0,
                "Reallocated reversed cache must retain millimeter depth precision");
    }
    viewer::Renderer::checkErrors("distant cache regression");
}
}
int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(400,240,"Distant cache regression",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result = 0;
    try {
        checkPredictiveCoverage();
        checkMovingTrees();
        const bool reversed = viewer::sceneClipControl() != nullptr;
        for (const auto mode : {viewer::SceneDepthMode::Conventional24, viewer::SceneDepthMode::Conventional32,
                               viewer::SceneDepthMode::Reversed32}) {
            if (mode == viewer::SceneDepthMode::Reversed32 && !reversed) continue;
            run(mode);
            checkBatchedTown(mode);
            checkLiveTown(mode);
            checkTerrainOrder(mode);
            checkAtlas(mode);
            checkAtlasOverlap(mode);
            for (const auto ground : {Ground::Grid, Ground::Water, Ground::Unknown})
                checkCachedRidge(mode,ground);
            checkSparseCapture(mode);
        }
        std::cout << "Distant cache rendering passed (" << glGetString(GL_RENDERER) << ")\n";
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
