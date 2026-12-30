#include "weather.hpp"
#include "day_night.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::array<float, 7> strengths(viewer::WeatherState s) {
    return {s.clouds, s.overcast, s.rain, s.wind, s.mist, s.debris, s.roadWetness};
}

void checkForecast() {
    viewer::WeatherOptions options;
    const auto clear = strengths({});
    viewer::WeatherOptions fixed;
    fixed.changing = false;
    require(strengths(fixed.at(115)) == clear, "Disabling weather must skip the forecast");
    fixed.rain = true;
    require(fixed.at(0).rain == 1 && fixed.at(230).rain == 1 && fixed.at(115).wind == 0,
            "Explicit rain must work independently of the forecast");
    const auto peak = options.at(115);
    require(strengths(options.at(0)) == clear && peak.rain == 1 && peak.clouds == 1 && peak.wind == 1 &&
            peak.debris == 0 && options.at(180).mist > 0 && strengths(options.at(230)) == clear,
            "The opening storm must build, rain, lift into mist and clear");
    const auto before = options.at(60);
    require(before.rain == 0 && before.roadWetness == 0 && before.clouds > .8f && before.debris > .5f,
            "Wind and clouds must arrive before precipitation");
    const auto clearing = options.at(170);
    require(clearing.rain == 0 && clearing.roadWetness > .75f &&
            options.at(190).roadWetness < clearing.roadWetness && options.at(190).roadWetness > 0 &&
            options.at(215).roadWetness == 0, "Roads must gradually dry after the last rainfall");

    bool shower = false, dryWind = false, fog = false;
    auto previous = clear;
    for (int step = 1; step <= 72000; ++step) {
        const auto state = options.at(step / 10.);
        const auto current = strengths(state);
        for (std::size_t i = 0; i < current.size(); ++i) {
            require(current[i] >= 0 && current[i] <= 1, "Weather intensity outside [0,1]");
            require(std::abs(current[i] - previous[i]) < .02f, "Weather jumped at a transition");
        }
        require(state.roadWetness >= state.rain, "Roads dried during rain");
        if (state.rain > 0) require(state.clouds == 1 && state.overcast > .6f, "Rain under clear skies");
        shower |= state.rain > .3f && state.rain < .6f && state.wind < .7f && state.mist == 0;
        dryWind |= state.wind > .75f && state.overcast < .2f;
        fog |= state.mist > .95f && !state.rain && !state.wind;
        previous = current;
    }
    require(shower && dryWind && fog, "Later fronts must vary in character");
    require(strengths(options.at(115)) == strengths(peak) &&
            strengths(options.at(170)) == strengths(clearing) &&
            strengths(options.at(350)) == strengths(viewer::WeatherOptions{}.at(350)),
            "Seeking or joining late must reproduce the same weather");
    options.rain = options.clouds = options.fogPatches = options.treeWind = options.windDebris = true;
    for (const auto value : strengths(options.at(0)))
        require(value == 1, "An explicit effect must stay on during clear weather");
}

void checkLightAndFog() {
    const auto noon = viewer::dayNightLighting(12);
    auto dim = noon;
    const auto storm = viewer::WeatherOptions{}.at(115);
    storm.applyLighting(dim, 8, false);
    require(dim.sun.color == glm::vec3(0) && dim.sun.skyAmbient.g > 0 && dim.sun.direction == noon.sun.direction &&
            dim.nightBlend == noon.nightBlend && !dim.lightning.brightness,
            "Overcast skies must dim daylight without triggering night or disabled flashes");
    auto flash = noon;
    storm.applyLighting(flash, 8, true);
    require(flash.lightning.brightness > 0 && flash.fogColor.b > dim.fogColor.b && flash.sun.color == glm::vec3(0),
            "The storm must use the existing lightning pulse");
    auto shower = storm;
    shower.rain = .4f;
    flash = noon;
    shower.applyLighting(flash, 8, true);
    require(!flash.lightning.brightness, "Light showers must not trigger lightning");
    viewer::Atmosphere base;
    base.groundFog.baseHeight = 87;
    const auto clear = viewer::WeatherState{}.atmosphere(base);
    const auto fog = viewer::WeatherOptions{}.at(180).atmosphere(base);
    require(fog.groundFog.baseHeight == 87 && fog.density > clear.density &&
            fog.groundFog.density > clear.groundFog.density, "Weather must preserve the map's fog height");
}

void checkMovingClouds() {
    const auto noon = viewer::dayNightLighting(12);
    const auto midnight = viewer::dayNightLighting(0);
    viewer::WeatherState scattered;
    scattered.clouds = 1.f;
    const auto sunlight = [&](double seconds) {
        auto frame = noon;
        scattered.applyLighting(frame, seconds, false);
        require(frame.sun.skyAmbient == noon.sun.skyAmbient && frame.nightBlend == 0,
                "A cloud crossing the disc should leave scattered daylight");
        return frame.sun.color.r / noon.sun.color.r;
    };
    const auto moonlight = [&](double seconds) {
        auto frame = midnight;
        viewer::applyMoonlight(frame, scattered, seconds);
        require(frame.sun.color == glm::vec3(0), "Moonlight cast a directional shadow");
        return frame.sun.skyAmbient.b - midnight.sun.skyAmbient.b;
    };
    // At midnight the full moon follows the same direction as the noon sun.
    // Look for both an opaque bank and an open gap without fixing a noise seed.
    double hidden = -1, open = -1;
    float previous = sunlight(0);
    bool partial = false;
    for (int step = 1; step <= 60 * 240; ++step) {
        const double seconds = step / 60.;
        const float value = sunlight(seconds);
        require(value >= 0 && value <= 1 && std::abs(value - previous) < .08f,
                "Drifting clouds caused a discontinuity in direct sunlight");
        previous = value;
        if (value == 0) hidden = seconds;
        if (value > .99f) open = seconds;
        partial |= value > .25f && value < .75f;
    }
    require(hidden >= 0 && open >= 0 && partial && sunlight(hidden) == 0 && sunlight(open) > .99f,
            "The same forecast must reproduce full, partial and absent sunlight when seeking");
    require(moonlight(hidden) > 0 && moonlight(hidden) < .65f * moonlight(open),
            "Clouds over the full moon must dim its diffuse light without extinguishing it");
    scattered.clouds = .5f;
    require(sunlight(hidden) > .45f && sunlight(hidden) < .55f,
            "A translucent cloud bank must let partial sunlight through");
}
}

int main() {
    try {
        checkForecast();
        checkLightAndFog();
        checkMovingClouds();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
