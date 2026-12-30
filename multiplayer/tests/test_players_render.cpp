#include "client/players.hpp"
#include "player_fall_pose.hpp"
#include "player_vitals.hpp"
#include "application_paths.hpp"
#include "resources.hpp"
#include "collision_world.hpp"
#include "day_night.hpp"
#include "renderer.hpp"
#include "interior_fixture.hpp"
#include "streetlight_fixture.hpp"
#include "player_body.hpp"
#include "player_body_renderer.hpp"
#include "player_fists.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "server/operator_bodies.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_player.hpp"
#include "weapon_overlay.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width = 640, height = 480;
glm::vec3 pixel() {
    std::array<unsigned char, 3> rgb{};
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(width / 2, height / 2, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    return {rgb[0], rgb[1], rgb[2]};
}
std::vector<unsigned char> pixels() {
    std::vector<unsigned char> result(width * height * 3);
    glReadBuffer(GL_COLOR_ATTACHMENT0); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, result.data());
    return result;
}
std::size_t differences(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b) {
    std::size_t result = 0;
    for (std::size_t i = 0; i < a.size(); i += 3)
        if (a[i] != b[i] || a[i+1] != b[i+1] || a[i+2] != b[i+2]) ++result;
    return result;
}
void dayNightPlayers(viewer::Renderer& target, const std::filesystem::path& screenshot) {
    multiplayer::PlayerRenderer renderer;
    multiplayer::CharacterAppearance appearance;
    appearance.rgb.resize(multiplayer::characterTextureBytes);
    for (std::size_t i = 0; i < appearance.rgb.size(); i += 3) {
        appearance.rgb[i] = 210; appearance.rgb[i + 1] = 170; appearance.rgb[i + 2] = 110;
    }
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::PlayerBody body(physics, 1.7f);
    body.follow({0, 1.7f, 0}, {0, 0, 1}, true);
    std::vector<multiplayer::PlayerState> players(4);
    // Left to right: fallback body, physical body, painted body, painted body/arms.
    for (std::size_t i = 0; i < players.size(); ++i) {
        auto& player = players[i];
        player.id = static_cast<std::uint32_t>(i + 2); player.yaw = 90;
        player.movement.feet.x = (float(i) - 1.5f) * 1.6f;
        if (i >= 2) renderer.setAppearance(player.id, appearance);
        if (i % 2) {
            player.melee = body.pose();
            for (auto& part : player.melee.parts) part[3].x += player.movement.feet.x;
            player.melee.eye.x += player.movement.feet.x;
        }
    }
    viewer::Camera camera;
    camera.setPosition({0, .9f, 5}); camera.setOrientation(-90, 0);
    target.render(camera);
    const viewer::SceneDepthScope depth(viewer::sceneClipControl(), false);
    std::vector<unsigned char> day, current;
    std::vector<float> dayDepth(width * height), currentDepth(dayDepth.size());
    const auto clear = [&] {
        glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
        glDepthRange(0, 1); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    };
    const auto render = [&](double hour) {
        clear();
        renderer.draw(camera, players, 1, width, height, 0,
                      viewer::dayNightDisplayTint(viewer::dayNightLighting(hour)));
        current = pixels();
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, currentDepth.data());
    };
    const auto brightness = [&] {
        std::array<double, 4> result{};
        for (std::size_t i = 0; i < dayDepth.size(); ++i)
            if (dayDepth[i] < 1.f)
                result[(i % width) / (width / 4)] += current[i * 3] + current[i * 3 + 1] + current[i * 3 + 2];
        return result;
    };
    render(12); day = current; dayDepth = currentDepth;
    const auto daylight = brightness();
    for (const auto value : daylight)
        if (value < 10000) throw std::runtime_error("Each remote player shading mode must be visible");
    if (!screenshot.empty()) target.writeScreenshot(screenshot.string() + "-day.ppm");
    const auto uninjured = players;
    for (auto& player : players) {
        player.movement.grounded = true;
        player.movement.bodyYawDegrees = 90;
        player.movement.injuryMovement = {.75f, .5f, 1, .5f};
        player.melee.armInjury.x = 1;
    }
    render(12);
    std::array<int, 4> changed{};
    for (std::size_t i = 0; i < dayDepth.size(); ++i)
        if (currentDepth[i] != dayDepth[i]) ++changed[(i % width) / (width / 4)];
    for (int count : changed) if (count < 20)
        throw std::runtime_error("Missing weight shift on a fallback player");
    if (!screenshot.empty()) target.writeScreenshot(screenshot.string() + "-fallback-injuries.ppm");
    players = uninjured;
    // Ensure the painted melee fixture actually exposes arms in front of its box.
    players.back().melee.enabled = false; render(12);
    std::size_t armPixels = 0;
    for (std::size_t i = 0; i < dayDepth.size(); ++i)
        if (i % width >= width * 3 / 4 && currentDepth[i] != dayDepth[i]) ++armPixels;
    if (armPixels < 20) throw std::runtime_error("Painted player fixture must expose physical arms");
    players.back().melee.enabled = true;
    const auto checkTint = [&](double hour) {
        render(hour);
        if (currentDepth != dayDepth) throw std::runtime_error("Day/night tint changed remote player visibility or depth");
        const auto tint = viewer::dayNightDisplayTint(viewer::dayNightLighting(hour));
        for (std::size_t i = 0; i < dayDepth.size(); ++i) if (dayDepth[i] < 1.f)
            for (int channel = 0; channel < 3; ++channel)
                if (std::abs(float(current[i * 3 + channel]) - day[i * 3 + channel] * tint[channel]) > 2)
                    throw std::runtime_error("Day/night tint did not reach a remote body or arm surface");
        return brightness();
    };
    const auto midnight = checkTint(0);
    if (!screenshot.empty()) target.writeScreenshot(screenshot.string() + "-night.ppm");
    const auto dusk = checkTint(18);
    for (std::size_t mode = 0; mode < players.size(); ++mode)
        if (!(midnight[mode] < daylight[mode] * .35 && dusk[mode] > midnight[mode] && dusk[mode] < daylight[mode]))
            throw std::runtime_error("Remote players must dim at midnight and blend through dusk");
    render(12);
    if (current != day || currentDepth != dayDepth) throw std::runtime_error("Returning to noon did not restore remote players");
    render(0); clear(); renderer.draw(camera, players, 1, width, height);
    current = pixels();
    for (std::size_t i = 0; i < day.size(); ++i)
        if (std::abs(int(current[i]) - int(day[i])) > 1)
            throw std::runtime_error("Default remote player tint did not restore daylight after night");

    streetlight_fixture::Lamp lamp;
    viewer::Renderer scene({}, VIEWER_SHADER_DIR);
    scene.resize(width, height);
    scene.setShadows(false);
    scene.setNight(true);
    const auto underLamp = [&](double seconds) {
        scene.render(camera, seconds, [&] {
            renderer.draw(camera, players, 1, width, height, seconds,
                          viewer::dayNightDisplayTint(viewer::dayNightLighting(0)), scene.streetlightFrame());
            current = pixels(); // Exclude the decorative lamp and pavement pass.
        });
        return brightness();
    };
    const auto off = underLamp(1);
    scene.setStreetlights(lamp.poles);
    const auto* prepared = scene.warmMaterials(camera, {});
    if (!prepared) throw std::runtime_error("Missing startup lamp layer for remote players");
    renderer.prepareStreetlights(*prepared);
    const auto bright = underLamp(1);
    const auto flicker = underLamp(0);
    for (std::size_t i = 0; i < players.size(); ++i)
        if (!(bright[i] > off[i] * 1.25 && bright[i] > flicker[i] * 1.2))
            throw std::runtime_error("Streetlight missed a remote player appearance or physical pose");
    scene.setStreetlights({});
    if (underLamp(1) != off) throw std::runtime_error("Remote player retained disabled lighting");

}
void leaningPlayers(const std::filesystem::path& screenshot) {
    multiplayer::PlayerRenderer renderer;
    viewer::Camera camera; camera.setPosition({0,.9f,3}); camera.setOrientation(-90,0);
    multiplayer::PlayerState player; player.id = 2; player.yaw = -90;
    const auto clear = [&] {
        glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
        glClearDepth(1); glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        glViewport(0,0,width,height);
    };
    const auto screenY = [&](float heightMeters) {
        const auto clip = camera.projection(float(width)/height)*camera.view()*glm::vec4(0,heightMeters,0,1);
        return int((clip.y/clip.w*.5f+.5f)*height);
    };
    const auto centroid = [&](const std::vector<unsigned char>& data, int firstY, int lastY) {
        double x = 0, count = 0;
        for (int y=std::max(0,firstY); y<std::min(height,lastY); ++y) for (int col=0; col<width; ++col) {
            const auto i = std::size_t(y*width+col)*3;
            if (data[i]+data[i+1]+data[i+2]>20) { x+=col; ++count; }
        }
        if (count<10) throw std::runtime_error("Lean silhouette is missing");
        return x/count;
    };
    std::array<double,3> heads{}, feet{};
    for (int i=0; i<3; ++i) {
        player.movement.lean = float(i-1); clear(); renderer.draw(camera,{player},1,width,height);
        const auto data = pixels();
        heads[i] = centroid(data,screenY(1.4f),height);
        feet[i] = centroid(data,0,screenY(.18f));
    }
    if (!(heads[0]<heads[1]-20 && heads[2]>heads[1]+20 && std::abs(feet[0]-feet[1])<6 && std::abs(feet[2]-feet[1])<6))
        throw std::runtime_error("Lean must move the upper box sideways while keeping its feet planted");
    if (!screenshot.empty()) {
        camera.setPosition({0,.9f,5}); clear();
        std::vector<multiplayer::PlayerState> poses;
        for (int i=0; i<3; ++i) {
            player.id = std::uint32_t(i+2); player.movement.feet.x = float(i-1)*1.5f;
            player.movement.lean = float(i-1); poses.push_back(player);
        }
        renderer.draw(camera,poses,1,width,height); const auto data = pixels();
        std::ofstream output(screenshot.string()+"-lean.ppm",std::ios::binary);
        output << "P6\n" << width << ' ' << height << "\n255\n";
        for (int y=height-1; y>=0; --y) output.write(reinterpret_cast<const char*>(data.data()+y*width*3),width*3);
    }
}
void customAppearance(const std::filesystem::path& screenshot) {
    multiplayer::PlayerRenderer renderer;
    multiplayer::CharacterAppearance appearance; appearance.rgb.resize(multiplayer::characterTextureBytes);
    const std::array<glm::u8vec3, 6> colors{{{220,30,40},{20,210,50},{30,40,220},{210,180,20},{200,30,190},{20,180,200}}};
    for (int face = 0; face < 6; ++face) for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) {
        const auto offset = ((std::size_t(face) * 256 + y) * 256 + x) * 3;
        for (int c = 0; c < 3; ++c) appearance.rgb[offset + c] = colors[face][c];
    }
    // A distinct top-left mark checks both handedness and vertical UV origin.
    for (int y = 32; y < 96; ++y) for (int x = 32; x < 96; ++x) {
        const auto i = (y * 256 + x) * 3;
        appearance.rgb[i] = 15; appearance.rgb[i + 1] = 240; appearance.rgb[i + 2] = 60;
    }
    renderer.setAppearance(2, appearance);
    multiplayer::PlayerState player; player.id = 2; player.yaw = 90;
    viewer::Camera camera;
    const auto draw = [&] {
        glDisable(GL_SCISSOR_TEST); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glClearDepth(1);
        glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glViewport(0,0,width,height);
        renderer.draw(camera, {player}, 1, width, height);
    };
    const std::array<glm::vec3, 6> eyes{{{0,.9f,3},{0,.9f,-3},{3,.9f,0},{-3,.9f,0},{0,3,0},{0,-2,0}}};
    const std::array<glm::vec2, 6> looks{{{-90,0},{90,0},{180,0},{0,0},{-90,-89},{-90,89}}};
    for (int face = 0; face < 6; ++face) {
        camera.setPosition(eyes[face]); camera.setOrientation(looks[face].x, looks[face].y); draw();
        if (glm::length(pixel() - glm::vec3(colors[face])) > 4) throw std::runtime_error("Custom character side is missing, culled or mapped to the wrong texture");
    }
    camera.setPosition(eyes[0]); camera.setOrientation(-90,0); draw();
    const auto clip = camera.projection(float(width) / height) * camera.view() * glm::vec4(-.15f,1.35f,.2f,1);
    std::array<unsigned char, 3> marked{};
    glReadPixels(int((clip.x/clip.w*.5f+.5f)*width), int((clip.y/clip.w*.5f+.5f)*height), 1,1,GL_RGB,GL_UNSIGNED_BYTE,marked.data());
    if (std::abs(int(marked[1]) - 240) > 3) throw std::runtime_error("Character icon/painting is mirrored or upside-down");
    if (!screenshot.empty()) {
        const auto image = pixels();
        std::ofstream output(screenshot.string() + "-appearance.ppm", std::ios::binary);
        output << "P6\n" << width << ' ' << height << "\n255\n";
        for (int y = height - 1; y >= 0; --y) output.write(reinterpret_cast<const char*>(image.data() + y * width * 3), width * 3);
    }
    auto physics = std::make_shared<viewer::PhysicsWorld>(); viewer::PlayerBody body(physics, 1.7f);
    body.follow({0,1.7f,0}, {0,0,1}, true); player.melee = body.pose(); draw();
    const auto head = camera.projection(float(width) / height) * camera.view() * glm::vec4(0,1.62f,.2f,1);
    glReadPixels(int((head.x/head.w*.5f+.5f)*width), int((head.y/head.w*.5f+.5f)*height), 1,1,GL_RGB,GL_UNSIGNED_BYTE,marked.data());
    if (std::abs(int(marked[0]) - 220) > 3) throw std::runtime_error("Melee mode lost the custom character's authored head/face region");
    player.melee.enabled = false;
    // At yaw -90 the authored front must face north (-Z).
    player.yaw = -90; camera.setPosition(eyes[1]); camera.setOrientation(90,0); draw();
    if (glm::length(pixel() - glm::vec3(colors[0])) > 4) throw std::runtime_error("Character face does not follow camera yaw");
    renderer.removeAppearance(2); draw();
    if (glm::length(pixel() - glm::vec3(colors[0])) < 20) throw std::runtime_error("Disconnect did not release the player appearance");
}
void worldWeapons(const std::filesystem::path& screenshot) {
    viewer::WeaponOverlay geometry(VIEWER_SHADER_DIR, VIEWER_WEAPON_ASSETS);
    multiplayer::RemoteWeaponPlayback playback;
    multiplayer::PlayerState player; player.id = 2; player.slot = 2;
    player.movement.feet = {0, 0, -3}; player.yaw = 0;
    viewer::Camera camera; camera.setPosition({.25f, 1.5f, 0}); camera.setOrientation(-90, 0);
    const auto clear = [](double depth) {
        glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE);
        // Avoid half-byte rounding differences between fast clears and blended draws.
        glClearDepth(depth); glClearColor(26.f/255, 51.f/255, 76.f/255, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    };
    const auto unusualState = [] {
        glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT); glFrontFace(GL_CW); glDepthFunc(GL_GREATER); glDepthMask(GL_FALSE);
        glDepthRange(.2, .8); glEnable(GL_SCISSOR_TEST); glScissor(0, 0, width, height);
        glUseProgram(0); glBindVertexArray(0);
    };
    const auto checkState = [](double expectedClearDepth) {
        GLint program = -1, vao = -1, front = 0, cull = 0, function = 0;
        GLboolean write = GL_TRUE; GLdouble depthRange[2]{}, clearDepth = -1;
        glGetIntegerv(GL_CURRENT_PROGRAM, &program); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_FRONT_FACE, &front); glGetIntegerv(GL_CULL_FACE_MODE, &cull);
        glGetIntegerv(GL_DEPTH_FUNC, &function); glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
        glGetDoublev(GL_DEPTH_RANGE, depthRange); glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth);
        if (glIsEnabled(GL_DEPTH_TEST) || !glIsEnabled(GL_BLEND) || !glIsEnabled(GL_CULL_FACE) ||
            !glIsEnabled(GL_SCISSOR_TEST) || program != 0 || vao != 0 || front != GL_CW || cull != GL_FRONT ||
            function != GL_GREATER || write || std::abs(depthRange[0]-.2) > 1e-6 ||
            std::abs(depthRange[1]-.8) > 1e-6 || clearDepth != expectedClearDepth)
            throw std::runtime_error("World weapon draw leaked GL state");
    };
    for (const float yaw : {0.f, 180.f}) {
        player.yaw = yaw;
        const auto sample = playback.sample(player, 0);
        if (!sample) throw std::runtime_error("World weapon fixture has no equipped gun");
        clear(1); const auto background = pixels(); unusualState();
        geometry.drawWorld(sample->slot, camera, float(width)/height, sample->eyeToWorld);
        checkState(1);
        const auto visible = pixels();
        if (differences(background, visible) < 100)
            throw std::runtime_error("Remote weapon has no visible side silhouette with normal world culling");
        if (!screenshot.empty()) {
            std::ofstream capture(screenshot.string() + (yaw == 0 ? "-gun-right.ppm" : "-gun-left.ppm"), std::ios::binary);
            capture << "P6\n" << width << ' ' << height << "\n255\n";
            for (int y = height - 1; y >= 0; --y)
                capture.write(reinterpret_cast<const char*>(visible.data() + y * width * 3), width * 3);
            if (!capture) throw std::runtime_error("Cannot save remote weapon capture");
        }
        // A foreground wall's depth must survive this scene draw. Clearing
        // depth as in the local overlay would incorrectly reveal the gun.
        clear(0); unusualState();
        geometry.drawWorld(sample->slot, camera, float(width)/height, sample->eyeToWorld);
        checkState(0);
        if (pixels() != background) throw std::runtime_error("Remote weapon cleared or bypassed foreground scene depth");
    }
    glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
    glCullFace(GL_BACK); glFrontFace(GL_CCW); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE); glDepthRange(0, 1);
    player.yaw = 0;
    multiplayer::PlayerRenderer bodyOnly, equipped(&geometry);
    clear(1); bodyOnly.draw(camera, {player}, 1, width, height); const auto body = pixels();
    clear(1); equipped.draw(camera, {player}, 1, width, height);
    if (differences(body, pixels()) < 100) throw std::runtime_error("Remote player did not draw its borrowed firearm geometry");
    clear(1); const auto background = pixels(); equipped.draw(camera, {player}, player.id, width, height);
    if (pixels() != background) throw std::runtime_error("Local player drew an additional world-space weapon");
    player.slot = viewer::swordSlot;
    const auto effects = equipped.weaponEffects({player}, 1, 0);
    if (effects.lights.size() != 1 || effects.lights.front().color.b <= effects.lights.front().color.r ||
        !effects.flames.empty() || !equipped.weaponEffects({player}, player.id, 0).lights.empty())
        throw std::runtime_error("Only the remote Laser Sword should contribute a blue world light");
    clear(1); equipped.draw(camera, {player}, 1, width, height);
    const auto visible = pixels();
    std::size_t blue = 0;
    for (std::size_t i = 0; i < visible.size(); i += 3)
        if (visible[i+2] > body[i+2] + 30 && visible[i+2] > visible[i] + 80) ++blue;
    if (blue < 100) throw std::runtime_error("Remote Laser Sword was invisible");
    if (!screenshot.empty()) {
        std::ofstream capture(screenshot.string() + "-laser-sword.ppm", std::ios::binary);
        capture << "P6\n" << width << ' ' << height << "\n255\n";
        for (int y = height - 1; y >= 0; --y)
            capture.write(reinterpret_cast<const char*>(visible.data() + y * width * 3), width * 3);
    }
    clear(0); const auto wall = pixels();
    equipped.draw(camera, {player}, 1, width, height);
    if (pixels() != wall) throw std::runtime_error("Remote Laser Sword or glow bypassed foreground depth");
    player.weaponSwitchRemaining = .1f;
    if (!equipped.weaponEffects({player}, 1, 0).lights.empty())
        throw std::runtime_error("A hidden Laser Sword must stop lighting the scene during a weapon switch");
    glClearDepth(1);
}
void riggedPlayers(const std::filesystem::path& screenshot) {
    using namespace multiplayer;
    viewer::Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-10,0,-10}, {-10,0,10}, {10,0,10}, {10,0,-10}, "terrain");
    interior_fixture::bounds(model);
    const viewer::CollisionWorld world(model);
    viewer::Camera camera;
    camera.setPosition({0, 1, 3});
    camera.setOrientation(-90, -2);
    viewer::Renderer scene(model, VIEWER_SHADER_DIR);
    scene.resize(width, height);
    scene.setShadows(false);
    scene.setHaze(false);
    scene.setGroundFog(false);
    {
        viewer::WeaponOverlay weapons(VIEWER_SHADER_DIR, VIEWER_WEAPON_ASSETS);
        PlayerRenderer armed(&weapons);
        if (!armed.loadLocalRig(nullptr,viewer::playerOutfit(),true))
            throw std::runtime_error("Cannot load the armed player rig");
        viewer::Camera side;
        side.setPosition({.35f,1.42f,1.25f});
        side.setOrientation(-90,0);
        PlayerState actor;
        actor.id = 2; actor.movement.grounded = true;
        actor.yaw = actor.movement.bodyYawDegrees = 0;
        const auto firearm = [&](float raise) {
            actor.firearm = {raise, {.004f*raise, -.002f*raise}};
            const double seconds = actor.slot + .4 * raise;
            armed.updateLocomotion({actor},1,seconds,world);
            scene.render(side,seconds,[&] { armed.draw(side,{actor},1,width,height,seconds); });
            if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-grip-" +
                std::to_string(actor.slot) + (raise ? "-aimed.ppm" : "-ready.ppm"));
            return pixels();
        };
        for (actor.slot = 0; actor.slot < 3; ++actor.slot) {
            const auto ready = firearm(0);
            if (differences(ready,firearm(1)) < 1000)
                throw std::runtime_error("Remote player did not visibly raise the firearm");
        }
    }
    PlayerRenderer renderer;
    if (!renderer.loadLocalRig(nullptr,viewer::playerOutfit(),true))
        throw std::runtime_error("Cannot load the player model and animation clips");
    {
        auto physics=std::make_shared<viewer::PhysicsWorld>();
        viewer::PhysicsScene floor(physics,world,model.boundsMin,model.boundsMax);
        OperatorBodies bodies;
        CharacterAppearance original;
        original.base=viewer::dye(0x7adac0);
        original.ink=viewer::dye(0x24102d);
        original.rgb.resize(characterTextureBytes);
        for (std::size_t i=0;i<original.rgb.size();++i) original.rgb[i]=original.base[i%3];
        auto& outfit=original.outfit.emplace();
        for (const auto* name:{"beret","varsity","work","jeans","socks"}) {
            const auto& style=*viewer::clothingStyle(name);
            outfit[style.slot]=viewer::ClothingItem(style);
        }
        outfit[viewer::ClothingSlot::Upper].colors[0]=viewer::dye(0xc03751);
        OperatorBody initial;
        initial.parts=viewer::playerFallPose({0,.99f,0},90,0,0,0).parts;
        initial.appearance=std::make_shared<const std::vector<std::uint8_t>>(encodeCharacterAppearance(original));
        bodies.add(physics,initial,{.5f,0,.4f});
        for (int n=0;n<150;++n) physics->step(tickSeconds,[&](float) { bodies.prepare(floor); });
        const auto fallen=bodies.nearby(camera.position());
        if (fallen.size()!=1 || (fallen[0].parts[2]*glm::vec4(0,1.56f,0,1)).y>.8f)
            throw std::runtime_error("Operator body did not fall on the terrain");
        const auto bodyId=fallen[0].appearanceId;
        renderer.setAppearance(bodyId,decodeCharacterAppearance(*fallen[0].appearance));
        viewer::Camera view;
        view.setPosition({.45f,2.1f,2.5f});
        view.setOrientation(-90,-42);
        scene.render(view,0,[]{});
        const auto empty=pixels();
        scene.render(view,0,[&] { renderer.draw(view,{},1,width,height,0,glm::vec3(1),scene.streetlightFrame(),fallen); });
        if (differences(empty,pixels())<500 || glGetError()!=GL_NO_ERROR)
            throw std::runtime_error("The fallen player rig did not render");
        if (!screenshot.empty()) scene.writeScreenshot(screenshot.string()+"-operator.ppm");
        // A face-up pose keeps the number, dyed sleeves, hat and expression visible.
        auto pose=fallen;
        pose[0].parts.fill(glm::rotate(glm::translate(glm::mat4(1),{0,.23f,.95f}),glm::radians(-90.f),{1,0,0}));
        view.setPosition({0,1.95f,.25f});
        view=view.aimed(glm::vec3(0,.18f,-.21f)-view.position());
        const auto drawBody=[&] {
            scene.render(view,0,[&] { renderer.draw(view,{},1,width,height,0,glm::vec3(1),scene.streetlightFrame(),pose); });
            return pixels();
        };
        const auto withKit=drawBody();
        if (!screenshot.empty()) scene.writeScreenshot(screenshot.string()+"-outfit.ppm");
        renderer.setAppearance(2,original);
        renderer.removeAppearance(2);
        auto replacement=original;
        replacement.outfit->slots={};
        renderer.setAppearance(2,replacement);
        if (drawBody()!=withKit) throw std::runtime_error("Changing player appearance changed a fallen operator");
        auto noContrast=original;
        noContrast.ink=noContrast.base;
        renderer.setAppearance(bodyId,noContrast);
        if (differences(withKit,drawBody())<100)
            throw std::runtime_error("The fallen face stamp did not render in the operator's ink color");
        renderer.setAppearance(bodyId,replacement);
        if (differences(withKit,drawBody())<1000) throw std::runtime_error("Fallen operator ignored outfit");
        renderer.removeAppearance(bodyId);
        renderer.removeAppearance(2);
    }
    std::vector<PlayerState> players(3);
    for (int i = 0; i < 3; ++i) {
        auto& p = players[i];
        p.id = i + 2;
        p.yaw = p.movement.bodyYawDegrees = 90;
        p.movement.feet = {float(i - 1) * .85f, .002f, 0};
        p.movement.grounded = true;
    }
    CharacterAppearance paint;
    paint.rgb.resize(characterTextureBytes);
    for (std::size_t i = 0; i < paint.rgb.size(); i += 3) {
        const auto x = (i / 3) % characterTextureResolution;
        const auto y = (i / 3) / characterTextureResolution;
        const bool stamp = y >= 32 && y < 62 && x >= 70 && x <= 186;
        paint.rgb[i] = stamp ? 245 : 40;
        paint.rgb[i + 1] = stamp ? 45 : 218;
        paint.rgb[i + 2] = stamp ? 33 : 159;
    }
    renderer.setAppearance(2, paint);
    renderer.setAppearance(4, paint);
    PlayerPoseSources sources;
    const auto render = [&](double t) {
        renderer.updateLocomotion(players, 1, t, world, sources);
        scene.render(camera, t, [&] {
            renderer.draw(camera, players, 1, width, height, t, glm::vec3(1), scene.streetlightFrame());
        });
        return pixels();
    };
    const auto rest = render(0);
    int red = 0, misplaced = 0, green = 0, blue = 0;
    for (std::size_t i = 0; i < rest.size(); i += 3) {
        if (rest[i] > 120 && rest[i] > 3 * rest[i+1]) {
            ++red;
            if (i / (3 * width) < height * .64f) ++misplaced;
        }
        if (rest[i+1] > 110 && rest[i+1] > 3 * rest[i]) ++green;
        if (rest[i+2] > 120 && rest[i+2] > 1.25f * rest[i+1] && rest[i] < 160) ++blue;
    }
    if (red < 20 || misplaced > 0 || green < 500 || blue < 200)
        throw std::runtime_error("Rigged appearance, face or unpainted player missing or misplaced");
    if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-rig.ppm");
    // Remote physical poses use the same metre-scale bind deltas as the local limbs.
    for (auto& p : players) {
        const auto hips = p.movement.feet + glm::vec3(0,.92f,0);
        p.physical = std::make_shared<viewer::PhysicalPlayerPose>(
            viewer::playerFallPose(hips, p.id==4 ? 160.f : 20.f, p.id==2 ? 54.f : 0.f, 0, p.id==2 ? 0.f : 1.f));
    }
    const auto fallen = render(.1);
    if (differences(fallen,rest)<1000) throw std::runtime_error("Remote fall did not replace standing locomotion");
    if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-fall.ppm");
    {
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::PhysicsScene floor(physics,world,model.boundsMin,model.boundsMax);
        viewer::FPSController controller;
        viewer::PlayerVitals vitals;
        viewer::PlayerFall fall;
        viewer::FPSInput input;
        input.curl = true;
        if (!controller.spawn({0,1.7f,0},world)) throw std::runtime_error("No floor for player tuck");
        for (int tick=0;tick<120;++tick) {
            fall.input(tickSeconds,input,false,controller,world,physics);
            physics->step(tickSeconds,[&](float) { fall.prepare(floor); },
                [&](float dt) { fall.finish(dt,controller,vitals,world); });
        }
        auto curled = players[1];
        CharacterAppearance outfit;
        outfit.base=viewer::dye(0xe4b287);
        outfit.ink=viewer::dye(0x24102d);
        outfit.rgb.resize(characterTextureBytes);
        for (std::size_t i=0;i<outfit.rgb.size();++i) outfit.rgb[i]=outfit.base[i%3];
        auto& kit = outfit.outfit.emplace();
        for (const auto* name:{"varsity","work","jeans","socks"}) {
            const auto& style=*viewer::clothingStyle(name);
            kit[style.slot]=viewer::ClothingItem(style);
        }
        kit[viewer::ClothingSlot::Upper].colors[0]=viewer::dye(0xb03734);
        renderer.setAppearance(curled.id,outfit);
        curled.physical = std::make_shared<viewer::PhysicalPlayerPose>(fall.pose());
        curled.movement = controller.movementState();
        renderer.updateLocomotion({curled},1,2.,world,sources);
        const auto& parts = fall.pose().parts;
        const auto hips = glm::vec3(parts[0]*glm::vec4(0,.89f,0,1));
        const auto centre = glm::mix(hips,fall.pose().eye(),.55f);
        const auto front = glm::normalize(glm::vec3(parts[1][2])*glm::vec3(1,0,1));
        viewer::Camera view;
        for (int i=0;i<2;++i) {
            view.setPosition(centre + (i ? .45f*front+glm::vec3(0,1.25f,0) : 1.35f*front+glm::vec3(0,.45f,0)));
            view = view.aimed(centre-view.position());
            scene.render(view,2.,[&] { renderer.draw(view,{curled},1,width,height); });
            if (!screenshot.empty()) scene.writeScreenshot(screenshot.string()+"-tuck-"+std::to_string(i)+".ppm");
        }
        renderer.removeAppearance(curled.id);
    }
    for (auto& p : players) p.physical.reset();
    renderer.resetLocomotion();
    render(0);
    // Repaint the same motion sample at close range. The forearm must
    // change color while the glove keeps its own panels and cuff.
    viewer::Camera detail;
    detail.setPosition({.91f, .93f, .39f});
    detail.setOrientation(-149, -6);
    scene.render(detail);
    const auto background = pixels();
    const auto closeUp = [&] {
        scene.render(detail, 0, [&] { renderer.draw(detail, {players[1]}, 1, width, height); });
        return pixels();
    };
    const auto original = closeUp();
    if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-glove.ppm");
    renderer.setAppearance(3, paint);
    const auto painted = closeUp();
    renderer.removeAppearance(3);
    int preserved = 0;
    for (std::size_t i = 0; i < original.size(); i += 3) {
        const auto same = [&](const auto& data) {
            return std::equal(original.begin() + i, original.begin() + i + 3, data.begin() + i);
        };
        if (!same(background) && same(painted)) ++preserved;
    }
    if (preserved < 500 || differences(original, painted) < 500)
        throw std::runtime_error("Character paint must change the arm and leave the glove intact");
    // Same root travel, with opposite injured sides flanking a healthy walker.
    players[0].movement.injuryMovement = {.75f, .5f, 1, .5f};
    players[2].movement.injuryMovement = {.75f, .5f, .5f, 1};
    players[0].melee.armInjury.x = players[2].melee.armInjury.y = 1;
    for (auto& p : players) p.movement.feet.z = -1.5f;
    for (int tick = 0; tick <= 90; ++tick) {
        for (auto& p : players) p.movement.feet.z += .018f;
        const double seconds = 1. + tick / 60.;
        if (tick == 61 || tick == 83) {
            render(seconds);
            if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-limp-" + std::to_string(tick) + ".ppm");
        } else renderer.updateLocomotion(players, 1, seconds, world);
    }
    for (auto& p : players) {
        p.movement.feet.z = 0;
        p.movement.injuryMovement = {};
        p.melee.armInjury = {};
    }
    renderer.resetLocomotion();
    if (render(0) != rest) throw std::runtime_error("Reset carried injury animation into a healthy pose");
    for (int i = 1; i <= 30; ++i) {
        players[0].movement.feet.z += .025f;
        players[1].movement.lean = i / 30.f;
        players[2].movement.bodyYawDegrees -= 3;
        renderer.updateLocomotion(players, 1, i / 60., world);
    }
    const auto moving = render(.5);
    if (differences(rest, moving) < 1000) throw std::runtime_error("Remote pose stayed frozen");
    if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-rig-moving.ppm");
    players[1].movement.stance = viewer::PlayerStance::Crouched;
    players[1].movement.posture = 1;
    const auto mixed = render(.51);
    if (differences(mixed, moving) < 500) throw std::runtime_error("Standing rig persisted in crouch");
    players[0].movement.stance = viewer::PlayerStance::Prone;
    players[0].movement.posture = 2;
    players[1].movement.lean = 0;
    players[1].holdingProp = true;
    players[2].movement.bodyYawDegrees = 90;
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::PlayerBody body(physics, 1.7f);
    body.follow(players[2].movement.feet + glm::vec3(0, 1.7f, 0), {0,0,1}, true);
    players[2].melee = body.pose();
    const auto stances = render(.8);
    int lowFace = 0, highFace = 0;
    for (std::size_t i = 0; i < stances.size(); i += 3) {
        if (stances[i] <= 120 || stances[i] <= 3 * stances[i+1]) continue;
        const auto row = i / (3 * width);
        const auto column = (i / 3) % width;
        if (column < width / 2 && row < height / 2) ++lowFace;
        if (column > width / 2 && row > height / 2) ++highFace;
    }
    if (lowFace < 10 || highFace < 10) throw std::runtime_error("Prone or physical pose lost its painted face");
    if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-rig-stances.ppm");

    viewer::VehicleLayer cars(physics);
    cars.add({-.32f,.45f,0}, glm::radians(180.f));
    sources.vehicles = &cars;
    for (int i : {0, 2}) {
        players[i].vehicle = 0;
        players[i].seat = i / 2;
        players[i].melee = {};
    }
    players[1].movement.feet.x = .86f;
    players[1].holdingProp = false;
    const auto seats = render(.95);
    if (!screenshot.empty()) scene.writeScreenshot(screenshot.string() + "-rig-seats.ppm");
    // Prediction moves the chassis before the next player sample arrives.
    auto car = cars.pose(0);
    car.chassis.center.x += .25f;
    cars.setPose(0, car, {});
    if (differences(seats, render(.95)) < 500)
        throw std::runtime_error("Seated players did not follow the predicted chassis");
    streetlight_fixture::Lamp lamp;
    scene.setNight(true);
    scene.setStreetlights(lamp.poles);
    render(1);
    if (!screenshot.empty()) {
        scene.setNight(false);
        camera.setPosition({.55f,1,4.2f});
        for (int i=0; i<3; ++i) {
            auto& p = players[i];
            p.vehicle = noVehicle;
            p.movement = {};
            p.movement.feet = {1.1f*(i-1),.3f,0};
            p.yaw = p.movement.bodyYawDegrees = 90.f-45.f*i;
            p.movement.water.swimming = true;
            p.movement.posture = 1;
            p.movement.stance = viewer::PlayerStance::Crouched;
        }
        for (int i=0; i<48; ++i) {
            players[1].movement.feet.z += .012f;
            players[2].movement.feet.x += .018f;
            render(1.5+i/60.);
        }
        scene.writeScreenshot(screenshot.string()+"-swim.ppm");
    }
    viewer::Renderer::checkErrors("rigged players, fallbacks and streetlights");
}

