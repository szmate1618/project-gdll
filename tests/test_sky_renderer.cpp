#include "renderer.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int width = 640, height = 360;
using Image = std::vector<unsigned char>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Image pixels() {
    Image result(width * height * 3);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, result.data());
    return result;
}

glm::vec3 sample(const Image& image, int x = width/2, int y = height/2) {
    const auto i = static_cast<std::size_t>((y * width + x) * 3);
    return {image[i], image[i+1], image[i+2]};
}

void checkBolt(viewer::Renderer& renderer, viewer::Camera camera) {
    camera.setOrientation(-90, 12);
    auto flash = viewer::dayNightLighting(0);
    viewer::applyRainLightning(flash, 8);
    auto diffuse = flash;
    diffuse.lightning = {};
    GLuint query;
    glGenQueries(1, &query);
    const auto draw = [&](const viewer::DayNightLighting& lighting) {
        renderer.setDayNightLighting(lighting);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(camera, 8);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint count;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &count);
        return count;
    };
    // Hold sky lighting and moving streaks constant to isolate the bolt.
    const auto baseline = draw(diffuse);
    const auto sky = pixels();
    require(draw(flash) > baseline, "An active bolt must submit geometry");
    const auto bolt = pixels();
    int white = 0, blue = 0, forks = 0;
    for (int y = 0; y < height; ++y) {
        int left = width, right = 0;
        for (int x = 0; x < width; ++x) {
            const auto color = sample(bolt, x, y);
            const auto difference = color - sample(sky, x, y);
            if (difference.b < 12) continue;
            if (color.r > 210 && color.b > 230) ++white;
            if (difference.b > difference.r + 10) ++blue;
            left = std::min(left, x);
            right = x;
        }
        if (right - left > 12) ++forks;
    }
    require(white > 40 && blue > 80 && forks > 20,
            "The stroke must have a white core, blue glow and separate branches");
    require(draw(diffuse) == baseline && pixels() == sky, "No residual bolt draw between strokes");
    camera.setOrientation(90, 12);
    draw(flash);
    const auto behind = pixels();
    draw(diffuse);
    require(pixels() == behind, "A strike must stay in the world when the camera turns away");
    camera.setOrientation(-90, 12);
    draw(flash);
    require(pixels() == bolt, "The same strike must keep its original path");
    glDeleteQueries(1, &query);
}

