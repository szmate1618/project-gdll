#include "renderer.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include "vehicle_player.hpp"
#include "interior_fixture.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int width = 960, height = 640;
void require(bool b, const char* message) { if (!b) throw std::runtime_error(message); }
glm::vec3 pixel(const viewer::Camera& camera, glm::vec3 p) {
    const auto clip = camera.projection(float(width) / height) * camera.view() * glm::vec4(p, 1);
    const auto ndc = glm::vec3(clip) / clip.w;
    require(clip.w > 0 && std::abs(ndc.x) < .95f && std::abs(ndc.y) < .95f, "Vehicle sample must be in frame");
    std::array<unsigned char, 3> rgb{};
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(int((ndc.x + 1) * width / 2), int((ndc.y + 1) * height / 2), 1, 1, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    return {rgb[0], rgb[1], rgb[2]};
}
void daylightBeams() {
    // An ordinary wall under an overhang. No indoor classification or special lighting.
    viewer::Model model;
    model.materials.emplace_back().baseColor = {.32f, .29f, .24f, 1};
    interior_fixture::quad(model, {-10,0,-10}, {10,0,-10}, {10,6,-10}, {-10,6,-10}, "wall");
    interior_fixture::quad(model, {-10,6,-11}, {-10,6,2}, {10,6,2}, {10,6,-11}, "roof");
    interior_fixture::quad(model, {-10,0,-10}, {-10,0,2}, {10,0,2}, {10,0,-10}, "floor");
    interior_fixture::bounds(model);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({0, .8f, 2.5f}); // Behind the camera, so only its light can enter the view.
    viewer::Camera camera;
    camera.setPosition({0, 1.7f, 0});
    camera.setOrientation(-90, 0);
    const glm::vec3 target(0, 1.7f, -10), side(7, 1.7f, -10);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.setGroundFog(false); // Isolate surface illumination from the low-altitude fog layer.
    renderer.setFlashlight(false);
    renderer.render(camera);
    const auto dark = pixel(camera, target), outside = pixel(camera, side);
    renderer.writeScreenshot("vehicle-noon-shade.ppm");
    renderer.setFlashlight(true);
    renderer.render(camera);
    require(pixel(camera, target).r > dark.r + 25 && glm::length(pixel(camera, side) - outside) < 2,
            "The noon flashlight must brighten the shaded wall only inside its cone");
    renderer.writeScreenshot("vehicle-noon-flashlight.ppm");
    renderer.setFlashlight(false);
    renderer.updateVehicles(cars, 0);
    renderer.render(camera);
    const auto lit = pixel(camera, target);
    require(lit.r > dark.r + 25 && glm::length(pixel(camera, side) - outside) < 2,
            "Headlights must illuminate the shaded wall at noon with the flashlight off");
    renderer.writeScreenshot("vehicle-noon-headlights.ppm");
    renderer.setSurfaceBuffer(true);
    renderer.render(camera);
    require(renderer.sceneStats().surfaces.active && glm::length(pixel(camera, target) - lit) < 3,
            "Daylight surface resolve must retain the headlight beams");
    viewer::Renderer::checkErrors("daylight beams");
}

void lampSpill(const viewer::Model& model) {
    viewer::VehicleConfig config;
    config.id="volkswagen_golf_mk1_1983";
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics,{config});
    cars.add({0,.8f,0});
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setNight(true); renderer.setFlashlight(false); renderer.setShadows(false);
    viewer::Camera camera;
    camera.setPosition({4,6,0}); camera.setOrientation(180,-56);
    const glm::vec3 front(1.25f,0,-2.15f), rear(1.25f,0,2.25f);
    renderer.updateVehicles(cars,cars.count());
    renderer.render(camera);
    const auto dark=pixel(camera,front);
    renderer.updateVehicles(cars);
    renderer.render(camera);
    require(pixel(camera,front).b>dark.b+15,"Headlight must spill directly below the lens outside the cone");
    const auto off=pixel(camera,rear);
    auto pose=cars.pose(0);
    pose.brakeLights=true;
    cars.setPose(0,pose,{}); renderer.render(camera);
    const auto red=pixel(camera,rear);
    require(red.r>off.r+20 && red.r>red.g+20,"Brake lights must tint the road red");
    pose.brakeLights=false; pose.reverseLights=true;
    cars.setPose(0,pose,{}); renderer.render(camera);
    const auto white=pixel(camera,rear);
    require(white.b>off.b+15,"Reverse lights must spill white light");
    pose.damage.bits = 3u << (2*viewer::VehicleDamage::RearRight);
    cars.setPose(0,pose,{}); renderer.render(camera);
    require(pixel(camera,rear).b+15<white.b,"Broken rear lamp still illuminates the road at full strength");
    viewer::Renderer::checkErrors("vehicle point lighting");
}
void remoteHeadlights(const viewer::Model& model) {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({-15, .8f, 0}); cars.add({15, .8f, 0});
    viewer::Camera camera;
    camera.setPosition({0, 24, 18}); camera.setOrientation(-90, -38);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height); renderer.setNight(true); renderer.setShadows(false);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.setFlashlight(false);
    const glm::vec3 localRoad(-15, 0, -12), remoteRoad(15, 0, -12), turnedRoad(3, 0, -12);
    renderer.updateVehicles(cars); renderer.render(camera);
    const auto dark = pixel(camera, remoteRoad);
    const auto local = pixel(camera, localRoad);
    renderer.updateVehicles(cars, {}, {1}); renderer.render(camera);
    const auto remote = pixel(camera, remoteRoad);
    require(glm::length(remote) > glm::length(dark) + 30,
            "On-foot observers must see headlights from another car besides the first parked car");
    require(glm::length(pixel(camera, localRoad) - local) < 2,
            "Remote headlights must retain the existing car's separate beam");
    renderer.writeScreenshot("vehicle-remote-headlights.ppm");
    // Both lamps are more than 60 m from this observer. The road is still in
    // range of the remote car and well outside the observer's flashlight.
    viewer::Camera distant;
    distant.setPosition({15, 40, 78});
    distant = distant.aimed(remoteRoad - distant.position());
    renderer.setFlashlight(true);
    renderer.updateVehicles(cars);
    renderer.render(distant);
    const auto distantDark = pixel(distant, remoteRoad);
    renderer.updateVehicles(cars, {}, {1});
    renderer.render(distant);
    require(glm::length(pixel(distant, remoteRoad)) > glm::length(distantDark) + 30,
            "A distant observer must still see the road lit by the remote car");
    renderer.setFlashlight(false);
    renderer.updateVehicles(cars, 0, {1}); renderer.render(camera);
    require(glm::length(pixel(camera, remoteRoad) - remote) < 2,
            "Drivers must also see the other car's headlights");
    renderer.updateVehicles(cars, 1, {1, 999}); renderer.render(camera);
    require(glm::length(pixel(camera, remoteRoad) - remote) < 2,
            "Sharing a car must not double its headlights; unavailable cars must be ignored");
    renderer.updateVehicles(cars); renderer.render(camera);
    require(glm::length(pixel(camera, remoteRoad) - dark) < 2,
            "Removing a remote driver must clear its previous beam");
    const auto beforeTurn = pixel(camera, turnedRoad);
    auto pose = cars.pose(1);
    const auto previousCenter = pose.chassis.center;
    pose.chassis.center = {15, .8f, -12};
    pose.chassis.rotation = glm::angleAxis(glm::radians(90.f), glm::vec3(0, 1, 0));
    const auto turn = glm::translate(glm::mat4(1), pose.chassis.center) *
        glm::mat4_cast(pose.chassis.rotation) * glm::translate(glm::mat4(1), -previousCenter);
    for (auto& wheel : pose.wheels) wheel = turn * wheel;
    cars.setPose(1, pose, {});
    renderer.updateVehicles(cars, {}, {1}); renderer.render(camera);
    require(glm::length(pixel(camera, turnedRoad)) > glm::length(beforeTurn) + 30,
            "Remote beams must translate and rotate with the displayed car rather than the observer");
    const auto both = glm::length(pixel(camera, turnedRoad));
    cars.damageAt(1, {-.7f,0,-1.7f}, 17);
    renderer.render(camera);
    const auto one = glm::length(pixel(camera, turnedRoad));
    cars.damageAt(1, {.7f,0,-1.7f}, 17);
    renderer.render(camera);
    const auto none = glm::length(pixel(camera, turnedRoad));
    require(one < both-4 && one > none+4 && std::abs(none-glm::length(beforeTurn))<3,
            "An individual crushed front corner must disable just its own headlight");
    cars.setPose(1,pose,{});
    renderer.render(camera);
    renderer.writeScreenshot("vehicle-remote-headlights-turned.ppm");
    viewer::Renderer::checkErrors("remote vehicle headlights");
}
void waterParticles() {
    viewer::Model model; model.materials.push_back({});
    interior_fixture::quad(model, {-30,0,-30},{-30,0,30},{30,0,30},{30,0,-30}, "terrain");
    interior_fixture::quad(model, {-20,2,-20},{-20,2,20},{20,2,20},{20,2,-20}, "water_surface_test");
    // Match the mapped lake tint so the capture shows contrast against the water.
    model.materials[0].baseColor = {.28f,.22f,.13f,1};
    model.materials.emplace_back().baseColor = {20/255.f,53/255.f,46/255.f,1};
    model.primitives.back().material = 1;
    interior_fixture::bounds(model);
    viewer::CollisionWorld world(model);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setHaze(false);
    viewer::Camera camera;
    camera.setPosition({0,3.3f,2});
    camera.setOrientation(-90,-32);
    const auto frame = [&] {
        renderer.render(camera);
        std::vector<unsigned char> image(width*height*3);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,image.data());
        return image;
    };
    const auto differences = [](const auto& a, const auto& b) {
        int changed = 0;
        for (std::size_t i=0; i<a.size(); i+=3)
            if (std::abs(a[i+1]-b[i+1])>10 || std::abs(a[i]-b[i])>10) ++changed;
        return changed;
    };
    const auto still = frame();
    renderer.splash({0,2,0},0,1.5f);
    renderer.setWaterEffects(world.water(),.16);
    const auto spray = frame();
    renderer.writeScreenshot("water-splash.ppm");
    renderer.setWaterEffects(world.water(),1);
    require(differences(still,spray)>100 && differences(still,frame())<20,
            "Surface spray and ripple did not appear and clear");
    camera.setPosition({0,1,2});
    camera.setOrientation(-90,0);
    const auto clear = frame();
    renderer.setLocalBloodMist({{1,{0,1,0},1.4f,viewer::BloodMistSize::large}});
    const auto cloud = frame();
    renderer.writeScreenshot("water-cloud.ppm");
    require(differences(clear,cloud)>1000,"Underwater cloud did not persist past the dry mist lifetime");
    viewer::Renderer::checkErrors("water splash and suspended blood");
}