void escapeViews(const std::filesystem::path& output) {
    using namespace viewer;
    using namespace multiplayer;
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model,{-10,0,-10},{-10,0,10},{10,0,10},{10,0,-10},"terrain");
    interior_fixture::bounds(model);
    CollisionWorld world(model);
    Renderer scene(model,VIEWER_SHADER_DIR);
    scene.resize(width,height);
    scene.setShadows(false); scene.setHaze(false); scene.setGroundFog(false);
    scene.setVehicleAssets(resourceRoot()/"assets/vehicles/models",&world);
    PlayerBodyRenderer arms(VIEWER_SHADER_DIR);
    PlayerRenderer other;
    if (!other.loadLocalRig(&arms)) throw std::runtime_error("Missing vehicle escape rig");
    const auto type = loadVehicleConfig(resourceRoot()/"vehicles/toyota_corolla_1999.toml");
    for (int roll : {0,-90,180}) {
        VehicleLayer cars(std::make_shared<PhysicsWorld>(),{type});
        world.setVehicles(&cars);
        const auto rotation = glm::angleAxis(glm::radians(float(roll)),glm::vec3(0,0,1));
        cars.add({0,roll==-90 ? .83f : roll ? .71f : vehiclePivotHeight,0},rotation);
        VehiclePlayer local;
        CameraRig rig(world,model.boundsMin,model.boundsMax,1.5f);
        local.followCar(0,cars,rig.camera());
        rig.camera().setOrientation(roll==180 ? 0 : 180,roll==-90 ? 76 : 0);
        if (!local.punchWindow(cars,world,rig.camera().direction())) throw std::runtime_error("Missing glass strike");
        PlayerState actor;
        actor.id=2; actor.vehicle=0; actor.seat=0;
        actor.yaw=rig.camera().yawDegrees(); actor.pitch=rig.camera().pitchDegrees();
        other.resetLocomotion();
        for (int frame=0;frame<=117;++frame) {
            FPSInput input;
            input.forward=frame>=30 && frame<45;
            input.yawDegrees=rig.camera().yawDegrees();
            input.pitchDegrees=rig.camera().pitchDegrees();
            // Look down the path at the hands after the outward strike.
            if (frame==45) rig.camera().setOrientation(roll==180 ? 0 : 180,roll==-90 ? -55 : -38);
            local.move(1.f/60,input,cars,rig,world);
            local.updateCamera(cars,rig.camera(),world);
            actor.vehicleStrike=local.access().strike;
            actor.vehicleClimb=local.access().climb;
            actor.movement=rig.player().movementState();
            other.updateLocomotion({actor},1,frame/60.,world,{&cars});
            if (const auto traversal=local.traversalPose(cars))
                arms.updateTraversal(*traversal,world,1.f/60,rig.camera().position());
            if (frame!=11 && frame!=74 && frame!=95 && frame!=117) continue;
            const auto prefix=output.string()+"-escape-"+std::to_string(roll)+"-"+std::to_string(frame);
            if (!local.busy()) throw std::runtime_error("Missing vehicle escape pose");
            scene.updateVehicles(cars,0);
            scene.render(rig.camera(),frame/60.,[&] {
                arms.drawDriver(local,cars,scene.drivingSeat(),rig.camera(),width,height,nullptr,glm::vec3(1));
            });
            scene.writeScreenshot(prefix+"-local.ppm");
            const float side=roll==180 ? 1.f : -1.f;
            Camera view;
            const glm::vec3 focus(side*.6f,roll==-90 ? 1.65f : roll ? .6f : 1.1f,0);
            view.setPosition(focus+glm::vec3(side*1.9f,roll==-90 ? 1.75f : .45f,2.1f));
            view=view.aimed(focus-view.position());
            scene.updateVehicles(cars);
            scene.render(view,frame/60.,[&] {other.draw(view,{actor},1,width,height,frame/60.);});
            scene.writeScreenshot(prefix+"-remote.ppm");
        }
        world.setVehicles(nullptr);
    }
}
void kickViews(const std::filesystem::path& screenshot) {
    using namespace viewer;
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-10,0,-10}, {-10,0,10}, {10,0,10}, {10,0,-10}, "terrain");
    interior_fixture::bounds(model);
    CollisionWorld world(model);
    Renderer scene(model, VIEWER_SHADER_DIR);
    scene.resize(width, height);
    scene.setShadows(false); scene.setHaze(false); scene.setGroundFog(false);
    PlayerBodyRenderer local(VIEWER_SHADER_DIR);
    multiplayer::PlayerRenderer other;
    if (!other.loadLocalRig(&local)) throw std::runtime_error("Missing kick rig");
    Camera eye, side;
    eye.setPosition({0,1.7f,0});
    side.setPosition({1.9f,1,-.60f});
    side = side.aimed(glm::vec3(0,.92f,-.2f) - side.position());
    multiplayer::PlayerState player;
    player.id = 2;
    player.slot = kickSlot;
    player.movement.grounded = true;
    player.yaw = player.movement.bodyYawDegrees = -90;
    const PlayerGaits clips(multiplayer::resourceRoot() / "assets/player/locomotion.json");
    int step = 0;
    for (const int pitch : {0, -15, -30, -58, -82}) {
        player.pitch = float(pitch);
        eye.setOrientation(player.yaw, player.pitch);
        PlayerKick kick;
        if (!kick.start(player.movement.exertion, player.movement, 0, player.pitch, clips, world))
            throw std::runtime_error("Kick preview rejected");
        for (int tick = 0; tick <= 40; ++tick) {
            const double seconds = step++ / 60.;
            player.kick = kick.pose(tick / 60.);
            local.updateTraversal(player.movement, world, 1.f/60, eye.position(), true, player.kick);
            other.updateLocomotion({player}, 1, seconds, world);
            if (tick != 10 && tick != 13 && tick != 15 && tick != 20) continue;
            const auto prefix = screenshot.string() + "-kick" + std::to_string(pitch) + "-" + std::to_string(tick);
            scene.render(eye, seconds, [&] {
                local.drawPose({}, eye.projection(float(width)/height) * eye.view(), width, height, 0);
            });
            scene.writeScreenshot(prefix + "-local.ppm");
            scene.render(side, seconds, [&] { other.draw(side, {player}, 1, width, height); });
            scene.writeScreenshot(prefix + "-side.ppm");
        }
    }
}
void punchViews(const std::filesystem::path& screenshot) {
    using namespace viewer;
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-10,0,-10}, {-10,0,10}, {10,0,10}, {10,0,-10}, "terrain");
    interior_fixture::bounds(model);
    CollisionWorld world(model);
    Renderer scene(model, VIEWER_SHADER_DIR);
    scene.resize(width, height);
    scene.setShadows(false); scene.setHaze(false); scene.setGroundFog(false);
    PlayerBodyRenderer arms(VIEWER_SHADER_DIR);
    multiplayer::PlayerRenderer other;
    if (!other.loadLocalRig(&arms)) throw std::runtime_error("Cannot load first-person fists");
    Camera camera;
    camera.setPosition({0,1.7f,0}); camera.setOrientation(-90,0);
    Camera observer;
    observer.setPosition({1.35f,1.4f,-1.7f}); observer.setOrientation(132,-10);
    auto physics = std::make_shared<PhysicsWorld>();
    PlayerBody body(physics,1.7f);
    body.follow(camera.position(), camera.direction(), true);
    multiplayer::PlayerState player;
    player.id = 2;
    player.slot = punchSlot;
    player.movement.grounded = true;
    player.yaw = player.movement.bodyYawDegrees = -90;
    PlayerHealth health;
    scene.render(camera);
    const auto empty = pixels();
    int step = 0;
    const auto checkArm = [&](const std::string& phase) {
        const auto palette = firstPersonPunchMatrices(player.melee, camera.direction());
        for (int hand = 0; hand < 2; ++hand) {
            const playerRig::Side side(hand);
            const auto joint = [&](int bone, glm::vec3 p) {
                return glm::vec3(palette[bone] * glm::vec4(p,1));
            };
            const auto separation = [&](int a, int b, glm::vec3 p) {
                return glm::distance(joint(a,p), joint(b,p));
            };
            if (!(separation(side.arm,side.forearm,side.elbow) < .0001f &&
                  separation(side.forearm,side.hand,side.wrist) < .0001f))
                throw std::runtime_error("First-person arm detached at " + phase);
            const auto physical = body.fistPosition(hand != 0);
            if (glm::distance(physical, camera.position()) > .62f &&
                !(glm::distance(joint(side.hand,side.palm), physical) < .001f))
                throw std::runtime_error("Extended palm missed physical contact at " + phase);
        }
    };
    const auto capture = [&](const std::string& phase) {
        player.melee = body.presentationPose(health);
        checkArm(phase);
        const auto vp = camera.projection(float(width)/height) * camera.view();
        scene.render(camera, step/60., [&] {
            arms.drawPose(player.melee, vp, width, height, 0, scene.streetlightFrame(), camera.direction());
        });
        const auto first = pixels();
        if (!screenshot.empty()) scene.writeScreenshot(screenshot.string()+"-fists-"+phase+".ppm");
        other.updateLocomotion({player}, 1, step/60., world);
        scene.render(observer, step/60., [&] { other.draw(observer, {player}, 1, width, height); });
        if (!screenshot.empty()) scene.writeScreenshot(screenshot.string()+"-remote-"+phase+".ppm");
        return first;
    };
    const auto guard = capture("guard");
    if (differences(guard, empty) < 1200) throw std::runtime_error("First-person guard missing");
    const auto advance = [&](int count) {
        for (int i = 0; i < count; ++i) {
            physics->step(1.f/60, [&](float dt) { body.beforeStep(dt); }, [&](float dt) {
                body.afterStep(); arms.capturePose(body.presentationPose(health), dt);
            });
            ++step;
            player.melee = body.presentationPose(health);
            checkArm(std::to_string(step));
            other.updateLocomotion({player}, 1, step/60., world);
        }
    };
    health.addInjury({InjuryBodyPart::LeftUpperArm, InjuryType::Bruise, .1f, 0, 1});
    advance(1);
    if (differences(capture("injured"), guard) < 400)
        throw std::runtime_error("An injured fist did not lower in first person");
    body.setGuard(true);
    advance(12);
    const auto raised = capture("block");
    if (differences(raised, guard) < 1400 || !body.block({0,0,1}))
        throw std::runtime_error("Raised guard failed to cover the view or intercept a frontal hit");
    advance(1);
    if (differences(capture("deflect"), raised) < 600)
        throw std::runtime_error("Deflected strike produced no visible recoil");
    advance(12);
    if (body.block({0,0,1}, false)) throw std::runtime_error("Unaffordable guard blocked a hit");
    advance(2);
    if (differences(capture("break"), raised) < 1200)
        throw std::runtime_error("Guard break left the hands raised");
    advance(24);
    if (differences(capture("restored"), raised) > 200)
        throw std::runtime_error("Raised hands failed to recover from guard break");
    body.setGuard(false);
    advance(12);
    for (const auto style : {PunchStyle::straight, PunchStyle::leftHook, PunchStyle::rightHook, PunchStyle::rising}) {
        const auto target = camera.position() + camera.direction() * body.estimatedPunchReach();
        if (!body.punch(camera.direction(), &target, style)) throw std::runtime_error("Punch did not start");
        advance(5);
        const auto id = std::to_string(int(style));
        const auto middle = capture(id + "-mid");
        advance(4);
        if (differences(capture(id), guard) < 1000 || differences(guard, middle) < 1000)
            throw std::runtime_error("First-person strike stayed in guard");
        advance(65);
    }
    streetlight_fixture::Lamp lamp;
    scene.setNight(true);
    scene.setStreetlights(lamp.poles);
    capture("night");
    Renderer::checkErrors("first person punch poses");
}