void checkClouds(viewer::Renderer& renderer, viewer::Camera camera, const Image& day) {
    GLuint query;
    glGenQueries(1, &query);
    const auto draw = [&](double seconds) {
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(camera, seconds);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint count;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &count);
        return count;
    };
    const auto baseline = draw(0);
    renderer.setSky(true, true);
    glScissor(7, 9, width - 14, height - 18);
    require(draw(0) == baseline + 1, "Both cloud layers must share a single triangle");
    GLint box[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    require(!glIsEnabled(GL_SCISSOR_TEST) && box[0] == 7 && box[1] == 9 &&
            box[2] == width - 14 && box[3] == height - 18, "Clouds must restore the disabled scissor box");
    const auto clouds = pixels();
    int gaps = 0, bright = 0, white = 0;
    for (int y = height / 2; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto bank = sample(clouds, x, y);
            const float change = bank.r - sample(day, x, y).r;
            if (change > 30) ++bright;
            if (change > 30 && bank.r > 225 && std::abs(bank.r - bank.b) < 14) ++white;
            if (change == 0) ++gaps;
        }
    }
    require(gaps > 5000 && bright > 5000, "Daylight clouds must leave visible blue sky between banks");
    require(white > 1000, "Sunlit noon clouds need neutral highlights");
    require(std::equal(day.begin(), day.begin() + width * (height / 2) * 3, clouds.begin()),
            "Clouds must not change the sky below the horizon");
    // On the same stationary frame, a driver shader specialization can
    // change the final blended color by one 8-bit rounding step.
    const auto sameClouds = [&](const Image& image) {
        return std::equal(clouds.begin(), clouds.end(), image.begin(),
                          [](int a, int b) { return std::abs(a - b) <= 1; });
    };
    camera.setPosition({3500, 180, -2400});
    draw(0);
    require(sameClouds(pixels()), "Camera translation must not shift the clouds");
    draw(12);
    const auto moved = pixels();
    int changed = 0;
    for (std::size_t i = 0; i < moved.size(); i += 3)
        if (std::abs(moved[i] - clouds[i]) > 20) ++changed;
    require(changed > 5000, "Clouds must drift as animation time advances");
    viewer::WeatherState restored;
    restored.clouds = 1.f;
    renderer.setWeather(restored, 12.);
    draw(0);
    const auto resumed = pixels();
    require(std::equal(moved.begin(), moved.end(), resumed.begin(), [](int a, int b) { return std::abs(a-b) <= 1; }),
            "Reopening a campaign shifted clouds back to the session clock");
    renderer.setWeather(restored);
    draw(0);
    require(sameClouds(pixels()), "Rewinding animation time must restore the same clouds");
    // An existing full-viewport scissor gives an uncropped reference draw.
    glScissor(0, 0, width, height);
    for (float pitch : {-18.f, 12.f}) {
        camera.setOrientation(-90, pitch);
        draw(0);
        const auto cropped = pixels();
        glEnable(GL_SCISSOR_TEST);
        draw(0);
        glGetIntegerv(GL_SCISSOR_BOX, box);
        require(glIsEnabled(GL_SCISSOR_TEST) && box[0] == 0 && box[1] == 0 &&
                box[2] == width && box[3] == height, "Clouds must respect the caller's scissor");
        glDisable(GL_SCISSOR_TEST);
        const auto full = pixels();
        require(std::equal(cropped.begin(), cropped.end(), full.begin(),
                           [](int a, int b) { return std::abs(a - b) <= 1; }),
                "Clipping cloud rows must preserve the pitched horizon");
    }
    camera.setOrientation(-90, 0);
    renderer.setSky(true);
    require(draw(12) == baseline && pixels() == day, "Disabling clouds must restore the original sky and draw count");
    glDeleteQueries(1, &query);
}

void checkRainbow(viewer::Renderer& renderer, viewer::Camera camera) {
    // Sample the real clearing front, with foreground rain particles disabled
    // so only changes to the sky can contribute to the comparison.
    constexpr double seconds = 158;
    const auto shower = viewer::WeatherOptions{}.at(seconds);
    auto dry = shower;
    dry.rain = 0;
    auto evening = viewer::dayNightLighting(17);
    shower.applyLighting(evening, seconds, true);
    const auto sun = evening.sun.direction;
    camera = camera.aimed({-sun.x, 0, -sun.z});
    camera.setOrientation(camera.yawDegrees(), 12);
    renderer.setSky(true, true);
    renderer.setDayNightLighting(evening);
    GLuint query;
    glGenQueries(1, &query);
    const auto draw = [&](const viewer::WeatherState& weather) {
        renderer.setWeather(weather);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(camera, seconds);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint count;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &count);
        return count;
    };
    const auto baseline = draw(dry);
    const auto background = pixels();
    require(draw(shower) > baseline, "Low sun and clearing rain must draw a rainbow");
    const auto bow = pixels();
    int blue = -1, green = -1, red = -1;
    for (int y = 0; y < height; ++y) {
        const auto change = sample(bow, width / 2, y) - sample(background, width / 2, y);
        if (change.b > 12 && change.b > change.g && change.b > change.r) blue = y;
        if (change.g > 12 && change.g > change.b && change.g > change.r) green = y;
        if (change.r > 12 && change.r > change.g && change.r > change.b) red = y;
    }
    require(blue > height / 2 && blue < green && green < red,
            "The arch must have a blue inner edge and a red outer edge opposite the sun");
    camera = camera.aimed(sun);
    draw(dry);
    const auto sunny = pixels();
    draw(shower);
    require(pixels() == sunny, "Looking toward the sun must hide the rainbow");
    for (const double hour : {0., 12.}) {
        renderer.setDayNightLighting(viewer::dayNightLighting(hour));
        require(draw(shower) == draw(dry), "Night and overhead sun must skip rainbow geometry");
    }
    renderer.setDayNightLighting(evening);
    auto overcast = shower;
    overcast.overcast = 1;
    const auto storm = draw(overcast);
    overcast.rain = 0;
    require(draw(overcast) == storm, "Full overcast must skip rainbow geometry");
    glDeleteQueries(1, &query);
    renderer.setWeather({});
    renderer.setSky(true);
}

