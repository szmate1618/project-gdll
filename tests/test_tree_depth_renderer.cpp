#include "renderer.hpp"
#include "interior_fixture.hpp"
#include "tree_billboard_fixture.hpp"
#include <GLFW/glfw3.h>
#include <array>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
constexpr int width = 320, height = 240;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::vector<unsigned char> pixels() {
    std::vector<unsigned char> result(width*height*3);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,result.data());
    return result;
}
viewer::Model maskCard() {
    viewer::Model model;
    viewer::Material material;
    material.unlit = true; material.doubleSided = true; material.alphaMode = "MASK";
    material.baseColorTexture = 0;
    model.materials.push_back(material);
    viewer::ImageData image; image.width = image.height = 2;
    image.rgba = {255,255,255,0, 255,255,255,255, 255,255,255,255, 255,255,255,255};
    model.images.push_back(image);
    viewer::Texture texture; texture.image = 0; texture.minFilter = texture.magFilter = GL_NEAREST;
    model.textures.push_back(texture);
    viewer::Primitive mesh; mesh.material = 0;
    const std::array<glm::vec2,4> corners{{{-1,-1},{1,-1},{1,1},{-1,1}}};
    for (const auto corner : corners) {
        viewer::Vertex vertex; vertex.position = {corner.x*3,3+corner.y*3,0};
        vertex.normal = {0,0,1}; vertex.uv = corner*.5f+.5f;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0,1,2,0,2,3};
    model.primitives.push_back(mesh); model.draws.push_back({0,glm::mat4(1),"card"});
    return model;
}
void check(viewer::Model model, glm::mat4 far, glm::mat4 near, viewer::Camera camera,
           viewer::TreeBillboardMode mode) {
    viewer::TreeLayer trees; trees.assets.push_back({"test",{},std::move(model)});
    trees.instances.push_back(billboard_test::instance(trees.assets[0].model,far));
    trees.instances.push_back(billboard_test::instance(trees.assets[0].model,near));
    viewer::Renderer renderer({},VIEWER_SHADER_DIR,&trees); renderer.resize(width,height);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.setTreeCanopyShading(false);
    renderer.setShadows(false);
    GLuint query; glGenQueries(1,&query);
    const auto renderSamples = [&](bool ordering) {
        renderer.setTreeDepthOrdering(ordering);
        glBeginQuery(GL_SAMPLES_PASSED,query);
        renderer.render(camera);
        glEndQuery(GL_SAMPLES_PASSED);
        GLuint samples = 0; glGetQueryObjectuiv(query,GL_QUERY_RESULT,&samples);
        return samples;
    };
    const auto oldSamples = renderSamples(false);
    const auto before = pixels(); const auto stats = renderer.treeStats();
    const auto newSamples = renderSamples(true);
    require(pixels()==before, "Depth ordering changed alpha holes or opaque foliage pixels");
    require(newSamples < oldSamples, "Near-first instances did not reduce depth-passing overdraw");
    const auto& after = renderer.treeStats();
    require(after.visible==stats.visible && after.drawCalls==stats.drawCalls && after.triangles==stats.triangles,
            "Depth ordering changed visibility, geometry or draw count");
    require((mode==viewer::TreeBillboardMode::Full && after.fullDetail==2) ||
            (mode==viewer::TreeBillboardMode::Side && after.sideBillboards==2) ||
            (mode==viewer::TreeBillboardMode::Top && after.topBillboards==2), "Fixture selected wrong tree LoD group");
    for (int scope=0;scope<3;++scope) {
        renderer.setShadows(true);
        renderer.setTreeDepthOrdering(false); renderer.render(camera); const auto original=pixels();
        const auto originalStats=renderer.treeStats();
        renderer.setTreeDepthOrdering(true); renderer.render(camera);
        require(pixels()==original, "Depth ordering changed scope or shadow output");
        require(renderer.treeStats().drawCalls==originalStats.drawCalls, "Ordering added scope draws");
        camera.cycleViewMode();
    }
    require(trees.instances[0].transform==far && trees.instances[1].transform==near,
            "Depth ordering changed authoritative transforms");
    viewer::Renderer::checkErrors("near-first tree depth ordering");
    glDeleteQueries(1,&query);
}
void checkDenseCards() {
    // Two differently coloured cards occupy the same plane. Repeating a
    // farther card behind their alpha holes must leave the image unchanged.
    viewer::TreeLayer trees;
    trees.assets.push_back({"red",{},maskCard()});
    trees.assets.push_back({"green",{},maskCard()});
    trees.assets[0].model.materials[0].baseColor = {1,.1f,.1f,1};
    trees.assets[1].model.materials[0].baseColor = {.1f,1,.1f,1};
    const auto near = glm::translate(glm::mat4(1),{0,0,-8});
    auto card = billboard_test::instance(trees.assets[0].model,near);
    trees.instances.push_back(card);
    card.asset = 1;
    trees.instances.push_back(card);
    // Populate all three depth groups. The last full card and the distant
    // billboard should appear only in the color pass.
    for (const auto offset : {glm::vec3(6,0,-24), glm::vec3(-12,0,-72)})
        trees.instances.push_back(billboard_test::instance(trees.assets[0].model,glm::translate(glm::mat4(1),offset)));
    trees.assets.push_back({"distant",{},billboard_test::asset()});
    auto distant = billboard_test::instance(trees.assets[2].model,glm::translate(glm::mat4(1),{20,0,-150}));
    distant.asset = 2;
    trees.instances.push_back(distant);
    const auto far = glm::translate(glm::mat4(1),{-3,0,-40});
    const auto background = billboard_test::instance(trees.assets[0].model,far);
    trees.instances.push_back(background);
    auto sparseTrees = trees;
    trees.instances.insert(trees.instances.end(),2100,background);
    viewer::Renderer sparse({},VIEWER_SHADER_DIR,&sparseTrees,nullptr,nullptr,nullptr,true);
    viewer::Renderer dense({},VIEWER_SHADER_DIR,&trees,nullptr,nullptr,nullptr,true);
    viewer::Camera camera;
    camera.setPosition({0,3,0});
    camera.setOrientation(-90,0);
    for (auto* renderer : {&sparse,&dense}) {
        renderer->resize(width,height);
        renderer->setTreeCanopyShading(false);
        renderer->setShadows(false);
        viewer::WeatherState weather;
        weather.wind = 1.f;
        renderer->setWeather(weather);
    }
    const auto checkGroups = [&] {
        const auto& stats = dense.treeStats();
        require(stats.visible==trees.instances.size() && stats.sideBillboards==1 &&
                stats.colorTriangles()==2*trees.instances.size(), "Depth grouping omitted visible color geometry");
        require(stats.depthTriangles==2*(trees.instances.size()-2),
                "Tree prepass duplicated a group or included distant cards");
        // Three red groups, one green group, three color draws.
        require(stats.drawCalls==7, "Tree depth groups were not batched by asset and distance");
        require(sparse.treeStats().drawCalls==3, "Sparse reference should only draw color");
    };
    for (auto mode : {viewer::SceneDepthMode::Conventional24,viewer::SceneDepthMode::Conventional32,
                      viewer::SceneDepthMode::Reversed32}) {
        if (mode==viewer::SceneDepthMode::Reversed32 && !dense.reversedDepthSupported()) continue;
        const auto capture = [&](viewer::Renderer& renderer) {
            renderer.setSceneDepthMode(mode);
            renderer.render(camera,2);
            std::vector<float> depth(width*height);
            glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
            return std::make_pair(pixels(),std::move(depth));
        };
        const auto reference = capture(sparse);
        require(capture(dense)==reference, "Dense cards changed a depth tie, alpha hole or wind displacement");
        checkGroups();
        sparse.setNight(true);
        dense.setNight(true);
        dense.setFlashlight(true);
        sparse.setFlashlight(true);
        const auto night = capture(sparse);
        require(capture(dense)==night && capture(dense)==night,
                "Streamed depth changed night lighting, depth ties or masked foliage");
        checkGroups();
        // A cut must never draw last frame's trees or reuse their depth.
        camera.setOrientation(90,0);
        require(capture(dense)==capture(sparse) && dense.treeStats().visible==0,
                "Previous tree occluders survived a camera cut");
        camera.setOrientation(-90,0);
        require(capture(sparse)==night && capture(dense)==night && dense.treeStats().depthTriangles==0,
                "A turn reused old night depth or culled newly revealed trees");
        require(capture(dense)==night, "Restoring the streamed depth pass changed the image");
        checkGroups();
        sparse.setFlashlight(false);
        dense.setFlashlight(false);
        sparse.setNight(false);
        dense.setNight(false);
        GLboolean color[4];
        glGetBooleanv(GL_COLOR_WRITEMASK,color);
        require(color[0] && color[1] && color[2] && color[3] && !glIsEnabled(GL_POLYGON_OFFSET_FILL),
                "Tree prepass leaked colour mask or polygon offset");
    }
    camera.setPosition({0,3,200});
    dense.render(camera,2);
    require(dense.treeStats().fullDetail==trees.instances.size()-1 && dense.treeStats().drawCalls==3 &&
            dense.treeStats().depthTriangles==0,
            "Distant authored cards alone triggered the extra depth pass");
    viewer::Renderer::checkErrors("dense tree depth pass");
}
void checkForestEdge() {
    // Both positions see the same 24 cards. One root crosses the 80 m
    // density boundary but stays outside the 64 m depth budget.
    viewer::TreeLayer trees;
    trees.assets.push_back({"edge",{},maskCard()});
    const auto card = [&](float z) {
        return billboard_test::instance(trees.assets[0].model,glm::translate(glm::mat4(1),{0,0,z}));
    };
    trees.instances.assign(23,card(-24));
    trees.instances.push_back(card(-79));
    viewer::Renderer renderer({},VIEWER_SHADER_DIR,&trees);
    renderer.resize(width,height);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setOrientation(-90,0);
    for (float z : {0.f,2.f,0.f}) {
        camera.setPosition({0,3,z});
        renderer.setTreeDepthOrdering(false);
        renderer.render(camera);
        const auto reference=pixels();
        require(renderer.treeStats().triangles==48, "Unordered small batch should only draw color");
        renderer.setTreeDepthOrdering(true);
        renderer.render(camera);
        const auto& stats=renderer.treeStats();
        require(stats.visible==24 && stats.colorTriangles()==48 && pixels()==reference,
                "Changing local tree density changed color or visibility");
        require(stats.depthTriangles==(z==0 ? 46u : 0u),
                "Local tree density or the depth budget used the wrong roots");
    }
    viewer::Renderer::checkErrors("forest edge density threshold");
}

