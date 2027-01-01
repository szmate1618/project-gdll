#include "weapon_overlay.hpp"
#include "day_night.hpp"
#include <numeric>
#include "../assets/player/work_gloves.hpp"
#include "melee_grip.hpp"
#include "inventory/item_config.hpp"
#include "renderer.hpp"
#include "player_body.hpp"
#include "player_body_renderer.hpp"
#include "player_presentation.hpp"
#include "physics_world.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
void checkGloves(const viewer::ViewHands& hands) {
    using namespace viewer;
    std::vector<HandVertex> mesh;
    const glm::vec3 tint(.62f, .8f, .95f);
    for (const bool left : {true, false}) {
        if (!(left ? hands.left : hands.right)) continue;
        auto isolated = hands;
        (left ? isolated.right : isolated.left).reset();
        const auto has = [&](glm::vec3 color) {
            return std::any_of(mesh.begin(), mesh.end(), [&](const HandVertex& v) {
                return glm::distance(v.color, color * tint) < .0001f;
            });
        };
        for (const auto& style : gloves::styles) {
            auto outfit = parsePlayerOutfit("longsleeve,elbowpads");
            outfit.glove = &style;
            buildHandMesh(mesh, isolated, tint, outfit);
            for (auto material : {gloves::binding, gloves::canvas, gloves::rubber})
                if (!has(style.colors[material]))
                    throw std::runtime_error("Missing or incorrectly tinted first-person glove panel");
            if (!has(outfit.longSleeve()->color) || !has(outfit.layers[Garment::elbows]->color) ||
                has({.80f,.56f,.40f}) != style.fingerless)
                throw std::runtime_error("Incorrect sleeve or fingertip coverage during grip");
            for (const auto& v : mesh)
                if (!(glm::length(v.position) < 3 && std::abs(glm::length(v.normal) - 1) < .001f))
                    throw std::runtime_error("Invalid glove geometry during grip");
        }
        auto character = defaultCharacterOutfit();
        auto& shirt = character[ClothingSlot::Upper];
        shirt = ClothingItem(*clothingStyle("longsleeve"));
        shirt.colors[1] = dye(0xffff00);
        character[ClothingSlot::Hands].colors = {dye(0xff0000), dye(0x00ff00), dye(0x0000ff)};
        buildHandMesh(mesh, isolated, tint, fitOutfit(character));
        if (!has({1,1,0}) || !has({1,0,0}) || !has({0,1,0}) || !has({0,0,1}))
            throw std::runtime_error("First-person grips must preserve the character's sleeve and three glove dyes");
        shirt = ClothingItem(*clothingStyle("elbowpads"));
        shirt.colors[2] = dye(0xff00ff);
        buildHandMesh(mesh, isolated, tint, fitOutfit(character));
        if (!has({1,0,1})) throw std::runtime_error("First-person grips lost the elbow pad dye");
        buildHandMesh(mesh, isolated, tint, parsePlayerOutfit("tshirt"));
        if (!has({.80f,.56f,.40f}) || !has(parsePlayerOutfit("tshirt").layers[Garment::shirt]->color))
            throw std::runtime_error("Missing short sleeve or bare hand during grip");
    }
}
} // namespace