void floodedCabin() {
    viewer::Model model; model.materials.push_back({});
    interior_fixture::quad(model, {-30,0,-30},{-30,0,30},{30,0,30},{30,0,-30}, "terrain");
    interior_fixture::quad(model, {-20,2,-20},{-20,2,20},{20,2,20},{20,2,-20}, "water_surface_test");
    interior_fixture::bounds(model);
    viewer::CollisionWorld world(model);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({0,.68f,0});
    // Sample beyond the partially submerged camera's clear foreground.
    // A close car in the headlight beams can match the dry ground fog color.
    const glm::vec3 target{-1,.68f,-12};
    cars.add(target,1.2f);
    world.setVehicles(&cars);
    viewer::Camera camera;
    viewer::VehiclePlayer driver;
    driver.followCar(0,cars,camera);
    camera.setOrientation(-90,-10);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setHaze(false);
    const auto render = [&] {
        renderer.updateVehicles(cars,driver.car());
        renderer.setCabinWaterDepth(driver.cameraWaterDepth(cars));
        renderer.render(camera);
        return renderer.cameraAtmosphere().density;
    };
    require(render() == 0, "Dry air pocket used exterior water fog");
    const auto dry = pixel(camera,target);
    renderer.writeScreenshot("vehicle-cabin-air.ppm");
    auto pose = cars.pose(0);
    pose.water = {1,true};
    cars.setPose(0,pose,{});
    require(render() > 0 && glm::length(pixel(camera,target)-dry) > 20,
            "Flooded cabin did not tint the first-person view");
    renderer.writeScreenshot("vehicle-cabin-flooded.ppm");
    require(driver.toggleThirdPerson(cars,camera,world) && camera.position().y > 2 && render() == 0,
            "Chase camera inherited submerged seat fog");
    viewer::Renderer::checkErrors("vehicle cabin water");
}