void checkBillboardDepth() {
    // Many overlapping distant billboards with no nearby tree to hide them.
    viewer::TreeLayer trees;
    trees.assets.push_back({"distant", {}, billboard_test::asset()});
    const auto& asset = trees.assets.front().model;
    for (int row = 0; row < 64; ++row) {
        // Half of the rows fall beyond the optional 250 m scenery cache.
        const float z = -120.f - 2.f * row - (row >= 32 ? 150.f : 0.f);
        for (int column = -16; column < 16; ++column) {
            const auto pose = glm::translate(glm::mat4(1), {2.f * column, 0, z});
            trees.instances.push_back(billboard_test::instance(asset, pose));
        }
    }
    viewer::Renderer renderer({}, VIEWER_SHADER_DIR, &trees);
    renderer.resize(width, height);
    renderer.setSky(true);
    renderer.setShadows(false);
    renderer.setFlashlight(false);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    viewer::Camera camera;
    camera.setPosition({0, 2, 0});
    camera.setOrientation(-90, 0);
    const auto draw = [&](bool ordered) {
        renderer.setTreeDepthOrdering(ordered);
        renderer.render(camera);
        std::vector<float> depth(width * height);
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        return std::make_pair(pixels(), std::move(depth));
    };
    renderer.setDistantSceneDistance(250);
    for (bool cache : {false, true}) {
        renderer.setDistantSceneCache(cache);
        const auto reference = draw(false);
        const auto& stats = renderer.treeStats();
        const auto visible = cache ? trees.instances.size() / 2 : trees.instances.size();
        require(stats.sideBillboards == visible && !stats.depthTriangles,
                "Expected a colour-only column of side billboards");
        require(draw(true) == reference, "Masking overlapping billboards changed the colour or final depth");
        require(stats.sideBillboards == visible && stats.depthTriangles == stats.colorTriangles() && stats.drawCalls == 2,
                "Expected one shared billboard mask and one colour draw");
    }
    viewer::Renderer::checkErrors("billboard depth");
}

