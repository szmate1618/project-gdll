#include "day_night.hpp"
#include "muzzle_flash.hpp"
#include "weather.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Function>
void rejects(Function function) {
    bool rejected = false;
    try { function(); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "Invalid clock inputs must be rejected");
}

void checkClock() {
    viewer::DayNightCycle clock{23.0, 1200.0};
    require(clock.hourAt(0) == 23.0, "Clock must start at the requested hour");
    require(std::abs(clock.nextMidnightAtOrAfter(0) - 50) < 1e-9 &&
            std::abs(clock.nextMidnightAtOrAfter(100) - 1250) < 1e-9,
            "Midnight scheduling must use the configured start hour and day length");
    require(clock.nextMidnightAtOrAfter(50) == 50,
            "An actor spawned exactly at midnight may activate immediately");
    require(clock.hourAt(100) == 1.0, "Clock must wrap through midnight");
    require(clock.hourAt(600) == 11.0, "Half a cycle must advance twelve hours");
    require(clock.hourAt(1200) == 23.0 && clock.hourAt(1200000100) == 1.0,
            "Whole days must wrap without losing the start hour");
    require(clock.moonPhaseAt(0) == 0 && clock.moonPhaseAt(100) == 0 &&
            clock.moonPhaseAt(649) == 0 && clock.moonPhaseAt(650) == 1,
            "The moon must keep its phase across midnight and advance at noon");
    for (unsigned night = 0; night <= 8; ++night)
        require(clock.moonPhaseAt(1200. * night) == night % 8, "Moon must cycle over eight nights");
    clock.dayLengthSeconds = 0;
    require(clock.moonPhaseAt(1000000) == 0, "Frozen night must keep the full moon");
    require(std::isinf(clock.nextMidnightAtOrAfter(1000000)),
            "A clock frozen away from midnight cannot schedule a midnight wake");
    require(viewer::DayNightCycle{0, 0}.nextMidnightAtOrAfter(37) == 37,
            "A clock frozen at midnight must allow immediate activation");
    require(clock.hourAt(1000000) == 23.0, "Zero duration must freeze the requested hour");
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    for (const auto hour : {-1.0, 24.0, nan}) {
        rejects([&] { viewer::DayNightCycle{hour, 1200}.hourAt(0); });
        rejects([&] { viewer::dayNightLighting(hour); });
    }
    for (const auto duration : {-1.0, 0.5, nan})
        rejects([&] { viewer::DayNightCycle{12, duration}.hourAt(0); });
    rejects([&] { clock.hourAt(-1); });
    rejects([&] { clock.hourAt(nan); });
}

