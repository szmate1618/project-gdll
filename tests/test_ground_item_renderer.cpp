#include "loadout_ids.hpp"
#include "renderer.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "inventory/crafted_item.hpp"
#include "liquid_renderer.hpp"
#include "liquid_effects.hpp"
#include "vehicle_layer.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
std::vector<unsigned char> pixels() {
    std::vector<unsigned char> data(800*600*3);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,800,600,GL_RGB,GL_UNSIGNED_BYTE,data.data());
    return data;
}
void verifyFirearmFinish(const std::filesystem::path& root, const viewer::Model& floor,
                          const std::array<viewer::Model,viewer::weaponIds.size()>& models) {
    viewer::Renderer renderer(floor,root/"shaders");
    renderer.resize(800,600);
    renderer.setShadows(false);
    renderer.setNight(true);
    renderer.setFlashlight(true);
    viewer::GroundItems source(std::make_shared<viewer::PhysicsWorld>());
    source.setModels(models);
    renderer.setGroundItems(source,models);
    // Shine the centre of the beam onto the flat side of the receiver.
    viewer::Camera camera;
    camera.setPosition({1,.7f,0});
    camera=camera.aimed({-1,0,0});
    renderer.render(camera);
    const auto background=pixels();
    for (std::size_t slot : {0,1}) {
        const auto item=viewer::loadItem(root/"storage/weapons",viewer::weaponIds[slot]);
        const auto id=source.add(item,0,viewer::WeaponItem{slot,1,0},{0,.7f,0});
        renderer.render(camera);
        const auto image=pixels();
        int steel=0, white=0;
        for (std::size_t i=0;i<image.size();i+=3) {
            if (std::abs(int(image[i+1])-background[i+1])<20) continue;
            if (image[i+1]>80 && image[i+2]>image[i]) ++steel;
            if (std::min({image[i],image[i+1],image[i+2]})>225) ++white;
        }
        std::cout << item.id() << " flashlight pixels: steel=" << steel << " white=" << white << '\n';
        require(steel>500 && white<steel/100,"Flashlight washed out the ground firearm finish");
        source.erase(id);
    }
    require(glGetError()==GL_NO_ERROR,"Ground firearm lighting generated an OpenGL error");
}
// Race scenes have no forest or crowd draws to initialize prop state.
// Measure only item pixels so a lit floor cannot hide an unlit item.
void verifyItemLighting(const std::filesystem::path& root,const viewer::Model& floor,
    const std::array<viewer::Model,viewer::weaponIds.size()>& models,const char* id,
    viewer::SceneDepthMode mode,bool shadows,const std::string& capture) {
    viewer::Renderer race(floor,root/"shaders");
    race.resize(800,600); race.setSceneDepthMode(mode); race.setShadows(shadows); race.setHaze(false); race.setGroundFog(false);
    viewer::GroundItems source(std::make_shared<viewer::PhysicsWorld>());
    viewer::GroundItems absent(std::make_shared<viewer::PhysicsWorld>());
    source.add(viewer::loadItem(root/"storage/items",id),0,{}, {0,.7f,0});
    viewer::Camera eye; eye.setPosition({.8f,1,2}); eye=eye.aimed(glm::vec3(0,.7f,0)-eye.position());
    race.setFlashlight(false); race.setGroundItems(absent,models); race.render(eye); const auto background=pixels();
    race.setGroundItems(source,models); race.render(eye); const auto daylight=pixels();
    if (!capture.empty() && !shadows && mode==viewer::SceneDepthMode::Conventional24)
        race.writeScreenshot(capture+"-"+id+"-day.ppm");
    // Measure sunlight before adding the car, whose lamps now work all day.
    viewer::SunLighting sunlight;
    sunlight.skyAmbient=sunlight.groundAmbient=glm::vec3(0);
    sunlight.direction=glm::normalize(eye.position()-glm::vec3(0,.7f,0));
    race.setLighting(sunlight); race.render(eye); const auto sunFacing=pixels();
    sunlight.direction=-sunlight.direction;
    race.setLighting(sunlight); race.render(eye); const auto sunAway=pixels();
    race.setLighting({});
    race.setNight(true); race.render(eye); const auto night=pixels();
    if (!capture.empty() && !shadows && mode==viewer::SceneDepthMode::Conventional24)
        race.writeScreenshot(capture+"-"+id+"-night.ppm");
    race.setFlashlight(true); race.render(eye); const auto beam=pixels();
    if (!capture.empty() && !shadows && mode==viewer::SceneDepthMode::Conventional24)
        race.writeScreenshot(capture+"-"+id+"-flashlight.ppm");
    race.setFlashlight(false);
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>());
    cars.add({0,.7f,5}); race.updateVehicles(cars,0); race.render(eye); const auto headlights=pixels();
    if (!capture.empty() && !shadows && mode==viewer::SceneDepthMode::Conventional24)
        race.writeScreenshot(capture+"-"+id+"-headlights.ppm");
    if (std::string(id)=="broom") {
        // The middle of the wooden shaft is fully inside both beams.
        const auto center = 3*(300*800+400);
        for (const auto* lit : {&beam,&headlights})
            require((*lit)[center] > (*lit)[center+2]+30 && (*lit)[center] > daylight[center],
                    "Close beams washed the brown broom handle out to white");
    }
    double daySum=0,nightSum=0,beamSum=0,headlightSum=0,sunFacingSum=0,sunAwaySum=0; std::size_t count=0;
    for (std::size_t i=0;i<daylight.size();i+=3) {
        if (std::abs(int(daylight[i])-background[i])+std::abs(int(daylight[i+1])-background[i+1])+
            std::abs(int(daylight[i+2])-background[i+2])<=24) continue;
        ++count;
        for (std::size_t channel=0;channel<3;++channel) {
            daySum+=daylight[i+channel]; nightSum+=night[i+channel]; beamSum+=beam[i+channel];
            headlightSum+=headlights[i+channel]; sunFacingSum+=sunFacing[i+channel]; sunAwaySum+=sunAway[i+channel];
        }
    }
    require(count>150,"Lighting fixture did not expose enough item pixels");
    std::cout<<id<<" lighting: day="<<daySum/(3*count)<<" night="<<nightSum/(3*count)
             <<" flashlight="<<beamSum/(3*count)<<" headlights="<<headlightSum/(3*count)<<'\n';
    require(daySum>nightSum+count*30,"Ground item did not follow day/night lighting");
    require(beamSum>nightSum+count*60,"Ground item did not receive the flashlight");
    require(headlightSum>nightSum+count*60,"Ground item did not receive vehicle headlights");
    require(sunFacingSum>sunAwaySum+count*60,"Ground item did not follow the sun direction");
    require(glGetError()==GL_NO_ERROR,"Item lighting generated an OpenGL error");
}

}
int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(800,600,"Ground items",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    try {
        viewer::initializeOpenGL();
        const std::filesystem::path root(VIEWER_ITEM_ROOT);
        auto inventory=viewer::loadPlayerInventory(root);
        auto floor=viewer::BoxLayer::unitCube();
        floor.materials[0].baseColor={.55f,.55f,.55f,1};
        floor.draws.push_back({0,glm::scale(glm::mat4(1),glm::vec3(8,.1f,8)),"floor"});
        floor.boundsMin={-4,-.05f,-4}; floor.boundsMax={4,.05f,4};
        std::array<viewer::Model,viewer::weaponIds.size()> models;
        for (std::size_t i=0; i<models.size(); ++i)
            models[i]=viewer::loadModel(std::filesystem::path(VIEWER_WEAPON_ASSETS)/(std::string(viewer::weaponIds[i])+".glb"));
        verifyFirearmFinish(root,floor,models);
        for (const auto mode : {viewer::SceneDepthMode::Conventional24,viewer::SceneDepthMode::Reversed32})
            for (const bool shadows : {false,true})
                for (const auto* id : {"broom","gasoline_can"})
                    verifyItemLighting(root,floor,models,id,mode,shadows,argc>1 ? argv[1] : "");

        viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
        ground.setModels(models);
        viewer::Renderer renderer(floor,root/"shaders");
        renderer.resize(800,600); renderer.setShadows(false); renderer.setHaze(false); renderer.setGroundFog(false);
        renderer.setFlashlight(false); renderer.setGroundItems(ground,models);
        // Individual rounds need a close view; their geometry is centimetres wide.
        viewer::Camera camera; camera.setPosition({-.25f,.15f,.16f});
        camera=camera.aimed(glm::vec3(-.25f,.1f,0)-camera.position());
        renderer.render(camera); const auto empty=pixels();
        renderer.warmMaterials(camera, floor);
        renderer.render(camera);
        require(ground.count() == 0 && pixels() == empty, "Interior warm-up left a visible or physical item");
        ground.add(*inventory.find(loadoutId("pistol_rounds_1")),23,{}, {-.25f,.1f,0});
        renderer.render(camera); const auto ammo=pixels();
        camera.setPosition({0,.9f,1.2f}); camera.setOrientation(-90,-33);
        renderer.render(camera); const auto beforeWeapon=pixels();
        ground.add(*inventory.find(loadoutId("pistol")),0,viewer::WeaponItem{0,7,0},{.25f,.15f,0});
        renderer.render(camera); const auto weapon=pixels();
        const auto changed=[](const auto& a,const auto& b) {
            std::size_t count=0;
            for (std::size_t i=0;i<a.size();i+=3)
                if (std::abs(int(a[i])-b[i])+std::abs(int(a[i+1])-b[i+1])+std::abs(int(a[i+2])-b[i+2])>12) ++count;
            return count;
        };
        require(changed(empty,ammo)>100,"Dropped ammo did not render");
        require(changed(beforeWeapon,weapon)>100,"Dropped weapon model did not render");
        ground.add(*inventory.find(loadoutId("stake")),0,viewer::WeaponItem{viewer::stakeSlot,0,0},
                   {0,.65f,-.25f}, {}, glm::angleAxis(glm::radians(65.f),glm::vec3(1,0,0)));
        renderer.render(camera);
        require(changed(weapon,pixels())>100,"Stake model did not render");
        viewer::GroundItems materials(std::make_shared<viewer::PhysicsWorld>());
        renderer.setGroundItems(materials,models);
        camera.setPosition({0,.9f,1.6f}); camera.setOrientation(-90,-25);
        renderer.render(camera);
        auto beforeItem=pixels();
        const std::array<const char*,4> ids{"duct_tape","wire_spool","nail","broom"};
        const std::array<glm::vec3,4> positions{{{.1f,.06f,.3f},{.4f,.06f,.3f},{.7f,.055f,.3f},{-.45f,.65f,-.25f}}};
        for (std::size_t index=0; index<ids.size(); ++index) {
            const auto item=viewer::loadItem(root/"storage/items",ids[index]);
            materials.add(item,item.inventory().stackable ? 1 : 0,{},positions[index]);
            renderer.render(camera); const auto current=pixels();
            require(changed(beforeItem,current)>(index==2 ? 5u : 25u),"A configured crafting item model did not render");
            beforeItem=current;
        }

        // Binding intersections use the ordinary world pass, including when no
        // equippable items exist. Their invisible planes have no rendered mesh.
        viewer::GroundItems bindings(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems replacement(std::make_shared<viewer::PhysicsWorld>());
        const auto verifyBindings=[&](viewer::SceneDepthMode depthMode) {
            renderer.setSceneDepthMode(depthMode);
            renderer.setGroundItems(bindings,models);
            bindings.setBindingLines({});
            renderer.render(camera); const auto unmarked=pixels();
            const std::vector<glm::vec3> first{{-.65f,.05f,.1f},{.65f,.05f,.1f}};
            bindings.setBindingLines(first);
            renderer.render(camera); const auto marked=pixels();
            require(changed(unmarked,marked)>150,"Surface binding intersection lines did not render in gameplay");
            bindings.setBindingLines({{-.65f,.05f,-.3f},{.65f,.05f,-.3f}});
            renderer.render(camera);
            require(changed(marked,pixels())>150,"Changed binding intersections retained old line endpoints");
            bindings.setBindingLines({{-.65f,-.1f,.1f},{.65f,-.1f,.1f}});
            renderer.render(camera);
            require(changed(unmarked,pixels())==0,"Binding intersection lines drew through opaque scene geometry");
            bindings.setBindingLines(first);
            renderer.render(camera);
            bindings.setBindingLines({});
            renderer.render(camera);
            require(changed(unmarked,pixels())==0,"Cleared binding intersections left stale lines");
            bindings.setBindingLines(first);
            renderer.render(camera);
            renderer.setGroundItems(replacement,models);
            renderer.render(camera);
            require(changed(unmarked,pixels())==0,"Replacing the ground source retained its binding intersections");
        };
        verifyBindings(viewer::SceneDepthMode::Conventional24);
        if (renderer.reversedDepthSupported()) verifyBindings(viewer::SceneDepthMode::Reversed32);

        // A lifted prop can retain its source visuals without a melee grip.
        // Use two colored triangles with a large empty gap inside one physical
        // box: drawing the collider instead would fill that entire gap.
        viewer::CraftedItemData meshData;
        meshData.id=1; meshData.prototype="synthetic_prop";
        meshData.name="Lifted colored prop"; meshData.acoustics="crate";
        meshData.width=meshData.height=2; meshData.tags={"wood"};
        viewer::ItemModelPart collider;
        collider.name="physical_box"; collider.material="wood"; collider.size={.8f,.8f,.08f}; collider.color={1,1,1};
        meshData.model.parts.push_back(collider);
        const auto triangle=[&](float x,glm::vec3 color) {
            for (const auto point : {glm::vec3(x-.16f,-.3f,.02f),glm::vec3(x+.16f,-.3f,.02f),glm::vec3(x,.3f,.02f)})
                meshData.model.mesh.push_back({point,{0,0,1},color});
        };
        triangle(-.2f,{1,.02f,.02f}); triangle(.2f,{.02f,.02f,1});
        const auto custom=viewer::restoreCraftedItem(viewer::captureCraftedItem(viewer::restoreCraftedItem(meshData)));
        require(custom.grips().empty() && custom.inventory().model.mesh.size()==6 && custom.hasTag("wood"),
                "An ungripped custom prop lost its visual/material metadata during restoration");
        auto whiteData=viewer::captureCraftedItem(custom);
        for (auto& vertex:whiteData.model.mesh) vertex.color={1,1,1};
        const auto white=viewer::restoreCraftedItem(whiteData);
        auto boxData=whiteData; boxData.model.mesh.clear();
        const auto physical=viewer::restoreCraftedItem(boxData);
        auto recoloredData=meshData;
        for (auto& vertex:recoloredData.model.mesh) vertex.color={.02f,1,.02f};
        const auto recolored=viewer::restoreCraftedItem(recoloredData);
        viewer::GroundItems customSource(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems whiteSource(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems physicalSource(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems recoloredSource(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems hiddenSource(std::make_shared<viewer::PhysicsWorld>());
        customSource.add(custom,0,{}, {0,.6f,0}); whiteSource.add(white,0,{}, {0,.6f,0});
        physicalSource.add(physical,0,{}, {0,.6f,0}); recoloredSource.add(recolored,0,{}, {0,.6f,0});
        hiddenSource.add(custom,0,{}, {0,-.5f,0});
        camera.setPosition({0,.6f,2}); camera.setOrientation(-90,0);
        const auto verifyCustomMesh=[&](viewer::SceneDepthMode depthMode) {
            renderer.setSceneDepthMode(depthMode);
            renderer.setGroundItems(replacement,models); renderer.render(camera); const auto backdrop=pixels();
            renderer.setGroundItems(customSource,models); renderer.render(camera); const auto colored=pixels();
            std::size_t red=0,blue=0;
            for (std::size_t i=0;i<colored.size();i+=3) {
                if (std::abs(int(colored[i])-backdrop[i])+std::abs(int(colored[i+1])-backdrop[i+1])+
                    std::abs(int(colored[i+2])-backdrop[i+2])<=12) continue;
                if (colored[i]>colored[i+1]+20 && colored[i]>colored[i+2]+20) ++red;
                if (colored[i+2]>colored[i]+20 && colored[i+2]>colored[i+1]+20) ++blue;
            }
            require(red>300 && blue>300,"Custom prop triangles lost their independent source colors");
            renderer.setGroundItems(whiteSource,models); renderer.render(camera); const auto whitePixels=pixels();
            renderer.setGroundItems(physicalSource,models); renderer.render(camera); const auto boxPixels=pixels();
            require(changed(backdrop,colored)>500 && changed(backdrop,boxPixels)>changed(backdrop,colored)*2,
                    "Custom prop rendering used the physical box instead of its sparse visual mesh");
            std::size_t sampleCount=0,matchingMaterial=0;
            for (std::size_t i=0;i<colored.size();i+=3) {
                if (std::abs(int(colored[i])-backdrop[i])+std::abs(int(colored[i+1])-backdrop[i+1])+
                    std::abs(int(colored[i+2])-backdrop[i+2])<=12) continue;
                ++sampleCount;
                if (std::abs(int(whitePixels[i])-boxPixels[i])+std::abs(int(whitePixels[i+1])-boxPixels[i+1])+
                    std::abs(int(whitePixels[i+2])-boxPixels[i+2])<12) ++matchingMaterial;
            }
            require(matchingMaterial*10>sampleCount*9,
                    "Custom mesh vertex colors received an extra fallback material tint");
            renderer.setGroundItems(recoloredSource,models); renderer.render(camera);
            require(changed(colored,pixels())>500,"Recolored custom geometry reused stale cached vertex colors");
            renderer.setGroundItems(hiddenSource,models); renderer.render(camera);
            require(changed(backdrop,pixels())==0,"Custom prop visuals rendered through the opaque floor");
        };
        verifyCustomMesh(viewer::SceneDepthMode::Conventional24);
        if (renderer.reversedDepthSupported()) verifyCustomMesh(viewer::SceneDepthMode::Reversed32);

        viewer::GroundItems fullCan(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems emptyCan(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems tiltedCan(std::make_shared<viewer::PhysicsWorld>());
        viewer::GroundItems bottleSource(std::make_shared<viewer::PhysicsWorld>());
        const auto gasoline=viewer::loadItem(root/"storage/items","gasoline_can");
        fullCan.add(gasoline,0,{}, {0,.3f,0});
        emptyCan.add(gasoline.withLiquidFill(0),0,{}, {0,.3f,0});
        tiltedCan.add(gasoline,0,{}, {0,.3f,0},{},glm::angleAxis(glm::radians(58.f),glm::vec3(0,0,1)));
        bottleSource.add(*inventory.find(loadoutId("molotov")),0,viewer::WeaponItem{5,1,0},{0,.25f,0});
        camera.setPosition({.65f,.7f,1}); camera=camera.aimed(glm::vec3(0,.3f,0)-camera.position());
        const auto verifyContainers=[&](viewer::SceneDepthMode mode) {
            renderer.setSceneDepthMode(mode);
            renderer.setGroundItems(replacement,models); renderer.render(camera); const auto backdrop=pixels();
            renderer.setGroundItems(emptyCan,models); renderer.render(camera); const auto emptyContainer=pixels();
            renderer.setGroundItems(fullCan,models); renderer.render(camera); const auto fullContainer=pixels();
            require(changed(backdrop,emptyContainer)>300,"The hollow liquid container shell did not render");
            require(changed(emptyContainer,fullContainer)>150,"Dark liquid was not visible through the transparent container");
            renderer.render(camera);
            require(changed(fullContainer,pixels())==0,"A quiet liquid container produced unstable cached geometry");
            renderer.setGroundItems(tiltedCan,models); renderer.render(camera);
            require(changed(fullContainer,pixels())>300,"Tilting the liquid container did not redraw its clipped contents");
            renderer.setGroundItems(bottleSource,models); renderer.render(camera);
            require(changed(backdrop,pixels())>100,"A bottle without item primitives lost its transparent shell");
        };
        verifyContainers(viewer::SceneDepthMode::Conventional24);
        if (renderer.reversedDepthSupported()) verifyContainers(viewer::SceneDepthMode::Reversed32);

        // Isolate one parcel over white to verify the requested 30% opacity;
        // rendering both sphere faces would incorrectly compound that opacity.
        renderer.setSceneDepthMode(viewer::SceneDepthMode::Conventional24);
        renderer.setGroundItems(replacement,models);
        camera.setPosition({0,.5f,2}); camera.setOrientation(-90,0);
        renderer.render(camera);
        viewer::LiquidRenderer parcels(root/"shaders");
        glClearColor(1,1,1,1); glClearDepth(1); glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_ONE,GL_ONE,GL_ONE,GL_ZERO);
        glCullFace(GL_FRONT); glFrontFace(GL_CW);
        parcels.draw(camera,800.f/600,{},{{1,{0,.5f,0},.2f}},{});
        const auto sphere=pixels();
        const auto centerPixel=std::size_t((300*800+400)*3);
        glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        parcels.draw(camera,800.f/600,{},{{1,{0,.5f,0},.2f}},{});
        const auto overBlack=pixels();
        // Changing only the backdrop measures opacity independently of lighting.
        const int transmitted=int(sphere[centerPixel])-overBlack[centerPixel];
        require(transmitted>174 && transmitted<183,
            "A spherical liquid parcel must blend at 30 percent opacity");
        GLint frontFace=0,cullMode=0,blendSource=0; GLboolean depthWrite=GL_FALSE;
        glGetIntegerv(GL_FRONT_FACE,&frontFace); glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);
        glGetIntegerv(GL_BLEND_SRC_RGB,&blendSource); glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);
        require(frontFace==GL_CW && cullMode==GL_FRONT && blendSource==GL_ONE && depthWrite==GL_TRUE &&
                !glIsEnabled(GL_DEPTH_TEST) && !glIsEnabled(GL_CULL_FACE) && glIsEnabled(GL_BLEND),
            "The transparent liquid pass leaked OpenGL state");
        glCullFace(GL_BACK); glFrontFace(GL_CCW); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
        camera.setPosition({0,1.2f,2}); camera=camera.aimed(glm::vec3(0,.05f,0)-camera.position());
        renderer.render(camera); const auto cleanFloor=pixels();
        parcels.draw(camera,800.f/600,{}, {}, {{{0,.05f,0},{0,1,0},.25f,.3f}});
        require(changed(cleanFloor,pixels())>150,"Landed liquid did not leave a floor stain");
        renderer.render(camera);
        parcels.draw(camera,800.f/600,{}, {}, {{{0,-.1f,0},{0,1,0},.25f,.3f}});
        require(changed(cleanFloor,pixels())==0,"Liquid stains rendered through opaque ground");
        renderer.setGroundItems(materials,models);
        require(glGetError()==GL_NO_ERROR,"Ground item rendering generated a GL error");
        if (argc>1) {
            renderer.setGroundItems(fullCan,models);
            camera.setPosition({.65f,.7f,1}); camera=camera.aimed(glm::vec3(0,.3f,0)-camera.position());
            renderer.render(camera); renderer.writeScreenshot(std::string(argv[1])+"-upright.ppm");
            renderer.setGroundItems(tiltedCan,models);
            renderer.render(camera); renderer.writeScreenshot(std::string(argv[1])+"-tilted.ppm");
            camera.setPosition({0,.5f,2}); camera.setOrientation(-90,0);
            renderer.setGroundItems(replacement,models); renderer.render(camera);
            parcels.draw(camera,800.f/600,{},{{1,{0,.45f,0},.1f}},{{{0,.05f,0},{0,1,0},.25f,.3f}});
            renderer.writeScreenshot(std::string(argv[1])+"-parcel.ppm");
            renderer.setGroundItems(tiltedCan,models);
            camera.setPosition({.65f,.7f,1}); camera=camera.aimed(glm::vec3(0,.3f,0)-camera.position());
            renderer.render(camera); renderer.writeScreenshot(argv[1]);
        }
        std::cout<<"Ground item rendering checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; glfwDestroyWindow(window); glfwTerminate(); return 1; }
    glfwDestroyWindow(window); glfwTerminate(); return 0;
}