void checkCloudTransmission(viewer::Renderer& renderer, viewer::Camera camera) {
    // At midnight the moon follows the noon sun. Check the visible disc
    // independently of the CPU sampler, against the dark sky behind it.
    viewer::WeatherState weather;
    weather.clouds = 1.f;
    const auto night = viewer::dayNightLighting(0);
    camera = camera.aimed(-night.sun.direction);
    camera.cycleViewMode();
    renderer.setSky(true, true);
    renderer.setWeather(weather);
    int open = 0, hidden = 0;
    for (int seconds = 0; seconds < 240 && (open < 3 || hidden < 3); ++seconds) {
        auto noon = viewer::dayNightLighting(12);
        weather.applyLighting(noon, seconds, false);
        const bool covered = noon.sun.color.r == 0.f;
        if (covered ? hidden >= 3 : (open >= 3 || noon.sun.color.r < 1.f)) continue;
        auto frame = night;
        viewer::applyMoonlight(frame, weather, seconds);
        renderer.setDayNightLighting(frame);
        renderer.render(camera, seconds);
        const auto disc = sample(pixels());
        require(covered ? disc.r < 80 : disc.r > 175, "Clouds on the sky and the light source disagree");
        if (covered) ++hidden;
        else ++open;
    }
    require(open == 3 && hidden == 3, "Missing clear or fully covered disc samples");
    renderer.setWeather({});
    renderer.setSky(true);
}

void checkMoonPhases(viewer::Renderer& renderer, viewer::Camera camera) {
    const auto midnight = viewer::dayNightLighting(0);
    camera = camera.aimed(-midnight.sun.direction);
    camera.cycleViewMode(); // Resolve the curve of the crescent at ten degrees.
    int area[8]{};
    for (unsigned phase = 0; phase < 8; ++phase) {
        auto night = midnight;
        night.moonPhase = phase;
        viewer::applyMoonlight(night, {});
        renderer.setDayNightLighting(night);
        renderer.render(camera);
        const auto image = pixels();
        int left = 0, right = 0;
        for (int y = height/2 - 36; y < height/2 + 36; ++y) {
            for (int x = width/2 - 36; x < width/2 + 36; ++x) {
                if (sample(image, x, y).r <= 180) continue;
                if (x < width/2) ++left;
                else ++right;
            }
        }
        area[phase] = left + right;
        if (phase == 2) require(left > 1200 && right < 30, "Waning half moon must be lit on the left");
        if (phase == 6) require(right > 1200 && left < 30, "Waxing half moon must be lit on the right");
    }
    require(area[0] > 2800 && area[4] < 30, "Full and new moon must show a complete and absent disc");
    for (int i = 0; i < 8; ++i) {
        const int change = area[(i+1) % 8] - area[i];
        require(i < 4 ? change < -250 : change > 250, "The moon must wane and wax through distinct phases");
    }
}