void check(const std::filesystem::path& screenshot) {
    viewer::Model model; model.materials.emplace_back();
    auto& glass = model.materials[0]; glass.alphaMode = "BLEND"; glass.unlit = true;
    glass.doubleSided = true; glass.baseColor = {1, 0, 0, .5f};
    interior_fixture::quad(model, {-2, -1, -2}, {2, -1, -2}, {2, 3, -2}, {-2, 3, -2}, "glass");
    interior_fixture::bounds(model);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height); renderer.setShadows(false); renderer.setHaze(false); renderer.setGroundFog(false);
    viewer::Camera camera; camera.setPosition({0, .9f, 0}); camera.setOrientation(-90, 0);
    multiplayer::PlayerRenderer players;
    multiplayer::PlayerState player; player.id = 2; player.movement.feet = {0, 0, -4};
    const auto draw = [&] { players.draw(camera, {player}, 1, width, height); };
    // The old ordering provides the opaque player's actual framebuffer color.
    renderer.render(camera);
    { const viewer::SceneDepthScope depth(viewer::sceneClipControl(),renderer.sceneDepthMode()==viewer::SceneDepthMode::Reversed32); draw(); }
    const auto uncovered = pixel();
    renderer.render(camera, 0, draw); const auto behindGlass = pixel();
    if (!(behindGlass.r > uncovered.r + 40 && behindGlass.b < uncovered.b - 30))
        throw std::runtime_error("Remote player overwrote the transparent glass tint");
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot);
    player.movement.feet.z = -1;
    renderer.render(camera, 0, draw); const auto inFront = pixel();
    if (glm::length(inFront - uncovered) > 5) throw std::runtime_error("Glass tinted a player in front of it");
    auto physics=std::make_shared<viewer::PhysicsWorld>(); viewer::PlayerBody body(physics,1.7f);
    body.follow({0,1.7f,-4},{0,0,-1},true); body.punch({0,0,-1});
    for (int n=0;n<4;++n) physics->step(1.f/60,[&](float dt){body.beforeStep(dt);},[&](float){body.afterStep();});
    player.slot=static_cast<std::uint8_t>(viewer::punchSlot); player.melee=body.pose();
    renderer.render(camera);
    { const viewer::SceneDepthScope depth(viewer::sceneClipControl(),renderer.sceneDepthMode()==viewer::SceneDepthMode::Reversed32); draw(); }
    const auto bodyColor=pixel();
    renderer.render(camera,0,draw); const auto bodyBehindGlass=pixel();
    if (!(bodyBehindGlass.r>bodyColor.r+40 && bodyBehindGlass.b<bodyColor.b-30))
        throw std::runtime_error("Remote physical melee body overwrote the glass tint");
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot.string()+"-melee.ppm");
    renderer.render(camera); const auto empty=pixel();
    renderer.render(camera,0,[&]{players.draw(camera,{player},player.id,width,height);});
    if (glm::length(pixel()-empty)>1) throw std::runtime_error("Local player also rendered as a remote melee body");
    GLboolean depthWrite = GL_FALSE; glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    if (!depthWrite) throw std::runtime_error("Opaque player hook leaked depth state");
    worldWeapons(screenshot);
    customAppearance(screenshot);
    leaningPlayers(screenshot);
    dayNightPlayers(renderer, screenshot);
    riggedPlayers(screenshot);
    punchViews(screenshot);
    if (!screenshot.empty()) {
        kickViews(screenshot);
        escapeViews(screenshot);
    }
    viewer::Renderer::checkErrors("multiplayer players and glass");
}
}
int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3); glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "multiplayer glass regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); glEnable(GL_DEPTH_TEST);
    int result = 0;
    try {
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << '\n';
        check(argc > 1 ? argv[1] : std::filesystem::path{});
        std::cout << "Remote players behind/in front of glass passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
