#include "renderer.hpp"
#include "graphics_settings.hpp"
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
    const glm::vec3 target(0, 1.7f, -10), edge(3.6f, 1.7f, -10), side(7, 1.7f, -10);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.setGroundFog(false); // Isolate surface illumination from the low-altitude fog layer.
    renderer.setFlashlight(false);
    renderer.render(camera);
    const auto dark = pixel(camera, target), darkEdge = pixel(camera, edge), outside = pixel(camera, side);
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
            "Daylight surface resolve must retain the headlight beam");

    // At this wall the near-field widening is over. Moving the lamps apart
    // without moving their midpoint must leave even the soft edge unchanged.
    const auto normalEdge = pixel(camera, edge);
    require(normalEdge.r > darkEdge.r + 10, "The far edge sample must be inside the lit part of the wall");
    viewer::VehicleConfig wide;
    wide.headlights[0].x = -1.5f;
    wide.headlights[1].x = 1.5f;
    viewer::VehicleLayer wideCar(physics, {wide});
    wideCar.add({0, .8f, 2.5f});
    renderer.updateVehicles(wideCar, 0);
    renderer.render(camera);
    require(glm::length(pixel(camera, edge) - normalEdge) < 2 && glm::length(pixel(camera, target) - lit) < 3,
            "Lamp spacing must not change the beam beyond the first eight metres");

    // Both cars are behind the observer. Their lamps are about 52 m
    // and 62 m from the wall, which stays only 10 m from the camera.
    cars.add({0, .8f, 44}); cars.add({0, .8f, 54});
    renderer.setNight(true);
    const auto driving = [&](std::size_t car) {
        renderer.updateVehicles(cars, car);
        renderer.render(camera);
        return pixel(camera, target);
    };
    renderer.setVehicleLighting(false);
    const auto unlit = driving(1);
    viewer::RuntimeGraphicsSettings graphics(glfwGetCurrentContext(), renderer, model, {viewer::WindowMode::Windowed});
    auto options = graphics.settings();
    require(!options.vehicleLighting, "Graphics menu must reflect the current vehicle lighting state");
    options.vehicleLighting = true;
    graphics.apply(options);
    require(driving(1).r > unlit.r + 10 && glm::length(driving(2) - unlit) < 2,
            "The 60 m beam cutoff must be measured from the headlamps");

    // Keep the 52 m wall and cars fixed. Only the observer moves. Both
    // cars are behind the camera and their beams overlap on the wall.
    cars.add({3.5f, .8f, 44});
    renderer.updateVehicles(cars, {}, {1});
    renderer.render(camera);
    require(glm::length(pixel(camera, target) - unlit) < 2,
            "A distant driver's beam must stop short of the wall");
    camera.setPosition({0, 1.7f, 24});
    renderer.render(camera);
    const auto single = pixel(camera, target);
    require(single.r > unlit.r + 10 && glm::length(single - driving(1)) < 2,
            "A nearby remote driver must light the same distant wall as the local driver");
    renderer.updateVehicles(cars, {}, {1, 3});
    renderer.render(camera);
    const auto overlap = pixel(camera, target);
    require(overlap.r > single.r + 10 && overlap.b > single.b + 10,
            "Overlapping headlights from two cars must add their brightness");
    options.remoteHeadlightRange = 30;
    graphics.apply(options);
    renderer.render(camera);
    require(glm::length(pixel(camera, target) - unlit) < 2 && renderer.vehicleLightingEnabled(),
            "Changing the remote limit must shorten active beams without disabling vehicle lighting");
    viewer::Renderer::checkErrors("daylight beams");
}