void run() {
    viewer::Model model; model.materials.push_back({});
    interior_fixture::quad(model, {-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}, {50, 0, -50}, "terrain");
    interior_fixture::bounds(model);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics); cars.add({0, .8f, 0});
    viewer::Camera camera; camera.setPosition({5, 3.5f, 6}); camera.setOrientation(-130, -20);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setShadows(false); renderer.render(camera);
    const auto before = pixel(camera, {.7f, .8f, 1.7f});
    renderer.updateVehicles(cars); renderer.render(camera);
    const auto body = pixel(camera, {.7f, .8f, 1.7f});
    const auto wheel = pixel(camera, {.96f, .48f, 1.15f});
    require(glm::length(body - before) > 30 && body.b > body.r + 15, "Chassis must appear as a blue box");
    require(glm::length(wheel) < glm::length(body) * .6f, "Visible tires must be dark solids beside the chassis");
    renderer.setShadows(true); renderer.render(camera);
    renderer.writeScreenshot("vehicle-day.ppm");
    viewer::CollisionWorld world(model);
    world.setVehicles(&cars);
    viewer::CameraRig rig(world, model.boundsMin, model.boundsMax, float(width) / height);
    require(rig.enterWalking(glm::vec3(-1.8f, 1.7f, -.25f)), "Chase view fixture must start beside car");
    viewer::VehiclePlayer driver;
    driver.followCar(0,cars,rig.camera());
    require(driver.toggleDriving(cars) && driver.toggleThirdPerson(cars, rig.camera(), world),
            "Chase view fixture must occupy the car in third person");
    renderer.updateVehicles(cars, driver.car()); renderer.render(rig.camera());
    const auto chaseBody = pixel(rig.camera(), {0, .8f, 1.8f});
    require(chaseBody.b > chaseBody.r + 15, "Third person must frame the visible car body");
    renderer.writeScreenshot("vehicle-third-person.ppm");
    viewer::Renderer empty(model, VIEWER_SHADER_DIR);
    empty.resize(width, height); empty.setNight(true); empty.setShadows(false); empty.setHaze(false); empty.setGroundFog(false);
    // Keep the camera off to one side so its held flashlight cannot explain the
    // light on the road ahead of the car. Occupied mode turns that light off.
    camera.setPosition({8, 5, -5}); camera.setOrientation(-170, -25);
    empty.render(camera); const auto dark = pixel(camera, {0, 0, -12});
    renderer.setNight(true); renderer.updateVehicles(cars, 0); renderer.render(camera);
    const auto beam = pixel(camera, {0, 0, -12});
    std::cout << "night dark=" << glm::length(dark) << " beam=" << glm::length(beam) << '\n';
    renderer.writeScreenshot("vehicle-night.ppm");
    require(glm::length(beam) > glm::length(dark) + 30, "Downward headlights must illuminate the road ahead independently of camera aim");
    // Move only the configured emitters. The road beams must move with them,
    // independently of the unchanged chassis geometry and the camera flashlight.
    viewer::VehicleConfig shifted;
    for (auto& light : shifted.headlights) light.x += 6;
    viewer::VehicleLayer shiftedCars(physics, {shifted}); shiftedCars.add({0,.8f,0});
    camera.setPosition({-8,6,4}); camera.setOrientation(-55,-18);
    renderer.updateVehicles(cars,0); renderer.render(camera);
    const auto originalRoad = pixel(camera,{0,0,-12});
    const auto originalSide = pixel(camera,{6,0,-12});
    renderer.updateVehicles(shiftedCars,0); renderer.render(camera);
    const auto shiftedRoad = pixel(camera,{0,0,-12});
    const auto shiftedSide = pixel(camera,{6,0,-12});
    require(glm::length(originalRoad) > glm::length(shiftedRoad) + 20 &&
            glm::length(shiftedSide) > glm::length(originalSide) + 20,
            "Headlight beams ignored their configured local positions");
    renderer.writeScreenshot("vehicle-configured-lights.ppm");
    renderer.setFlashlightShadows(true); renderer.render(camera);
    std::vector<unsigned char> driving(width * height * 4), flashlightOff(driving.size());
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, driving.data());
    GLint program = 0, flashlightShadows = GL_TRUE;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetUniformiv(program, glGetUniformLocation(program, "uFlashlightShadows"), &flashlightShadows);
    require(flashlightShadows == GL_FALSE, "Driving must not retain an unused flashlight shadow pass");
    renderer.setFlashlight(false); renderer.render(camera);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, flashlightOff.data());
    require(driving == flashlightOff, "Driving must suppress held-flashlight illumination regardless of its toggle");
    renderer.setFlashlight(true);
    renderer.updateVehicles(shiftedCars); renderer.render(camera);
    glGetUniformiv(program, glGetUniformLocation(program, "uFlashlightShadows"), &flashlightShadows);
    require(flashlightShadows == GL_TRUE, "Leaving the driver seat must restore enabled flashlight shadows");
    GLboolean depth = GL_FALSE; glGetBooleanv(GL_DEPTH_WRITEMASK, &depth);
    require(depth == GL_TRUE, "Vehicle rendering must restore opaque depth writes");
    viewer::Renderer::checkErrors("vehicle box, tires, lights and shadow passes");
    daylightBeams();
    lampSpill(model);
    remoteHeadlights(model);
    floodedCabin();
    waterParticles();
}
}
int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Vehicle rendering", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result = 0; try { run(); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