void checkLighting() {
    const viewer::SunLighting day;
    const viewer::NightLighting night;
    const viewer::Atmosphere atmosphere;
    const auto noon = viewer::dayNightLighting(12);
    const auto midnight = viewer::dayNightLighting(0);
    require(glm::length(noon.sun.color - day.color) < 1e-6f && noon.nightBlend == 0,
            "Noon must retain full daylight");
    require(glm::length(noon.fogColor - atmosphere.color) < 1e-6f &&
            glm::length(noon.unlitColor - glm::vec3(1)) < 1e-6f,
            "Noon sky and unlit tree colors must retain daylight settings");
    require(glm::length(midnight.sun.color) == 0 && midnight.nightBlend == 1 &&
            glm::length(midnight.sun.skyAmbient - night.skyAmbient) < 1e-6f &&
            glm::length(midnight.sun.groundAmbient - night.groundAmbient) < 1e-6f &&
            glm::length(midnight.unlitColor - night.skyAmbient) < 1e-6f &&
            glm::length(midnight.fogColor - night.fogColor) < 1e-6f,
            "Midnight must match fixed night without direct sunlight");
    const auto sunrise = viewer::dayNightLighting(6);
    const auto sunset = viewer::dayNightLighting(18);
    const auto dusk = viewer::dayNightLighting(18.19);
    require(dusk.fogColor.b > dusk.fogColor.g && dusk.fogColor.g > dusk.fogColor.r &&
            dusk.fogColor.b > midnight.fogColor.b && dusk.fogColor.b < noon.fogColor.b,
            "The twilight horizon must cool to blue before fading to night");
    require(sunrise.sun.direction.x > 0.99f && sunset.sun.direction.x < -0.99f &&
            noon.sun.direction.y > 0.9f && noon.sun.direction.z > 0,
            "Sun must rise in the east, pass overhead to the south, and set in the west");
    require(glm::length(sunrise.sun.color) == 0 && glm::length(sunset.sun.color) == 0,
            "The horizon must retain twilight without direct light or its shadow pass");
    require(sunset.nightBlend > 0 && sunset.nightBlend < 1 &&
            sunset.unlitColor.r > midnight.unlitColor.r && sunset.unlitColor.r < noon.unlitColor.r,
            "Twilight must blend tree colors");
    require(noon.beamExposure() > 0 && noon.beamExposure() < sunset.beamExposure() &&
            sunset.beamExposure() < midnight.beamExposure() && midnight.beamExposure() == 1.f,
            "Beams must stay visible through the day and reach full strength at night");
    const auto low = viewer::dayNightLighting(6.25);
    const auto fading = viewer::dayNightLighting(6.5);
    const auto high = viewer::dayNightLighting(7);
    require(glm::length(low.sun.color) == 0 && glm::length(fading.sun.color) > 0 &&
            glm::length(fading.sun.color) < glm::length(high.sun.color),
            "Very long shadows must fade out before the sun reaches the horizon");
    require(fading.sun.color.r / day.color.r > fading.sun.color.b / day.color.b,
            "Low sunlight must have a warmer color than daylight");
}

void checkOutdoorLight() {
    auto noon = viewer::dayNightLighting(12);
    auto afternoon = viewer::dayNightLighting(16.2);
    auto cloudy = afternoon;
    cloudy.sun.color *= .5f;
    noon.gradeSunlight();
    afternoon.gradeSunlight();
    cloudy.gradeSunlight();
    const auto& sun = afternoon.sun;
    require(sun.color.r / sun.color.b > noon.sun.color.r / noon.sun.color.b &&
            sun.skyAmbient.b / sun.skyAmbient.r > noon.sun.skyAmbient.b / noon.sun.skyAmbient.r,
            "Low sunlight should warm the lit surfaces and cool the shade");
    require(glm::length(cloudy.sun.color * 2.f - sun.color) < 1e-5f,
            "Grading must retain weather attenuation");
    const auto dusk = viewer::dayNightLighting(18.19);
    require(dusk.clearSkyWeight(0, 0) > .95f && viewer::dayNightLighting(0).clearSkyWeight(0, 0) == 0,
            "Twilight haze must last through blue hour and fade before full night");
    require(noon.clearSkyWeight(1, 0) == 0 && noon.clearSkyWeight(0, 1) == 0,
            "Storms and thick mist must keep their local fog colour");
}