void vehicleLighting(const viewer::Model& model) {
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
    const glm::vec3 front(0,0,-2.55f), rear(1.25f,0,2.25f);
    renderer.updateVehicles(cars);
    renderer.render(camera);
    const auto dark=pixel(camera,front);
    renderer.updateVehicles(cars, {}, {0});
    renderer.render(camera);
    require(pixel(camera,front).b>dark.b+15,"The beam must fill the road between the lamps");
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
    pose.brakeLights=true;
    cars.setPose(0,pose,{}); renderer.render(camera);
    const auto both=pixel(camera,rear);
    require(both.r>white.r+10 && both.b>red.b+10,"Brake and reverse lamps must illuminate the same surface together");
    renderer.setRemoteHeadlightRange(0); renderer.render(camera);
    require(glm::length(pixel(camera,front)-dark)<2 && glm::length(pixel(camera,rear)-both)<2,
            "Hiding other headlights must preserve brake and reverse lighting");
    renderer.setRemoteHeadlightRange(60);
    renderer.setVehicleLighting(false); renderer.render(camera);
    require(glm::length(pixel(camera,front)-dark)<2 && glm::length(pixel(camera,rear)-off)<2,
            "Disabling vehicle lighting must clear the beam, brake and reverse light immediately");
    renderer.setVehicleLighting(true); renderer.render(camera);
    require(glm::length(pixel(camera,rear)-both)<2,"Re-enabling vehicle lighting must restore active lamps");
    pose.brakeLights=false;
    pose.damage.bits = 3u << (2*viewer::VehicleDamage::RearRight);
    cars.setPose(0,pose,{}); renderer.render(camera);
    require(pixel(camera,rear).b+15<white.b,"Broken rear lamp still illuminates the road at full strength");
    viewer::Renderer::checkErrors("vehicle lighting");
}

int lightCount(const char* uniform) {
    GLint program = 0, count = -1;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetUniformiv(program, glGetUniformLocation(program, uniform), &count);
    return count;
}

void vehicleLampFrustum(const viewer::Model& model) {
    viewer::VehicleConfig config;
    config.id = "volkswagen_golf_mk1_1983";
    config.dimensions.z = 3.815f;
    config.headlights = {{{-.6764f, -.0333f, -1.9275f}, {.6764f, -.0333f, -1.9275f}}};
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics, {config});
    cars.add({0, .8f, 0}, glm::radians(30.f));
    auto pose = cars.pose(0);
    pose.brakeLights = pose.reverseLights = true;
    cars.setPose(0, pose, {});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setNight(true); renderer.setShadows(false); renderer.setFlashlight(false);
    renderer.updateVehicles(cars, 0);
    viewer::Camera camera;
    const auto& box = pose.chassis;
    camera.setPosition(box.center + box.rotation * glm::vec3(-.367f, .535f, -.025f));
    const auto checkView = [&](glm::vec3 direction, int front, int rear) {
        renderer.render(camera.aimed(box.rotation * direction));
        require(lightCount("uHeadlightVehicleCount") == front, "Unexpected headlight count after looking around");
        require(lightCount("uRearLampGroupCount") == rear, "Unexpected rear lamp count after looking around");
    };
    checkView({0,0,-1}, 1, 0);
    checkView({0,0,1}, 0, 1);
    checkView({0,-.176f,1}, 0, 1);
    checkView({0,0,-1}, 1, 0);

    // Look down just behind the car. The lenses are above the top edge of
    // the image, but their 2 m spheres overlap the visible ground.
    camera.setPosition(box.center + box.rotation * glm::vec3(1.2f, .9f, 3.2f));
    camera = camera.aimed(box.rotation * glm::vec3(0, -1, -.02f));
    const auto road = box.center + box.rotation * glm::vec3(1.2f, -.8f, 2.7f);
    renderer.setVehicleLighting(false); renderer.render(camera);
    const auto dark = pixel(camera, road);
    renderer.setVehicleLighting(true); renderer.render(camera);
    const auto lit = pixel(camera, road);
    require(lightCount("uHeadlightVehicleCount") == 0 && lit.r > dark.r + 20 && lit.b > dark.b + 15,
            "Off-screen rear lamps must keep lighting visible ground inside their radius");

    // A front point light used to produce an isolated patch by the wheel.
    camera.setPosition(box.center + box.rotation * glm::vec3(1.5f, .9f, -1.5f));
    camera = camera.aimed(box.rotation * glm::vec3(0, -1.2f, 1));
    const auto side = box.center + box.rotation * glm::vec3(1.36f, -.8f, -.9f);
    renderer.setVehicleLighting(false); renderer.render(camera);
    const auto unlit = pixel(camera, side);
    renderer.setVehicleLighting(true); renderer.render(camera);
    require(glm::length(pixel(camera, side) - unlit) < 2, "Headlights left a light pool behind the bumper");

    // Look down at the wide edge with both lenses outside the frame.
    camera.setPosition(box.center + box.rotation * glm::vec3(1.55f, .9f, -3.15f));
    camera = camera.aimed(box.rotation * glm::vec3(0, -1, -.02f));
    const auto edge = box.center + box.rotation * glm::vec3(1.35f, -.8f, -3.f);
    renderer.setVehicleLighting(false); renderer.render(camera);
    const auto darkEdge = pixel(camera, edge);
    renderer.setVehicleLighting(true); renderer.render(camera);
    require(pixel(camera, edge).b > darkEdge.b + 15, "Off-screen headlights lost the widened near edge");

    // The chase camera can skip the pavement behind the beam's starting plane.
    camera.setPosition(box.center + box.rotation * glm::vec3(1.6f, 2.4f, 5.2f));
    camera = camera.aimed(box.rotation * glm::vec3(0, -.55f, -1));
    const auto front = box.center + box.rotation * glm::vec3(1.4f, -.8f, -2.55f);
    renderer.updateVehicles(cars, 0, {}, true);
    renderer.setVehicleLighting(false); renderer.render(camera);
    const auto darkFront = pixel(camera, front);
    pose.brakeLights = pose.reverseLights = false;
    cars.setPose(0, pose, {});
    renderer.setVehicleLighting(true); renderer.render(camera);
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    std::array<float,3> ranges{};
    glGetUniformfv(program, glGetUniformLocation(program, "uBeamRanges"), ranges.data());
    require(ranges[1] > 6.5f && ranges[1] < 7.f && pixel(camera, front).b > darkFront.b + 15,
            "The chase view must skip near pixels while preserving the road just ahead");
    const auto brakesOff = pixel(camera, road);
    pose.brakeLights = true;
    cars.setPose(0, pose, {});
    renderer.render(camera);
    require(pixel(camera, road).r > brakesOff.r + 20,
            "A closer brake light must expand the shared lighting range");
    viewer::Renderer::checkErrors("vehicle lamp frustum");
}

