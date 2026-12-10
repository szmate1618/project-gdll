#pragma once

namespace viewer {
struct DayNightLighting;
struct Atmosphere;

// Local presentation strengths in [0, 1]. Cloud opacity and overcast are
// independent so scattered clouds can gather before the sun fades.
struct WeatherState {
    float clouds = 0, overcast = 0, rain = 0, wind = 0, mist = 0, debris = 0;
    float roadWetness = 0; // May outlast precipitation, never drives falling rain.

    Atmosphere atmosphere(Atmosphere base) const;
    void applyLighting(DayNightLighting& lighting, double seconds, bool lightning) const;
};

struct WeatherOptions {
    bool changing = true;
    bool rain = false, clouds = false, treeWind = false, fogPatches = false, windDebris = false;

    // Absolute simulation time lets a late join or a sleep time jump sample
    // the same front without replaying earlier transitions.
    WeatherState at(double seconds) const;
};
} // namespace viewer