void checkTerrainBehindCards() {
    viewer::Model model;
    model.materials.resize(2);
    model.materials.front().baseColor = {.1f,.4f,.1f,1};
    model.materials.back().baseColor = {.8f,.1f,.1f,1};
    // Span more than 256 m to exercise the chunked daylight terrain shader.
    interior_fixture::quad(model,{-60,0,-150},{-60,0,150},{60,0,150},{60,0,-150},"terrain");
    // The wall and the cards meet the ground and share a plane. The wall
    // must keep its original priority, including above the hole in the mask.
    interior_fixture::quad(model,{-1,0,-6},{1,0,-6},{1,2,-6},{-1,2,-6},"building_test_walls");
    model.primitives.back().material = 1;
    interior_fixture::bounds(model);
    viewer::TreeLayer trees;
    trees.assets.push_back({"mask",{},maskCard()});
    const auto card = billboard_test::instance(trees.assets.front().model,
        glm::translate(glm::mat4(1),{0,0,-6}));
    trees.instances.assign(24,card);
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,&trees);
    renderer.resize(width,height);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setPosition({0,3,0});
    camera.setOrientation(-90,-12);
    GLuint query;
    glGenQueries(1,&query);
    const auto capture = [&](viewer::BeforeTerrain order, GLuint& samples) {
        renderer.setBeforeTerrain(order);
        glBeginQuery(GL_SAMPLES_PASSED,query);
        renderer.render(camera);
        glEndQuery(GL_SAMPLES_PASSED);
        glGetQueryObjectuiv(query,GL_QUERY_RESULT,&samples);
        std::vector<float> depth(width*height);
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
        return std::make_pair(pixels(),std::move(depth));
    };
    for (auto mode : {viewer::SceneDepthMode::Conventional24,viewer::SceneDepthMode::Conventional32,
                      viewer::SceneDepthMode::Reversed32}) {
        if (mode==viewer::SceneDepthMode::Reversed32 && !renderer.reversedDepthSupported()) continue;
        renderer.setSceneDepthMode(mode);
        GLuint before,after;
        const auto reference = capture({},before);
        const auto stats = renderer.treeStats();
        require(!renderer.sceneStats().earlyTreeDepth && stats.depthTriangles>0,
                "Reference must draw the leaf masks after terrain");
        require(capture(viewer::treesBeforeShading,after)==reference,
                "Early leaf masks changed terrain through a hole, a wall tie or camera depth");
        require(renderer.sceneStats().earlyTreeDepth && !renderer.sceneStats().deferredTerrain,
                "Expected the tree depth pass before direct terrain");
        require(after<before, "Direct terrain should reject samples behind leaves");
        require(stats.drawCalls==renderer.treeStats().drawCalls && stats.triangles==renderer.treeStats().triangles,
                "Moving the depth pass must not submit extra cards");
    }
    glDeleteQueries(1,&query);
    renderer.setTreeDepthOrdering(false);
    renderer.render(camera);
    require(!renderer.sceneStats().earlyTreeDepth && !renderer.treeStats().depthTriangles,
            "Unordered small batches should keep the colour-only pass");
    viewer::Renderer::checkErrors("terrain behind masked cards");
}
void checks() {
    checkDenseCards();
    checkForestEdge();
    checkBillboardDepth();
    checkTerrainBehindCards();
    viewer::Camera camera; camera.setPosition({0,3,0}); camera.setOrientation(-90,0);
    check(maskCard(),glm::translate(glm::mat4(1),{0,0,-40}),
          glm::scale(glm::translate(glm::mat4(1),{0,0,-8}),{-1,1,1}), camera,viewer::TreeBillboardMode::Full);
    camera.setPosition({0,10,0});
    check(billboard_test::asset(),glm::scale(glm::translate(glm::mat4(1),{0,0,-200}),glm::vec3(5)),
          glm::scale(glm::translate(glm::mat4(1),{0,0,-120}),glm::vec3(5)),camera,viewer::TreeBillboardMode::Side);
    camera.setPosition({0,300,0}); camera.setOrientation(-90,-89);
    check(billboard_test::asset(),glm::scale(glm::mat4(1),glm::vec3(5)),
          glm::scale(glm::translate(glm::mat4(1),{0,140,0}),glm::vec3(5)),camera,viewer::TreeBillboardMode::Top);
}
} // namespace
int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3); glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(width,height,"Tree depth order",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); int result=0;
    try { viewer::initializeOpenGL(); checks(); std::cout << "Tree depth ordering and grouped masked depth draws passed\n"; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; result=1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