void checkMoonlight() {
    const auto midnight = viewer::dayNightLighting(0);
    const auto lit = [&](unsigned phase, viewer::WeatherState weather = {}) {
        auto frame = midnight;
        frame.moonPhase = phase;
        viewer::applyMoonlight(frame, weather);
        require(frame.sun.color == glm::vec3(0) && frame.sun.direction == midnight.sun.direction &&
                frame.nightBlend == 1 && frame.beamExposure() == midnight.beamExposure(),
                "Moonlight must keep the night shader, beams and disabled sun shadows");
        return frame;
    };
    const auto full = lit(0), dark = lit(4);
    require(dark.sun.skyAmbient == midnight.sun.skyAmbient && dark.sun.groundAmbient == midnight.sun.groundAmbient &&
            dark.unlitColor == midnight.unlitColor && dark.fogColor == midnight.fogColor,
            "The new moon must preserve the original night palette");
    require(full.sun.skyAmbient.b > full.sun.skyAmbient.g && full.sun.skyAmbient.g > full.sun.skyAmbient.r &&
            full.sun.skyAmbient.g > dark.sun.skyAmbient.g && full.sun.groundAmbient.g > dark.sun.groundAmbient.g &&
            full.unlitColor.g > dark.unlitColor.g && full.fogColor.g > dark.fogColor.g,
            "Cool moonlight must reach surfaces, cards and the horizon together");
    for (unsigned phase = 1; phase <= 4; ++phase) {
        const auto waning = lit(phase).sun.skyAmbient;
        require(waning.g < lit(phase - 1).sun.skyAmbient.g &&
                glm::distance(waning, lit(8 - phase).sun.skyAmbient) < 1e-6f,
                "Matching waxing and waning crescents must give the same ambient light");
    }
    viewer::WeatherState cloud, mist;
    cloud.overcast = mist.mist = 1.f;
    require(lit(0, cloud).sun.skyAmbient.g < lit(2).sun.skyAmbient.g &&
            lit(0, mist).fogColor.g < full.fogColor.g, "Storms and mist must attenuate moonlight");
    // The last daylight and ambient moonlight must overlap, even before
    // the disc is clear of the horizon. Check both ends of a full-moon night.
    for (double hour : {18.25, 18.47, 5.53, 5.75}) {
        auto twilight = viewer::dayNightLighting(hour);
        viewer::applyMoonlight(twilight, {});
        require(twilight.fogColor.g >= full.fogColor.g - .0001f,
                "The full-moon horizon must not fade to black during twilight");
    }
}

void checkDarkAdaptation() {
    auto night = viewer::dayNightLighting(0);
    night.moonPhase = 4;
    const auto observe = [&](viewer::DarkAdaptation& eyes, int seconds, int fps, bool beam = false) {
        auto frame = night;
        for (int i = 0; i < seconds * fps; ++i) {
            frame = night;
            eyes.apply(frame, 1.f / fps, beam, {}, {});
        }
        return frame;
    };
    viewer::DarkAdaptation eyes, fast;
    const auto early = observe(eyes, 2, 30);
    const auto adapted = observe(eyes, 23, 30);
    const auto settled = observe(fast, 25, 144);
    require(early.sun.skyAmbient.g > night.sun.skyAmbient.g && early.sun.skyAmbient.g < adapted.sun.skyAmbient.g &&
            glm::distance(adapted.sun.skyAmbient, settled.sun.skyAmbient) < 1e-5f,
            "Sensitivity must grow gradually and consistently across frame rates");
    auto withBeam = eyes;
    const auto beam = observe(withBeam, 2, 60, true);
    require(beam.sun.skyAmbient.g > night.sun.skyAmbient.g && beam.sun.skyAmbient.g < adapted.sun.skyAmbient.g &&
            beam.beamExposure() == night.beamExposure() && beam.sun.color == glm::vec3(0),
            "The held light should reduce adaptation without changing the beam or sun");
    require(observe(withBeam, 25, 60).sun.skyAmbient.g > adapted.sun.skyAmbient.g,
            "Eyes must recover after the beam is switched off");

    auto flash = night;
    viewer::applyRainLightning(flash, 8);
    fast.apply(flash, 1.f / 60, false, {}, {});
    const auto after = observe(fast, 1, 60);
    require(after.unlitColor.g < beam.unlitColor.g && observe(fast, 25, 60).unlitColor.g > after.unlitColor.g,
            "Lightning must briefly cost more sensitivity than steady flashlight use");
    const viewer::MuzzleFlashLight blast{{1, 0, 0}, {35, 14, 3}, 12};
    auto near = night, far = night;
    auto other = eyes;
    eyes.apply(near, .01f, false, {}, {blast});
    other.apply(far, .01f, false, {20, 0, 0}, {blast});
    require(near.sun.skyAmbient.g < beam.sun.skyAmbient.g && far.sun.skyAmbient.g >= adapted.sun.skyAmbient.g,
            "Blast glare must be local to observers within the light range");
    const auto noon = viewer::dayNightLighting(12);
    auto day = noon;
    viewer::applyMoonlight(day, {});
    other.apply(day, .01f, false, {}, {blast});
    require(day.sun.skyAmbient == noon.sun.skyAmbient && day.sun.groundAmbient == noon.sun.groundAmbient &&
            day.unlitColor == noon.unlitColor && day.fogColor == noon.fogColor &&
            observe(other, 1, 60).sun.skyAmbient.g < early.sun.skyAmbient.g,
            "Daylight must reset adaptation and retain the original daytime grade");
}