void checkSkyFog(viewer::Renderer& renderer, viewer::Camera camera, const Image& day) {
    const auto draw = [&] {
        renderer.render(camera);
        return pixels();
    };
    const auto horizon = sample(day, 0, 0);
    const auto contrast = [&](const Image& image, int y) {
        return glm::length(sample(image, width / 2, y) - horizon);
    };
    renderer.setGroundFog(true);
    const auto mist = draw();
    const float low = contrast(mist, 235) / contrast(day, 235);
    const float high = contrast(mist, 345) / contrast(day, 345);
    require(low < high && high < .8f && high > .3f,
            "Ground fog must fade shallow sky rays more than steep rays");
    const auto eye = camera.position();
    camera.setPosition(eye + glm::vec3(0, 30, 0));
    require(draw() == day, "Looking up above the fog layer must restore clear sky");
    renderer.setHaze(true);
    require(contrast(draw(), 235) < .9f * contrast(day, 235),
            "Distance haze must still reach the sky above ground fog");
    renderer.setHaze(false);
    camera.setPosition(eye);
    viewer::Atmosphere atmosphere;
    atmosphere.groundFog.startDistance = 60;
    renderer.setAtmosphere(atmosphere);
    const auto gap = draw();
    require(sample(gap, width / 2, 345) == sample(day, width / 2, 345) &&
            contrast(gap, 220) < contrast(day, 220),
            "Only rays leaving the layer within the clear foreground should escape the mist");

    // At very high density every sky layer should converge on the background,
    // including the additive stars and the opaque centers of the discs.
    atmosphere.groundFog.startDistance = 0;
    atmosphere.groundFog.density = 2;
    renderer.setAtmosphere(atmosphere);
    for (double hour : {6.7, 0.0, 12.0}) {
        const auto lighting = viewer::dayNightLighting(hour);
        renderer.setDayNightLighting(lighting);
        renderer.setSky(true, hour == 12);
        camera = camera.aimed(hour == 0 ? -lighting.sun.direction : lighting.sun.direction);
        const auto image = draw();
        const auto fog = renderer.cameraAtmosphere().backgroundSrgb() * 255.f;
        for (std::size_t i = 0; i < image.size(); ++i)
            require(std::abs(image[i] - fog[i % 3]) < 2, "Dense fog must obscure the entire sky");
    }
    renderer.setSky(true);
    renderer.setAtmosphere({});
    renderer.setGroundFog(false);
}

void checkLowDiscs(viewer::Renderer& renderer, const viewer::Camera& camera) {
    // Keep distance haze and use the same fair-weather ground layer as play.
    const viewer::WeatherState clear;
    renderer.setWeather(clear);
    renderer.setAtmosphere(clear.atmosphere({}));
    for (bool fog : {false, true}) {
        renderer.setGroundFog(fog);
        for (double hour : {6.25, 17.3, 17.75, 18.6}) {
            const auto lighting = viewer::dayNightLighting(hour);
            const bool moon = hour > 18;
            renderer.setDayNightLighting(lighting);
            renderer.render(camera.aimed(moon ? -lighting.sun.direction : lighting.sun.direction));
            const auto image = pixels();
            const auto disc = sample(image);
            const auto halo = .5f * (sample(image, width/2 - 12) + sample(image, width/2 + 12));
            require(glm::dot(disc - halo, glm::vec3(.21f, .72f, .07f)) > 20,
                    "The low sun and rising full moon must be brighter than their halos");
            if (moon)
                require(disc.b > disc.r, "Moonrise must keep its cool tint");
            else
                require(disc.r > 240 && disc.r > disc.g && disc.g > disc.b + 20,
                        "A low sun must stay warm in clear weather");
        }
    }
}

void checkSkyPalette() {
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setSky(true, true);
    viewer::Camera camera;
    camera.setPosition({0, 1.7f, 0});
    camera.setOrientation(-90, 0);
    const auto sky = [&](double hour, float clouds) {
        viewer::WeatherState weather;
        weather.clouds = clouds;
        renderer.setWeather(weather);
        renderer.setAtmosphere(weather.atmosphere({}));
        renderer.setDayNightLighting(viewer::dayNightLighting(hour));
        renderer.render(camera, 1.);
        return pixels();
    };
    const auto afternoon = sky(16.2, 0);
    const auto dusk = sky(18.19, 0);
    const auto clouds = sky(18.19, 1);
    const auto warm = sample(afternoon, width / 2, height / 2 + 12);
    const auto blue = sample(dusk, width / 2, height / 2 + 12);
    require(warm.r > warm.b + 20 && blue.b > blue.r + 30 && blue.b > 90,
            "The warm lower sky should turn blue and stay visible at dusk");
    int banks = 0, gaps = 0;
    for (int y = height * 2 / 3; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto bank = sample(clouds, x, y);
            const auto gap = sample(dusk, x, y);
            if (bank.b > bank.r + 12 && bank.r > gap.r + 12) ++banks;
            if (bank == gap) ++gaps;
        }
    }
    require(banks > 1000 && gaps > 1000, "Blue-hour clouds must remain distinct from the open sky");
    for (double hour : {6.25, 17.75}) {
        camera.setOrientation(hour < 12 ? 0.f : 180.f, 0);
        const auto open = sky(hour, 0);
        const auto lit = sky(hour, 1);
        int peach = 0;
        for (int y = height * 2 / 3; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto edge = sample(lit, x, y);
                if (edge.r > edge.g + 25 && edge.g > edge.b + 8 &&
                    edge.r > sample(open, x, y).r + 20) ++peach;
            }
        }
        require(peach > 1000, "Clouds should catch warm light at both sunrise and sunset");
    }
    checkLowDiscs(renderer, camera);
    viewer::Renderer::checkErrors("sky palette and low discs");
}