int main(int argc, char** argv) {
    const int width = argc > 3 ? std::stoi(argv[2]) : 800;
    const int height = argc > 3 ? std::stoi(argv[3]) : 600;
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "weapon overlay check", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << '\n';
        viewer::WeaponOverlay overlay(VIEWER_SHADER_DIR, VIEWER_WEAPON_ASSETS);
        glViewport(0, 0, width, height);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glEnable(GL_DEPTH_TEST); glEnable(GL_BLEND); glEnable(GL_CULL_FACE); glDepthMask(GL_TRUE);
        glCullFace(GL_FRONT); glFrontFace(GL_CW);
        glUseProgram(0); glBindVertexArray(0);
        std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 3);
        std::set<std::size_t> silhouetteCounts;
        for (std::size_t slot = 0; slot < viewer::weaponIds.size(); ++slot) {
            glClearColor(.1f, .2f, .3f, 1);
            // Simulate a wall pressed against the camera. Weapons must use a
            // fresh depth layer while retaining self-occlusion between parts.
            glClearDepth(0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glDepthFunc(GL_GREATER); glDepthMask(GL_FALSE);
            glDepthRange(.2, .8);
            glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 1, 1);
            overlay.draw(slot, width, height, {}, {}, nullptr, 0, {0,1,0}, viewer::WeaponHold::ModelOnly);
            GLint program = -1, vao = -1, front = -1, cull = -1, depthFunction = 0;
            GLboolean depthWrite = GL_FALSE;
            GLdouble clearDepth = 1, depthRange[2]{};
            glGetIntegerv(GL_CURRENT_PROGRAM, &program); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
            glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
            glGetIntegerv(GL_FRONT_FACE, &front); glGetIntegerv(GL_CULL_FACE_MODE, &cull);
            glGetIntegerv(GL_DEPTH_FUNC, &depthFunction);
            glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth); glGetDoublev(GL_DEPTH_RANGE, depthRange);
            if (!glIsEnabled(GL_DEPTH_TEST) || !glIsEnabled(GL_BLEND) || !glIsEnabled(GL_CULL_FACE) ||
                !glIsEnabled(GL_SCISSOR_TEST) || depthWrite || program != 0 || vao != 0 ||
                front != GL_CW || cull != GL_FRONT || depthFunction != GL_GREATER || clearDepth != 0 ||
                std::abs(depthRange[0] - .2) > 1e-6 || std::abs(depthRange[1] - .8) > 1e-6)
                throw std::runtime_error("Weapon draw must restore GL state");
            glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE);
            glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
            std::size_t foreground = 0;
            double foregroundY = 0;
            std::set<unsigned> colors;
            for (std::size_t i = 0; i < pixels.size(); i += 3)
                if (pixels[i] != pixels[0] || pixels[i+1] != pixels[1] || pixels[i+2] != pixels[2]) {
                    ++foreground;
                    foregroundY += (i / 3) / static_cast<std::size_t>(width);
                    colors.insert((unsigned(pixels[i]) << 16) | (unsigned(pixels[i+1]) << 8) | pixels[i+2]);
                }
            if (foreground < 500 || foreground > static_cast<std::size_t>(width) * height / 4 || colors.size() < 3 ||
                !silhouetteCounts.insert(foreground).second || foregroundY / foreground >= height * .5)
                throw std::runtime_error("Each weapon must render a distinct shaded mesh below the crosshair");
            if (argc > 1) {
                std::ofstream capture(std::string(argv[1]) + "-" + std::to_string(slot + 1) + ".ppm", std::ios::binary);
                capture << "P6\n" << width << ' ' << height << "\n255\n";
                for (int y = height - 1; y >= 0; --y)
                    capture.write(reinterpret_cast<const char*>(pixels.data() + y * width * 3), width * 3);
            }
        }
        // Exercise the same motion payload as the game, retaining the same
        // submitted triangle count at every animation phase.
        viewer::WeaponMotion motion;
        GLuint query; glGenQueries(1, &query);
        const auto render = [&](std::size_t slot, const viewer::WeaponMotionPose& pose, const std::string& phase,
                                const viewer::Item* crafted=nullptr,double seconds=0,
                                viewer::WeaponHold hold=viewer::WeaponHold::ModelOnly) {
            glClearDepth(1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glBeginQuery(GL_PRIMITIVES_GENERATED, query);
            overlay.draw(slot, width, height, {}, pose, crafted,seconds,{0,1,0},hold);
            glEndQuery(GL_PRIMITIVES_GENERATED);
            GLuint triangles = 0; glGetQueryObjectuiv(query, GL_QUERY_RESULT, &triangles);
            std::vector<unsigned char> result(pixels.size());
            glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,result.data());
            if (argc > 1) {
                std::ofstream capture(std::string(argv[1])+"-"+std::to_string(slot+1)+"-"+phase+".ppm", std::ios::binary);
                capture << "P6\n" << width << ' ' << height << "\n255\n";
                for (int y=height-1;y>=0;--y)
                    capture.write(reinterpret_cast<const char*>(result.data()+y*width*3),width*3);
            }
            return std::make_pair(result,triangles);
        };
        {
            viewer::Camera eye;
            const auto equipped = [&] {
                return render(0,{}, "lit-grip", nullptr, 0, viewer::WeaponHold::Equipped);
            };
            overlay.setLighting(viewer::dayNightLighting(12), eye);
            const auto day = equipped();
            overlay.setLighting(viewer::dayNightLighting(0), eye);
            const auto night = equipped();
            const auto brightness = [](const auto& shot) {
                return std::accumulate(shot.first.begin(),shot.first.end(),0LL);
            };
            if (day.second!=night.second || brightness(night)>=brightness(day))
                throw std::runtime_error("Time of day must shade the held equipment without changing the mesh");
            overlay.setLighting(viewer::dayNightLighting(12), eye);
        }
        const auto swordRest = render(viewer::swordSlot, {}, "rest");
        const auto swordWindup = render(viewer::swordSlot, viewer::swordMotion({{-1, 0}, 0}), "windup");
        const auto swordCut = render(viewer::swordSlot, viewer::swordMotion({{-1, 0}, .22f}), "cut");
        // Two closed six-sided columns (20 triangles each) and a two-triangle halo.
        if (swordRest.second != 42 || swordRest.second != swordWindup.second ||
            swordRest.first == swordWindup.first || swordWindup.first == swordCut.first)
            throw std::runtime_error("Laser Sword must render both prisms and animate its glowing cut");
        std::size_t core = 0, glow = 0;
        for (std::size_t i = 0; i < swordRest.first.size(); i += 3) {
            const auto r = swordRest.first[i], g = swordRest.first[i + 1], b = swordRest.first[i + 2];
            if (r > 190 && g > 220 && b > 245) ++core;
            if (r < 50 && g < 120 && b > 130 && b < 230) ++glow;
        }
        if (core < 50 || glow < 50)
            throw std::runtime_error("Laser Sword needs a bright core and a diffuse blue halo outside the blade");
        const auto axeRest = render(viewer::axeSlot, viewer::swordMotion({},viewer::MeleeGuard::Axe), "rest");
        const auto axeCut = render(viewer::axeSlot, viewer::swordMotion({{-1, 0}, .22f},viewer::MeleeGuard::Axe), "cut");
        const auto axeStop = render(viewer::axeSlot, viewer::swordMotion({{-1, 0}, .30f, .22f},viewer::MeleeGuard::Axe), "stopped");
        if (axeRest.second != 32 || axeRest.second != axeCut.second || axeRest.first == axeCut.first ||
            axeRest.first == swordRest.first || axeCut.first != axeStop.first)
            throw std::runtime_error("Axe must render its own head and handle and hold the blocked cut pose");
        viewer::ItemInventoryConfig inventory;
        inventory.name="Custom test tool"; inventory.type="equipment"; inventory.width=inventory.height=1;
        viewer::ItemModelConfig customModel;
        viewer::ItemModelPart part;
        part.name="handle"; part.material="wood"; part.center={0,.25f,0}; part.size={.04f,.6f,.04f};
        part.color={.6f,.35f,.12f}; customModel.parts.push_back(part);
        part.name="head"; part.material="metal"; part.center={-.08f,.55f,0}; part.size={.28f,.12f,.12f};
        part.color={.3f,.7f,.9f}; customModel.parts.push_back(part);
        const viewer::Item base("custom_overlay",inventory,{}, {"crafting"});
        const auto custom=base.withCrafting(customModel,{viewer::modelYMeleeGrip()});
        const auto customRest=render(viewer::craftedSlot,{},"custom-rest",&custom);
        const auto customCut=render(viewer::craftedSlot,viewer::swordMotion({{-1,0},.22f}),"custom-cut",&custom);
        if (customRest.second!=24 || customRest.second!=customCut.second || customRest.first==customCut.first ||
            customRest.first==axeRest.first)
            throw std::runtime_error("Custom equipment must render and swing its saved parts instead of the axe mesh");
        viewer::ItemModelConfig spearModel;
        part.name="spear shaft"; part.material="wood"; part.center={0,.65f,0}; part.size={.035f,1.3f,.035f};
        part.color={.6f,.35f,.12f}; spearModel.parts.push_back(part);
        part.name="spear point"; part.material="steel"; part.center={0,1.4f,0}; part.size={.09f,.2f,.025f};
        part.shape=viewer::ItemModelShape::Frustum; part.topSize={.001f,.001f};
        part.color={.7f,.75f,.8f}; spearModel.parts.push_back(part);
        const auto spear=base.withCrafting(spearModel,{viewer::modelYMeleeGrip()});
        viewer::SwordPose thrust; thrust.attack=viewer::MeleeAttack::Thrust;
        thrust.elapsed=viewer::swordWindupSeconds;
        const auto spearReady=render(viewer::craftedSlot,viewer::swordMotion(thrust),"spear-ready",&spear);
        thrust.elapsed=viewer::swordWindupSeconds+viewer::swordCutSeconds*.5f;
        const auto spearExtended=render(viewer::craftedSlot,viewer::swordMotion(thrust),"spear-extension",&spear);
        thrust.stoppedElapsed=thrust.elapsed; thrust.elapsed+=.02f;
        const auto spearContact=render(viewer::craftedSlot,viewer::swordMotion(thrust),"spear-contact",&spear);
        thrust.elapsed+=.02f;
        const auto spearHeld=render(viewer::craftedSlot,viewer::swordMotion(thrust),"spear-held-contact",&spear);
        thrust.elapsed=viewer::swordWindupSeconds+viewer::swordCutSeconds+.1f;
        const auto spearRecovery=render(viewer::craftedSlot,viewer::swordMotion(thrust),"spear-recovery",&spear);
        if (spearReady.second!=24 || spearReady.second!=spearExtended.second ||
            spearReady.first==spearExtended.first || spearContact!=spearHeld || spearContact.first==spearRecovery.first)
            throw std::runtime_error("A spear must render its forward extension, hold the stopped contact and recover to guard");
        const auto movedGrip=base.withCrafting(customModel,{{{.08f,.12f,0},glm::angleAxis(.5f,glm::vec3(0,1,0))}});
        const auto changedGrip=render(viewer::craftedSlot,{},"custom-grip",&movedGrip);
        if (changedGrip.first==customRest.first || changedGrip.second!=customRest.second ||
            render(viewer::craftedSlot,{},"custom-repeat",&custom)!=customRest)
            throw std::runtime_error("Alternating saved grips must retain distinct correctly aligned custom meshes");
        auto torchModel=customModel;
        torchModel.parts[1].material="fiber"; torchModel.parts[1].color={.62f,.56f,.43f};
        torchModel.parts[1].tags={"rag","absorbent"};
        const auto dryTorch=base.withCrafting(torchModel,{viewer::modelYMeleeGrip()});
        const auto wetTorch=dryTorch.withPartTag(1,"soaked_gasoline");
        const auto waterTorch=dryTorch.withPartTag(1,"soaked_water");
        const auto dryPixels=render(viewer::craftedSlot,{},"torch-dry",&dryTorch,100);
        const auto wetPixels=render(viewer::craftedSlot,{},"torch-wet-late",&wetTorch,100);
        const auto waterPixels=render(viewer::craftedSlot,{},"torch-water",&waterTorch,100);
        std::size_t warmPixels=0;
        for (std::size_t index=0;index<wetPixels.first.size();index+=3)
            if (wetPixels.first[index]>dryPixels.first[index]+15 && wetPixels.first[index]>wetPixels.first[index+2]+30)
                ++warmPixels;
        if (warmPixels<30 || wetPixels.second!=dryPixels.second+2 || waterPixels!=dryPixels)
            throw std::runtime_error("Gasoline-soaked cloth must render a persistent warm flame while water-soaked cloth remains unlit");
        const auto localFlames=overlay.torchFlames(viewer::craftedSlot,&wetTorch,{},glm::mat4(1));
        const auto eyeFrame=glm::rotate(glm::translate(glm::mat4(1),glm::vec3(3,2,-4)),.6f,glm::vec3(0,1,0));
        const auto cut = viewer::swordMotion({{-1, 0}, .22f});
        const auto bladeCenter = overlay.muzzlePosition(viewer::swordSlot, {0, .52f, 0}, cut);
        const auto light = overlay.swordLight(cut, eyeFrame);
        if (glm::distance(light.position, glm::vec3(eyeFrame * glm::vec4(bladeCenter, 1))) > 1e-5f ||
            glm::distance(light.position, overlay.swordLight({}, eyeFrame).position) < .1f)
            throw std::runtime_error("The world light must track the midpoint of the swinging Laser Sword");
        const auto worldFlames=overlay.torchFlames(viewer::craftedSlot,&wetTorch,{},eyeFrame);
        if (localFlames.size()!=1 || worldFlames.size()!=1 ||
            glm::distance(worldFlames[0].point,glm::vec3(eyeFrame*glm::vec4(localFlames[0].point,1)))>1e-5f)
            throw std::runtime_error("A held torch's world light must use the same item mount as the first-person flame");
        viewer::WeaponMotionPose shifted; shifted.offset={.03f,-.05f,.02f};
        const auto movedFlames=overlay.torchFlames(viewer::craftedSlot,&wetTorch,shifted,eyeFrame);
        if (glm::distance(movedFlames[0].point-worldFlames[0].point,glm::vec3(eyeFrame*glm::vec4(shifted.offset,0)))>1e-5f)
            throw std::runtime_error("The torch flame must follow item handling motion instead of remaining at a fixed camera point");
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_GREATER); glDepthMask(GL_FALSE); glDepthRange(.2,.8);
        glEnable(GL_CULL_FACE); glCullFace(GL_FRONT); glFrontFace(GL_CW);
        glEnable(GL_SCISSOR_TEST); glScissor(0,0,1,1);
        glEnable(GL_BLEND); glBlendFuncSeparate(GL_ONE,GL_ZERO,GL_ZERO,GL_ONE);
        glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT,GL_FUNC_SUBTRACT);
        overlay.draw(viewer::craftedSlot,width,height,{}, {},&wetTorch,100);
        overlay.draw(viewer::swordSlot,width,height);
        GLint sourceRgb=0,destRgb=0,sourceAlpha=0,destAlpha=0,equationRgb=0,equationAlpha=0,depthFunction=0,frontFace=0,cullMode=0;
        GLboolean depthWrite=GL_TRUE;
        glGetIntegerv(GL_BLEND_SRC_RGB,&sourceRgb); glGetIntegerv(GL_BLEND_DST_RGB,&destRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA,&sourceAlpha); glGetIntegerv(GL_BLEND_DST_ALPHA,&destAlpha);
        glGetIntegerv(GL_BLEND_EQUATION_RGB,&equationRgb); glGetIntegerv(GL_BLEND_EQUATION_ALPHA,&equationAlpha);
        glGetIntegerv(GL_DEPTH_FUNC,&depthFunction); glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);
        glGetIntegerv(GL_FRONT_FACE,&frontFace); glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);
        if (!glIsEnabled(GL_DEPTH_TEST) || !glIsEnabled(GL_BLEND) || !glIsEnabled(GL_CULL_FACE) || !glIsEnabled(GL_SCISSOR_TEST) ||
            depthWrite || depthFunction!=GL_GREATER || frontFace!=GL_CW || cullMode!=GL_FRONT ||
            sourceRgb!=GL_ONE || destRgb!=GL_ZERO || sourceAlpha!=GL_ZERO || destAlpha!=GL_ONE ||
            equationRgb!=GL_FUNC_REVERSE_SUBTRACT || equationAlpha!=GL_FUNC_SUBTRACT)
            throw std::runtime_error("Torch and sword effects must restore the caller's depth, culling and blend state");
        glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE); glDepthRange(0,1);
        glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        viewer::Camera remoteCamera;
        remoteCamera.setPosition({0,1.5f,0}); remoteCamera.setOrientation(-90,0);
        for (const bool occluded:{false,true}) {
            glClearDepth(occluded ? 0 : 1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            overlay.drawWorld(viewer::craftedSlot,remoteCamera,float(width)/height,glm::inverse(remoteCamera.view()),{}, {},&custom);
            glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
            std::size_t foreground=0;
            for (std::size_t index=0;index<pixels.size();index+=3)
                if (pixels[index]!=pixels[0] || pixels[index+1]!=pixels[1] || pixels[index+2]!=pixels[2]) ++foreground;
            if (occluded ? foreground!=0 : foreground<100)
                throw std::runtime_error("Remote crafted equipment must use the actual mesh and retain world depth");
        }
        for (std::size_t slot=0;slot<4;++slot) {
            const auto rest = render(slot, {}, "rest");
            motion.fire(slot,10);
            const auto lowered = render(slot,motion.pose(slot,11,true),"lowered");
            if (rest.first == lowered.first || rest.second != lowered.second)
                throw std::runtime_error("Lowering must visibly move the weapon without changing its geometry");
            const auto kicked = render(slot, motion.pose(slot,10), "kick");
            if (rest.first == kicked.first || rest.second != kicked.second || rest != render(slot,motion.pose(slot,11),"recovered"))
                throw std::runtime_error("Firearm must recoil and recover without changing geometry");
            const glm::vec3 muzzle{0,.02f,-.4f};
            if (glm::distance(overlay.muzzlePosition(slot,muzzle),overlay.muzzlePosition(slot,muzzle,motion.pose(slot,10))) < .01f)
                throw std::runtime_error("Muzzle light must follow animated barrel");
            // Isolate the pump: the receiver and other weapons must stay fixed.
            viewer::WeaponMotionPose pump;
            pump.pumpTravel = motion.pose(2,10.36).pumpTravel;
            const auto pumped = render(slot,pump,"pump-only");
            std::size_t changed = 0;
            for (std::size_t p=0;p<rest.first.size();p+=3)
                if (rest.first[p]!=pumped.first[p] || rest.first[p+1]!=pumped.first[p+1] || rest.first[p+2]!=pumped.first[p+2]) ++changed;
            if (pumped.second != rest.second || (slot == 2 ? changed < 20 || changed > 3000 : changed != 0))
                throw std::runtime_error("Pump motion must affect only the separate shotgun fore-end");
            if (slot == 2)
                for (const double elapsed : {.12,.24,.36,.50,.66})
                    render(slot,motion.pose(slot,10+elapsed),std::to_string(elapsed));
        }
        // Keep the exact model triangle and pump checks above independent of
        // the additional hand geometry. Every visible item also needs a grip.
        using viewer::WeaponHold;
        const auto withHands = [&](std::size_t slot, const viewer::WeaponMotionPose& pose, const std::string& phase,
                                   const viewer::Item* item = nullptr) {
            return render(slot,pose,phase,item,0,WeaponHold::Equipped);
        };
        for (std::size_t slot=0; slot<viewer::equipmentSlotCount; ++slot) {
            if (slot==viewer::handlingSlot || viewer::unarmedSlot(slot)) continue;
            const auto* item = slot==viewer::craftedSlot ? &custom : nullptr;
            checkGloves(viewer::weaponHands(slot,glm::mat4(1),0,item));
            const auto bare = render(slot,{},"model",item);
            const auto held = withHands(slot,{},"held",item);
            if (held.second <= bare.second || held.first == bare.first)
                throw std::runtime_error("Missing first-person grip for slot " + std::to_string(slot));
            if (slot<4) {
                if (slot<3) {
                    const auto ads = withHands(slot,motion.pose(slot,11,false,{1,{}}),"aimed");
                    const auto shifted = withHands(slot,motion.pose(slot,11,false,{1,{.012f,-.008f}}),"sway");
                    const auto low = withHands(slot,motion.pose(slot,11,false,{-1,{}}),"low");
                    if (ads.first==held.first || shifted.first==ads.first || low.first==held.first)
                        throw std::runtime_error("Firearm and hands did not blend into their new poses");
                }
                withHands(slot,motion.pose(slot,10),"held-kick");
                if (held != withHands(slot,motion.pose(slot,11),"held-recovered"))
                    throw std::runtime_error("Grip did not recover with the firearm");
            }
        }
        const auto items = std::filesystem::path(VIEWER_SHADER_DIR).parent_path()/"storage/items";
        const auto armingSword = viewer::loadItem(items,"arming_sword");
        const auto swordHeld = withHands(viewer::craftedSlot,{},"arming-sword",&armingSword);
        const auto contact = withHands(viewer::craftedSlot,viewer::swordMotion({{-1,0},.22f}),"arming-contact",&armingSword);
        const auto stopped = withHands(viewer::craftedSlot,viewer::swordMotion({{-1,0},.30f,.22f}),"arming-stopped",&armingSword);
        if (swordHeld.first == contact.first || contact != stopped)
            throw std::runtime_error("The Arming Sword and hand must hold their contact pose until recovery");
        const auto blade = viewer::loadItem(items,"hunting_knife");
        const auto knife = blade.withCrafting(blade.inventory().model,{viewer::modelYMeleeGrip({0,-.06f,0})}).withId(101);
        const auto stance = viewer::meleeGuard(viewer::craftedSlot,&knife);
        const auto guard = viewer::swordMotion({},stance);
        const auto knifePose = viewer::animatedWeaponPose(viewer::swordRestPose(),guard);
        if (knifePose[0].z > -.95f || std::abs(knifePose[0].x) > .001f || knifePose[1].y < .95f)
            throw std::runtime_error("The resting hunting knife must point up with its cutting edge forward");
        const auto knifeGrip = viewer::weaponHands(viewer::craftedSlot,knifePose,0,&knife);
        if (!knifeGrip.right || knifeGrip.left || knifeGrip.right->back.z < .88f ||
            std::abs(glm::dot(knifeGrip.right->back,knifeGrip.right->axis)) > .001f)
            throw std::runtime_error("Knife wrist should trail the handle toward the forearm");
        withHands(viewer::craftedSlot,guard,"knife",&knife);
        const auto stab = viewer::swordMotion({{1,0},.36f,-1,viewer::MeleeAttack::Thrust},stance);
        const auto stabPose = viewer::animatedWeaponPose(viewer::swordRestPose(),stab);
        const auto stabGrip = viewer::weaponHands(viewer::craftedSlot,stabPose,0,&knife);
        if (!stabGrip.right || stabGrip.right->axis.z > -.99f || stabGrip.right->back.y < .95f)
            throw std::runtime_error("Knife grip must roll back into alignment for a straight stab");
        withHands(viewer::craftedSlot,stab,"knife-stab",&knife);
        withHands(2,motion.pose(2,10.36),"held-pumped");
        const auto rotated = glm::rotate(glm::mat4(1), glm::radians(90.f), glm::vec3(0,1,0));
        const auto start = viewer::weaponHands(2,rotated,0);
        const auto slide = viewer::weaponHands(2,rotated,.08f);
        if (!start.left || !start.right || !slide.left || !slide.right ||
            glm::distance(slide.left->center - start.left->center, {.08f,0,0}) > .0001f ||
            slide.right->center != start.right->center || !start.right->trigger ||
            slide.right->trigger != start.right->trigger)
            throw std::runtime_error("Only the support hand must travel with the rotated pump");
        const auto paired = base.withCrafting(spearModel, {viewer::modelYMeleeGrip({0,.15f,.0175f}),
                                                           viewer::modelYMeleeGrip({0,.42f,.0175f})});
        const auto grip = viewer::weaponHands(viewer::craftedSlot,glm::mat4(1),0,&paired);
        if (!grip.right || !grip.left || glm::distance(grip.right->center,{0,0,-.0175f}) > .001f ||
            glm::distance(grip.left->center - grip.right->center, {0,.27f,0}) > .001f ||
            glm::distance(grip.left->radii,{.0175f,.0175f}) > .001f)
            throw std::runtime_error("Crafted grips must remain on the shaft in the equipped frame");
        withHands(viewer::craftedSlot,{},"held-pair",&paired);
        const auto axeGuard = viewer::swordMotion({},viewer::MeleeGuard::Axe);
        const auto axeGrip = viewer::weaponHands(viewer::axeSlot,viewer::animatedWeaponPose(viewer::swordRestPose(),axeGuard),0);
        if (!axeGrip.right || axeGrip.right->back.z < .88f) throw std::runtime_error("Axe wrist must trail the handle");
        withHands(viewer::axeSlot,axeGuard,"held-axe");
        withHands(viewer::swordSlot,viewer::swordMotion({{-1,0},.22f}),"held-cut");
        withHands(viewer::craftedSlot,viewer::swordMotion(thrust),"held-spear",&spear);
        glDeleteQueries(1, &query);
        const auto handling = [&](const viewer::HandContacts& contacts,const std::string& phase,
                                  bool occupied=false, bool occluded=false) {
            viewer::Camera camera;
            camera.setPosition({0,0,0}); camera.setOrientation(-90,0);
            glClearDepth(occluded ? 0 : 1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            overlay.drawHandling(camera,float(width)/height,contacts,occupied,glm::vec3(1));
            std::vector<unsigned char> result(pixels.size());
            glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,result.data());
            if (argc>1) {
                std::ofstream capture(std::string(argv[1])+"-"+phase+".ppm",std::ios::binary);
                capture<<"P6\n"<<width<<' '<<height<<"\n255\n";
                for (int y=height-1;y>=0;--y)
                    capture.write(reinterpret_cast<const char*>(result.data()+y*width*3),width*3);
            }
            return result;
        };
        const auto open = handling({},"open");
        checkGloves(viewer::handlingHands({}, glm::mat4(1)));
        if (open == handling({},"left-only",true))
            throw std::runtime_error("A lowered weapon must free only the left hand");
        viewer::HandContacts grab;
        grab.left = viewer::PalmContact{{-.08f,-.04f,-.65f},{}};
        const auto reach = handling(grab,"reach");
        if (open == reach) throw std::runtime_error("Object handling did not reach the contact");
        grab.right = viewer::PalmContact{{.14f,-.04f,-.65f},{}};
        checkGloves(viewer::handlingHands(grab, glm::mat4(1)));
        if (reach == handling(grab,"support")) throw std::runtime_error("Missing second contact");
        const auto hidden = handling(grab,"hidden",false,true);
        for (std::size_t i=3;i<hidden.size();++i)
            if (hidden[i] != hidden[i%3]) throw std::runtime_error("Handling hands drew through scene depth");
        grab.left->palm.z = grab.right->palm.z = .1f;
        if (open != handling(grab,"behind")) throw std::runtime_error("Contacts crossed the eye plane");
        viewer::PlayerBodyRenderer bodyRenderer(VIEWER_SHADER_DIR);
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::PlayerBody body(physics, 1.7f);
        const glm::vec3 eye(0, 1.7f, 0);
        body.follow(eye, {0, 0, -1}, true);
        viewer::PlayerPresentation presentation;
        presentation.reset(eye, body.pose());
        const auto projection = glm::perspective(glm::radians(60.f), float(width) / height, .01f, 20.f);
        int outboundFrames = 0;
        for (int pose = 0; pose < 5; ++pose) {
            if (pose == 1) {
                body.punch({0, 0, -1});
                const auto start = body.fistPosition(true);
                // Sample by travel rather than time so tuning punch speed
                // cannot accidentally capture the guard or an invisible fist.
                for (int f = 0; f < 120 && glm::distance(start, body.fistPosition(true)) < .40f &&
                                    body.punching(viewer::PlayerBodyPart::rightFist); ++f) {
                    physics->step(1.f / 60, [&](float s) { body.beforeStep(s); }, [&](float s) {
                        body.afterStep(); bodyRenderer.captureBody(body, s); presentation.advance(eye, body.pose());
                    });
                    ++outboundFrames;
                }
                if (!body.punching(viewer::PlayerBodyPart::rightFist))
                    throw std::runtime_error("Punch capture must sample the active swing before guard recovery");
            }
            if (pose == 3) {
                for (int f = 0; f < 120 && body.punching(viewer::PlayerBodyPart::rightFist); ++f) {
                    physics->step(1.f / 60, [&](float s) { body.beforeStep(s); }, [&](float s) {
                        body.afterStep(); bodyRenderer.captureBody(body, s); presentation.advance(eye, body.pose());
                    });
                    ++outboundFrames;
                }
                for (int f = 0; f < 3 * outboundFrames / 2; ++f)
                    physics->step(1.f / 60, [&](float s) { body.beforeStep(s); }, [&](float s) {
                        body.afterStep(); bodyRenderer.captureBody(body, s); presentation.advance(eye, body.pose());
                    });
                if (!body.returning(viewer::PlayerBodyPart::rightFist) || body.punching(viewer::PlayerBodyPart::rightFist))
                    throw std::runtime_error("Recovery capture must sample a non-damaging arm still moving toward guard");
            }
            glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE); glDepthRange(0, 1);
            glClearColor(.1f, .2f, .3f, 1); glClearDepth(pose == 4 ? 0 : 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            // The close guard is below the eye camera's field of view. Inspect
            // it externally; the active punch also gets a first-person capture.
            const auto view = pose != 1 ? glm::lookAt(glm::vec3(1.7f, 1.7f, -1.7f), glm::vec3(0, 1.1f, 0), glm::vec3(0, 1, 0)) :
                                         glm::lookAt(eye, eye + glm::vec3(0, 0, -1), glm::vec3(0, 1, 0));
            // Exercise trail blending with non-default caller state, including
            // a fully occluding depth buffer in the final pose.
            glBlendFuncSeparate(GL_ONE, GL_ZERO, GL_ZERO, GL_ONE);
            glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_SUBTRACT);
            if (pose == 1)
                bodyRenderer.drawPose(presentation.pose(.5f), projection * view, width, height,
                                      .5f * viewer::PhysicsWorld::fixedStepSeconds);
            else bodyRenderer.drawBody(body, projection * view, width, height);
            GLint srcRgb = 0, dstRgb = 0, srcAlpha = 0, dstAlpha = 0, equationRgb = 0, equationAlpha = 0;
            glGetIntegerv(GL_BLEND_SRC_RGB, &srcRgb); glGetIntegerv(GL_BLEND_DST_RGB, &dstRgb);
            glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha); glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
            glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRgb); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);
            if (srcRgb != GL_ONE || dstRgb != GL_ZERO || srcAlpha != GL_ZERO || dstAlpha != GL_ONE ||
                equationRgb != GL_FUNC_REVERSE_SUBTRACT || equationAlpha != GL_FUNC_SUBTRACT)
                throw std::runtime_error("Punch motion blur must restore blend functions and equations");
            glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
            std::size_t foreground = 0;
            for (std::size_t i = 0; i < pixels.size(); i += 3)
                if (pixels[i] != pixels[0] || pixels[i+1] != pixels[1] || pixels[i+2] != pixels[2]) ++foreground;
            if ((pose < 4 && foreground < 500) || (pose == 4 && foreground != 0))
                throw std::runtime_error("Melee body must render guard/punch and respect scene depth");
            if (argc > 1 && pose < 4) {
                std::ofstream capture(std::string(argv[1]) + "-body-" + std::to_string(pose) + ".ppm", std::ios::binary);
                capture << "P6\n" << width << ' ' << height << "\n255\n";
                for (int y = height - 1; y >= 0; --y)
                    capture.write(reinterpret_cast<const char*>(pixels.data() + y * width * 3), width * 3);
            }
        }
        viewer::Renderer::checkErrors("weapon overlays and melee body");
        std::cout << "Weapon silhouettes, sword animation and GL state checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