void lampRanges(const viewer::Model& model) {
    viewer::VehicleConfig config;
    config.id = "volkswagen_golf_mk1_1983";
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics, {config});
    cars.add({0, .8f, 0});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setNight(true); renderer.setFlashlight(false); renderer.setShadows(false);
    renderer.setHaze(false); renderer.setGroundFog(false);
    viewer::Camera camera;
    camera.setPosition({0, 12, 0}); camera.setOrientation(-90, -89);
    const auto signals = [&](std::size_t car, bool brake, bool reverse) {
        auto pose = cars.pose(car);
        pose.brakeLights = brake;
        pose.reverseLights = reverse;
        cars.setPose(car, pose, {});
        renderer.render(camera);
    };
    const glm::vec3 nearFront(0, 0, -3.03f), farFront(0, 0, -3.88f);
    const glm::vec3 nearRear(2.05f, 0, 1.86f), farRear(2.55f, 0, 1.86f);
    const glm::vec3 aheadOfRear(1.25f, 0, .76f), behindRear(1.25f, 0, 2.96f);
    renderer.updateVehicles(cars);
    renderer.render(camera);
    const auto dark = pixel(camera, farFront);
    const auto beside = pixel(camera, aheadOfRear);
    require(lightCount("uHeadlightVehicleCount") == 0 && glm::length(pixel(camera, nearFront) - dark) < 2,
            "The first empty car must leave its headlights and the road ahead dark");
    renderer.updateVehicles(cars, {}, {0});
    renderer.render(camera);
    require(pixel(camera, nearFront).b > dark.b + 15 && pixel(camera, farFront).b > dark.b + 15,
            "A remote driver in the first car must illuminate the road beyond the bumper");
    renderer.updateVehicles(cars, 0);
    signals(0, true, false);
    // Follow the centre line through the old gap between spill and cones.
    for (float z = -2.1f; z > -5.5f; z -= .1f)
        require(pixel(camera, {0, 0, z}).b > dark.b + 20, "Gap in the beam ahead of the bumper");
    require(pixel(camera, behindRear).r > dark.r + 20 && glm::length(pixel(camera, aheadOfRear) - beside) < 2,
            "Brake light must favour the road behind the car over the same distance ahead");
    require(pixel(camera, nearRear).r > dark.r + 10 && glm::length(pixel(camera, farRear) - dark) < 2,
            "Brake light spill must stop at 2 m");
    signals(0, false, true);
    require(pixel(camera, behindRear).b > dark.b + 15 && glm::length(pixel(camera, aheadOfRear) - beside) < 2,
            "Reverse light must point rearward");
    require(pixel(camera, nearRear).b > dark.b + 5 && glm::length(pixel(camera, farRear) - dark) < 2,
            "Reverse light spill must stop at 2 m");

    // At the two edges of the near beam, each surviving lamp can reach
    // its own side only. Swapping the broken corner should mirror the light.
    const auto intact = cars.pose(0);
    for (const int side : {-1, 1}) {
        auto damaged = intact;
        const auto corner = side < 0 ? viewer::VehicleDamage::FrontRight : viewer::VehicleDamage::FrontLeft;
        damaged.damage.bits = 3u << (2 * corner);
        cars.setPose(0, damaged, {});
        renderer.render(camera);
        const glm::vec3 working(1.35f * side, 0, -2.95f), broken(-1.35f * side, 0, -2.95f);
        require(pixel(camera, working).b > dark.b + 20 && glm::length(pixel(camera, broken) - dark) < 2,
                "The beam must move to the surviving lamp when a front corner breaks");
    }
    cars.setPose(0, intact, {});
    renderer.updateVehicles(cars);
    signals(0, false, false);
    require(glm::length(pixel(camera, nearFront) - dark) < 2 && glm::length(pixel(camera, farFront) - dark) < 2,
            "Leaving the first car must switch off its entire beam");

    // Both rear groups can reach the same patch. The second car has no
    // working headlights and must keep its own rear lights at a distance.
    cars.add({3.8f, .8f, 0});
    auto pose = cars.pose(1);
    pose.damage.bits = 15; // Both front corners crushed.
    cars.setPose(1, pose, {});
    camera.setPosition({1.9f, 72, 2.4f});
    const glm::vec3 overlap(1.9f, 0, 2.4f);
    renderer.updateVehicles(cars, 0, {1});
    signals(0, true, false);
    const auto red = pixel(camera, overlap);
    const auto draws = renderer.vehicleStats().drawCalls;
    signals(1, false, true);
    const auto both = pixel(camera, overlap);
    require(both.b > red.b + 15 && renderer.vehicleStats().drawCalls == draws,
            "Overlapping vehicle lights must add without drawing the cars again");
    signals(0, false, false);
    const auto white = pixel(camera, overlap);
    require(both.r > white.r + 10 && white.b > dark.b + 15,
            "Removing the first brake pair must preserve the distant car's reverse lights");
    signals(1, false, false);
    require(glm::length(pixel(camera, overlap) - dark) < 2, "Last rear light group remained active");
    viewer::Renderer::checkErrors("vehicle light ranges and overlap");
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
    const glm::vec3 nearby(15.64f, 0, -3.1f);
    renderer.updateVehicles(cars); renderer.render(camera);
    const auto dark = pixel(camera, remoteRoad);
    const auto local = pixel(camera, localRoad);
    const auto nearDark = pixel(camera, nearby);
    renderer.updateVehicles(cars, {}, {1}); renderer.render(camera);
    const auto spill = pixel(camera, nearby);
    const auto remote = pixel(camera, remoteRoad);
    require(lightCount("uHeadlightVehicleCount") == 1, "Only the remote driver's car should have headlights");
    renderer.writeScreenshot("vehicle-parked-and-remote.ppm");
    require(glm::length(spill) > glm::length(nearDark) + 30 && glm::length(remote) > glm::length(dark) + 30 &&
            glm::length(pixel(camera, localRoad) - local) < 2,
            "On foot, only the remote driver's car must light the road ahead");
    // Look down from the right so even the wide end of the left car's
    // cone clears the side plane while the right car's spill stays in view.
    viewer::Camera close;
    close.setPosition({19, 7, -3.1f}); close.setOrientation(-90, -89);
    renderer.updateVehicles(cars, {}, {0, 1});
    renderer.render(close);
    require(lightCount("uHeadlightVehicleCount") == 1, "The off-screen remote pair was not removed");
    require(glm::length(pixel(close, nearby)) > glm::length(nearDark) + 30,
            "Culling the first car lost illumination from the visible remote pair");
    close.setOrientation(90, 0); renderer.render(close);
    require(lightCount("uHeadlightVehicleCount") == 0, "Off-screen remote pairs remained active");
    renderer.updateVehicles(cars, 0, {1}); renderer.render(camera);
    const auto localLit = pixel(camera, localRoad);
    require(glm::length(localLit) > glm::length(local) + 30 && glm::length(pixel(camera, remoteRoad) - remote) < 2,
            "Driving must keep the other driver's beam active");
    renderer.updateVehicles(cars, 1, {0}); renderer.render(camera);
    require(glm::length(pixel(camera, remoteRoad) - remote) < 2 && glm::length(pixel(camera, localRoad) - localLit) < 2,
            "Changing cars must preserve the illuminated road close to both drivers");
    renderer.writeScreenshot("vehicle-remote-headlights.ppm");
    // Both lamps are more than 60 m from this observer. The road is still in
    // range of the occupied car and well outside the observer's flashlight.
    viewer::Camera distant;
    distant.setPosition({15, 40, 78});
    distant = distant.aimed(remoteRoad - distant.position());
    renderer.setFlashlight(true);
    renderer.updateVehicles(cars);
    renderer.render(distant);
    const auto distantDark = pixel(distant, remoteRoad);
    renderer.updateVehicles(cars, 1);
    renderer.render(distant);
    require(glm::length(pixel(distant, remoteRoad)) > glm::length(distantDark) + 30,
            "A distant camera must still see the road lit by the occupied car");
    renderer.setFlashlight(false);
    renderer.updateVehicles(cars, 1, {1, 999}); renderer.render(camera);
    require(glm::length(pixel(camera, remoteRoad) - remote) < 2,
            "Sharing a car must not double its headlights; unavailable cars must be ignored");
    renderer.updateVehicles(cars, {}, {1}); renderer.render(camera);
    require(glm::length(pixel(camera, remoteRoad) - remote) < 2 && glm::length(pixel(camera, nearby) - spill) < 2,
            "Leaving the car with a remote driver must preserve its beam");

    // Move the eye on a 3-4-5 slope to distinguish camera distance from
    // horizontal distance. The default car faces -Z with level headlights.
    const auto& lamps = cars.config(1).headlights;
    const auto origin = cars.pose(1).chassis.center + .5f * (lamps[0] + lamps[1]);
    const auto rangeAt = [&](float distance) {
        viewer::Camera eye;
        eye.setPosition(origin + distance * glm::vec3(0, .6f, .8f));
        renderer.render(eye.aimed(remoteRoad - eye.position()));
        require(lightCount("uHeadlightVehicleCount") == 1, "The beam must stay visible as the camera moves");
        GLint program = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        std::array<float, 4> beam{};
        glGetUniformfv(program, glGetUniformLocation(program, "uHeadlightBeams[0]"), beam.data());
        return beam[3];
    };
    require(rangeAt(10) == 60 && std::abs(rangeAt(20) - 60) < .01f &&
            std::abs(rangeAt(25) - 55.3125f) < .01f && std::abs(rangeAt(30) - 45) < .01f &&
            std::abs(rangeAt(35) - 34.6875f) < .01f && std::abs(rangeAt(40) - 30) < .01f && rangeAt(80) == 30,
            "Remote beams must shorten smoothly from 60 m to 30 m between 20 m and 40 m from the lamps");
    renderer.setRemoteHeadlightRange(30);
    require(rangeAt(10) == 30 && std::abs(rangeAt(20) - 30) < .01f &&
            std::abs(rangeAt(25) - 27.65625f) < .01f && std::abs(rangeAt(30) - 22.5f) < .01f &&
            std::abs(rangeAt(35) - 17.34375f) < .01f && std::abs(rangeAt(40) - 15) < .01f && rangeAt(80) == 15,
            "The 30 m preset must shorten smoothly to 15 m between 20 m and 40 m from the lamps");
    for (const int meters : {2, 10}) {
        renderer.setRemoteHeadlightRange(meters);
        require(rangeAt(10) == meters && rangeAt(30) == meters && rangeAt(80) == meters,
                "The 2 m and 10 m presets must stay fixed at every camera distance");
    }
    renderer.setRemoteHeadlightRange(2);
    renderer.render(camera);
    require(glm::length(pixel(camera, nearby)) > glm::length(nearDark) + 30 &&
            glm::length(pixel(camera, remoteRoad) - dark) < 2,
            "The 2 m preset must keep the original spill at the bumper");

    // As in multiplayer, a passenger's car also appears in the remote driver list.
    viewer::VehiclePlayer rider;
    viewer::Camera cabin;
    renderer.setRemoteHeadlightRange(0);
    for (const int seat : {0, 1}) {
        rider.followCar(1, cars, cabin, seat, {}, seat == 0);
        renderer.updateVehicles(cars, rider.car(), {0, 1});
        require(rangeAt(80) == 60, "Drivers and passengers must keep their own car's full beam");
        renderer.render(camera);
        require(glm::length(pixel(camera, localRoad) - local) < 2 && glm::length(pixel(camera, remoteRoad) - remote) < 2,
                "Only the car carrying the local player should light the road");
    }
    rider.followCar({}, cars, cabin);
    renderer.updateVehicles(cars, rider.car(), {0, 1});
    renderer.render(camera);
    require(lightCount("uHeadlightVehicleCount") == 0 && glm::length(pixel(camera, remoteRoad) - dark) < 2,
            "Leaving the passenger seat must immediately apply the remote headlight limit");
    renderer.setRemoteHeadlightRange(60);
    renderer.render(camera);
    require(lightCount("uHeadlightVehicleCount") == 2, "Restoring remote lights must take effect without changing seats");
    renderer.updateVehicles(cars); renderer.render(camera);
    require(glm::length(pixel(camera, nearby) - nearDark) < 2, "Removing a remote driver must clear its spill");
    const auto beforeTurn = pixel(camera, turnedRoad);
    auto pose = cars.pose(1);
    const auto previousCenter = pose.chassis.center;
    pose.chassis.center = {15, .8f, -12};
    pose.chassis.rotation = glm::angleAxis(glm::radians(90.f), glm::vec3(0, 1, 0));
    const auto turn = glm::translate(glm::mat4(1), pose.chassis.center) *
        glm::mat4_cast(pose.chassis.rotation) * glm::translate(glm::mat4(1), -previousCenter);
    for (auto& wheel : pose.wheels) wheel = turn * wheel;
    cars.setPose(1, pose, {});
    renderer.updateVehicles(cars, 1); renderer.render(camera);
    require(glm::length(pixel(camera, turnedRoad)) > glm::length(beforeTurn) + 30,
            "Beams must translate and rotate with the displayed car");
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

