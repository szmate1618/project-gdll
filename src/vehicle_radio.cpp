#include "vehicle_radio.hpp"
#include "vehicle_layer.hpp"
#include <algorithm>

namespace viewer {
namespace {
// Approximate the whole cabin by its widest opening. A broken pane is
// equivalent to a fully lowered window, and a raised trunk lid leaks less.
float openness(const VehiclePanels& panels) {
    if (panels.broken) return 1;
    float open = 0;
    for (std::size_t i = 0; i < panels.travel.size(); ++i) {
        const float weight = i == partIndex(VehiclePart::Trunk) ? .4f : 1.f;
        open = std::max(open, weight * panels.travel[i] / 255.f);
    }
    return open;
}
}

CarRadioSource carRadioSource(const VehicleConfig& config, const VehiclePose& pose) {
    const auto eye = config.seats.front().eyePosition;
    const auto dash = pose.chassis.center + pose.chassis.rotation * glm::vec3(0, eye.y - .35f, eye.z - .4f);
    return {dash, openness(pose.panels)};
}

CarRadioMix carRadioMix(const VehicleLayer& cars, glm::vec3 listener,
                        std::optional<std::size_t> cabin, bool audible) {
    CarRadioMix mix;
    if (cabin) mix.cabinPower = cars.radioOn(*cabin);
    if (!audible) return mix;
    if (mix.cabinPower.value_or(false)) mix.speakers.front() = {{}, .18f, 1, true};

    for (const auto car : cars.panelCandidates(listener, listener, CarRadioSource::maxRange)) {
        if (car == cabin || !cars.radioOn(car)) continue;
        const auto source = carRadioSource(cars.config(car), cars.pose(car));
        const float distance = glm::distance(source.position, listener);
        if (distance >= source.range()) continue;
        const float fade = 1 - distance / source.range();
        const float gain = glm::mix(.045f, .14f, source.openness) * fade * fade;
        CarRadioMix::Speaker speaker{source.position, gain, glm::mix(.015f, 1.f, source.openness), false};
        for (auto& slot : mix.speakers)
            if (speaker.gain > slot.gain) std::swap(speaker, slot);
    }
    return mix;
}
} // namespace viewer