void checkSky(viewer::SceneDepthMode mode) {
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.setSceneDepthMode(mode);
    renderer.setShadows(false);
    // Isolate the clear sky and its translation invariance from height-dependent fog.
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    viewer::Camera camera;
    camera.setOrientation(-90, 0);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.render(camera);
    const auto clear = pixels();
    renderer.setSky(true);
    renderer.render(camera);
    const auto day = pixels();
    const auto high = sample(day, width/2, height-1);
    require(sample(day, 0, 0) == sample(clear) && glm::length(sample(day) - sample(clear)) < 2,
            "Sky must meet the existing fog color at and below the horizon");
    require(high.b > high.r + 80 && high.r < sample(day).r - 40,
            "The daylight sky must deepen to blue above the horizon");

    checkClouds(renderer, camera, day);
    checkSkyFog(renderer, camera, day);
    checkRainbow(renderer, camera);
    checkCloudTransmission(renderer, camera);
    checkMoonPhases(renderer, camera);

    for (const double hour : {6.7, 17.3, 0.0}) {
        const auto lighting = viewer::dayNightLighting(hour);
        renderer.setDayNightLighting(lighting);
        const auto light = hour == 0 ? -lighting.sun.direction : lighting.sun.direction;
        camera = camera.aimed(light);
        renderer.render(camera);
        const auto image = pixels();
        const auto disc = sample(image);
        require(disc.r > 205 && disc.g > 180 && disc.b > 110,
                "The moving sun and opposite moon must project at the center when aimed at them");
        require(glm::length(disc - sample(image, width/2+45)) > 40, "Disc must stand out from its halo");
    }

    camera.setOrientation(-90, 35);
    renderer.setNight(true);
    renderer.render(camera);
    const auto night = pixels();
    int stars = 0;
    for (std::size_t i = 0; i < night.size(); i += 3)
        if (night[i+2] > 45) ++stars;
    require(stars > 50 && stars < 2000, "A clear night must show sparse stars away from the moon");
    camera.setPosition({3500, 180, -2400});
    renderer.render(camera, 4);
    require(pixels() == night, "The sky must stay fixed when the camera moves without rotating");
    renderer.setSky(true, true);
    renderer.render(camera, 4);
    const auto cloudyNight = pixels();
    int dimmed = 0;
    for (std::size_t i = 2; i < night.size(); i += 3)
        if (night[i] > 75 && cloudyNight[i] + 20 < night[i]) ++dimmed;
    require(dimmed > 5, "Clouds must obscure stars at night");
    float depth = -1;
    glReadPixels(width/2, height/2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    require(depth == (mode == viewer::SceneDepthMode::Reversed32 ? 0.f : 1.f),
            "Sky, stars and clouds must leave the depth buffer clear");
    renderer.setRain(true);
    auto lightning = viewer::dayNightLighting(0);
    renderer.setDayNightLighting(lightning);
    renderer.render(camera, 8);
    const auto rainy = pixels();
    viewer::applyRainLightning(lightning, 8);
    renderer.setDayNightLighting(lightning);
    renderer.render(camera, 8);
    require(sample(pixels()).b > sample(rainy).b + 60, "Lightning must brighten the rainy sky");
    renderer.setSky(true);
    checkBolt(renderer, camera);
    renderer.setRain(false);
    renderer.setSky(false, true);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.render(camera);
    require(pixels() == clear, "Disabling the sky must restore the flat background");
    viewer::Renderer::checkErrors("sky, stars, clouds, rainbows and lightning");
}
} // namespace

int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Sky regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        checkSkyPalette();
        checkSky(viewer::SceneDepthMode::Conventional24);
        if (viewer::sceneClipControl()) checkSky(viewer::SceneDepthMode::Reversed32);
        std::cout << "Sky rendering tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
