#include "radio_audio.hpp"
#include "audio_wave.hpp"
#include "physics_world.hpp"
#include "vehicle_layer.hpp"

#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr int rate = 48000, frames = rate / 8;
using Stereo = std::array<float, frames * 2>;
Stereo render(ALCdevice* device) {
    Stereo samples{};
    alcRenderSamplesSOFT(device, samples.data(), frames);
    return samples;
}

// Ignore the initial gain ramp. Measure the actual stereo output, including
// source direction and the low-pass filter, independently of the mix settings.
double energy(const Stereo& samples, int channel) {
    double sum = 0;
    for (int i = frames / 4; i < frames; ++i) {
        const auto sample = samples[2 * i + channel];
        sum += sample * sample;
    }
    return sum;
}

void checkRadio(ALCdevice* device, const std::filesystem::path& path) {
    auto world = std::make_shared<PhysicsWorld>();
    VehicleLayer cars(world);
    cars.add({3, 0, 0});
    const auto outside = [&] { return carRadioMix(cars, {}, {}); };
    require(!outside().speakers[0].gain, "Untouched parked cars must be silent");
    const auto initial = carRadioMix(cars, {}, 0);
    require(initial.cabinPower == false && !initial.speakers[0].gain, "A fresh cabin must show RADIO OFF and be silent");
    cars.toggleRadio(0);
    const auto cabin = carRadioMix(cars, {0, 0, 90}, 0);
    const auto muted = carRadioMix(cars, {}, 0, false);
    require(cabin.cabinPower == true && cabin.speakers[0].interior && !cabin.speakers[1].gain &&
            muted.cabinPower == true && !muted.speakers[0].gain, "Chase camera or mute changed cabin power");

    RadioAudio station(path);
    station.update(cabin, 1.375, false);
    render(device);
    const auto riding = render(device);
    require(energy(riding, 0) > .01, "Expected an audible broadcast");
    const double duration = AudioWave(path).seconds();
    {
        RadioAudio joining(path);
        station.update({}, 1.625, false);
        joining.update(cabin, 1.5 + duration, false);
        const auto late = render(device);
        double error = 0;
        for (int i = frames / 2; i < 2 * frames; ++i) error += std::abs(late[i] - riding[i]);
        require(error / frames < .0001, "Late join restarted the station or lost the station clock");
    }

    const auto panel = [&](VehiclePart part, std::uint8_t travel) {
        auto pose = cars.pose(0);
        pose.panels = {};
        pose.panels.travel[partIndex(part)] = travel;
        cars.setPose(0, pose, {});
        return outside();
    };
    const auto closed = outside();
    const auto half = panel(VehiclePart::LeftGlass, 128);
    const auto open = panel(VehiclePart::LeftGlass, 255);
    require(closed.speakers[0].gain < half.speakers[0].gain && half.speakers[0].gain < open.speakers[0].gain,
            "Partly lowered glass should leak an intermediate volume");
    require(!carRadioMix(cars, {-30, 0, 0}, {}).speakers[0].gain &&
            carRadioMix(cars, {-10, 0, 0}, {}).speakers[0].gain < open.speakers[0].gain,
            "Outdoor radio did not fade with distance");
    const auto play = [&](const CarRadioMix& mix) {
        station.update(mix, 1.5, false);
        return render(device);
    };
    const auto shut = play(closed);
    const auto down = play(open);
    require(energy(shut, 1) > 0 && energy(down, 1) > 9 * energy(shut, 1) &&
            energy(down, 1) > 2 * energy(down, 0), "Expected quiet closed car and louder open window on the right");
    double overlap = 0;
    for (int i = frames / 4; i < frames; ++i) overlap += down[2 * i + 1] * riding[2 * i + 1];
    require(overlap > .99 * std::sqrt(energy(down, 1) * energy(riding, 1)),
            "The open window and the cabin played different parts of the broadcast");
    auto filtered = closed;
    filtered.speakers[0].gain = open.speakers[0].gain;
    require(energy(play(filtered), 1) < energy(down, 1), "Closed cabin did not muffle the broadcast");
    require(panel(VehiclePart::FrontRight, 255).speakers[0].gain > closed.speakers[0].gain,
            "Opening a door kept the cabin sealed");
    auto pose = cars.pose(0);
    pose.panels = {};
    pose.panels.broken = 1;
    cars.setPose(0, pose, {});
    require(outside().speakers[0].gain > closed.speakers[0].gain, "Broken glass kept the cabin sealed");
    cars.toggleRadio(0);
    require(carRadioMix(cars, {}, 0).cabinPower == false && !outside().speakers[0].gain,
            "Turning off the radio did not silence the car for everyone");
    for (int i = 1; i < 7; ++i) cars.setRadioOn(cars.add({-float(i), 0, 0}), true);
    const auto crowd = carRadioMix(cars, {}, 6);
    station.update(crowd, 2, false);
    require(crowd.speakers.front().interior && station.playing() == CarRadioMix::capacity,
            "Nearby radios displaced the listener's car or exceeded the source budget");
    station.update({}, 2.1, false);
    render(device);
    const auto quiet = render(device);
    require(!energy(quiet, 0) && !energy(quiet, 1), "Radio sources survived leaving the area");
}
}

int main(int argc, char** argv) {
    auto* device = alcLoopbackOpenDeviceSOFT(nullptr);
    if (!device) return 1;
    const ALCint attributes[]{ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT, ALC_FORMAT_TYPE_SOFT, ALC_FLOAT_SOFT,
                              ALC_FREQUENCY, rate, ALC_HRTF_SOFT, ALC_FALSE, 0};
    auto* context = alcCreateContext(device, attributes);
    int result = 0;
    try {
        require(context && alcMakeContextCurrent(context), "Cannot create OpenAL loopback context");
        require(argc == 2, "Expected audio assets directory");
        checkRadio(device, std::filesystem::path(argv[1]) / "car_radio.wav");
        require(alGetError() == AL_NO_ERROR && alcGetError(device) == ALC_NO_ERROR, "Radio backend error");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    alcMakeContextCurrent(nullptr);
    if (context) alcDestroyContext(context);
    alcCloseDevice(device);
    return result;
}