void checkLightning() {
    for (double hour : {0.0, 6.0, 12.0}) {
        const auto base = viewer::dayNightLighting(hour);
        const auto at = [&](double seconds) {
            auto frame = base;
            viewer::applyRainLightning(frame, seconds);
            require(frame.sun.direction == base.sun.direction && frame.sun.color == base.sun.color &&
                    frame.nightBlend == base.nightBlend, "Lightning must preserve direct lights and shadow selection");
            return frame;
        };
        const auto flash = at(8.0);
        require(flash.sun.skyAmbient.b > base.sun.skyAmbient.b && flash.sun.groundAmbient.b > base.sun.groundAmbient.b &&
                flash.unlitColor.b > base.unlitColor.b && flash.fogColor.b > base.fogColor.b,
                "Flash must light scenery, unlit cards and the fog together");
        require(at(7.9).fogColor == base.fogColor && at(8.6).fogColor == base.fogColor &&
                at(8.2).fogColor.b < flash.fogColor.b && at(8.2).fogColor.b > base.fogColor.b,
                "Lightning must fade and leave the base palette unchanged between flashes");
        require(at(8.0).fogColor == flash.fogColor, "Seeking back to a flash must reproduce it");
        const auto repeat = at(8.2).lightning;
        require(flash.lightning.brightness > repeat.brightness && repeat.brightness > 0 &&
                repeat.seed == flash.lightning.seed, "A dimmer return stroke must reuse the bolt");
        for (double t : {7.9, 8.16, 8.4, 17.0})
            require(at(t).lightning.brightness == 0, "Bolt must disappear between strokes and strikes");
        const auto next = at(29.04).lightning;
        require(next.brightness > 0 && next.seed != repeat.seed, "Successive strikes must vary the path");
    }
}

void checkContinuity() {
    auto previous = viewer::dayNightLighting(0);
    // Sample the full day, including both sides of each fade threshold and
    // midnight. Adjacent frames must not switch lights, trees, sky, or fog.
    for (int second = 1; second <= 86400; ++second) {
        const auto current = viewer::dayNightLighting(second == 86400 ? 0.0 : second / 3600.0);
        require(std::abs(glm::length(current.sun.direction) - 1.0f) < 1e-5f,
                "Sun direction must remain finite and normalized all day");
        require(glm::length(current.sun.direction - previous.sun.direction) < 0.001f &&
                glm::length(current.sun.color - previous.sun.color) < 0.002f &&
                glm::length(current.fogColor - previous.fogColor) < 0.002f &&
                glm::length(current.unlitColor - previous.unlitColor) < 0.002f &&
                std::abs(current.nightBlend - previous.nightBlend) < 0.002f &&
                std::abs(current.beamExposure() - previous.beamExposure()) < 0.002f,
                "Lighting must be continuous across the full day");
        previous = current;
    }
}

void checkDisplayTint() {
    require(glm::length(viewer::dayNightDisplayTint(viewer::dayNightLighting(12)) - glm::vec3(1)) < 1e-6f,
            "Display-space day/night tint must preserve daylight colors");
    viewer::DayNightLighting lighting;
    lighting.unlitColor = {.5f, .003f, 0};
    const auto tint = viewer::dayNightDisplayTint(lighting);
    // Independent reference display values: half-linear white is sRGB 188/255;
    // the low channel falls in the linear toe of the transfer function.
    require(std::abs(tint.r * 255 - 188) < 1 && std::abs(tint.g - .03876f) < 1e-6f && tint.b == 0,
            "Display tint must encode linear light instead of crushing night colors");
}
}

int main() {
    try {
        checkClock();
        checkLighting();
        checkOutdoorLight();
        checkMoonlight();
        checkDarkAdaptation();
        checkLightning();
        checkContinuity();
        checkDisplayTint();
        std::cout << "Day/night tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