void carOcclusion() {
    using AO = viewer::AmbientOcclusionQuality;
    viewer::Model model;
    model.materials.push_back({});
    interior_fixture::quad(model, {-20,0,-12}, {-20,0,20}, {20,0,20}, {20,0,-12}, "terrain");
    interior_fixture::quad(model, {-20,0,-12}, {20,0,-12}, {20,8,-12}, {-20,8,-12}, "wall");
    interior_fixture::bounds(model);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({-1.6f, .8f, 0});
    cars.add({1.6f, .8f, 0});
    viewer::Camera camera;
    camera.setPosition({0, 4, 10});
    camera.setOrientation(-90, -15);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadowCasters(viewer::ShadowCasters::None);
    renderer.setFlashlight(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.updateVehicles(cars);
    const auto draw = [&](AO quality) {
        renderer.setAmbientOcclusion(quality);
        renderer.render(camera);
        std::vector<unsigned char> pixels(width*height*4);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        require(!glIsEnabled(GL_SCISSOR_TEST), "Car AO leaked its scissor into later draws");
        return pixels;
    };
    const auto plain = draw(AO::BakedOnly), full = draw(AO::Full), local = draw(AO::BakedCars);
    int contacts = 0, skipped = 0;
    for (int i = 0; i < width*height; ++i) {
        const int change = int(plain[4*i]) - local[4*i];
        require(change >= 0 && local[4*i] + 1 >= full[4*i], "Overlapping car regions must not multiply occlusion");
        if (change > 4) ++contacts;
        if (local[4*i] == plain[4*i] && plain[4*i] > full[4*i] + 4) ++skipped;
    }
    require(contacts > 100 && skipped > 100, "Local AO must shade vehicles and skip the distant wall junction");
    camera.setPosition({0, 4, -4});
    const auto away = draw(AO::BakedCars);
    require(away == draw(AO::BakedOnly), "Moving past both vehicles must clear their old AO regions");
    camera.setPosition({0, 4, 55});
    camera.setOrientation(-90, -4);
    // Let the camera-dependent caches settle before comparing draw counts.
    renderer.render(camera);
    const auto primitives = [&](AO quality) {
        renderer.setAmbientOcclusion(quality);
        GLuint query, count;
        glGenQueries(1, &query);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(camera);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &count);
        glDeleteQueries(1, &query);
        require(renderer.vehicleStats().drawCalls > 0, "Distant vehicles must still be visible");
        return count;
    };
    const auto distant = primitives(AO::BakedOnly);
    require(primitives(AO::BakedCars) == distant, "Distant traffic must skip both live AO passes");
    viewer::Renderer::checkErrors("vehicle occlusion");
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
    carOcclusion();
    vehicleLighting(model);
    vehicleLampFrustum(model);
    lampRanges(model);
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
