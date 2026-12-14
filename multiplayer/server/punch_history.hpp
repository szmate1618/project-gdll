#pragma once

#include "punch_samples.hpp"

namespace multiplayer {
// Hold four consecutive solves to measure the error of linear interpolation
// at the two interior ticks. Keep the samples only for arms that need them,
// including rebounds and settling after the motor has gone back to rest.
class PunchHistory {
public:
    void record(std::uint64_t tick, const viewer::PlayerBodyPose& pose) {
        if (!pose.enabled) { count_ = 0; return; }
        if (tick != tick_ + 1 || glm::distance(eye_, pose.eye) > 2.f) count_ = 0;
        eye_ = pose.eye;
        tick_ = tick;
        if (count_ < 4) ++count_;
        hands_ = 0;
        auto& current = frames_[tick % 4];
        for (int i = 0; i < 2; ++i) {
            const auto part = std::size_t(i ? viewer::PlayerBodyPart::rightFist : viewer::PlayerBodyPart::leftFist);
            current[i] = {glm::vec3(pose.parts[part-1][3]) - pose.eye, glm::vec3(pose.parts[part][3]) - pose.eye};
            if (count_ < 4) continue;
            const auto& start = frames_[(tick+1) % 4][i];
            for (int step=1; step<=2; ++step) {
                const auto& mid = frames_[(tick+1+step) % 4][i];
                const float t = step / 3.f;
                constexpr float tolerance = .0009f; // Metres, just above the maximum millimetre quantization error.
                if (glm::distance(glm::mix(start.fist,current[i].fist,t),mid.fist) > tolerance ||
                    glm::distance(glm::mix(start.forearm,current[i].forearm,t),mid.forearm) > tolerance) {
                    hands_ |= 1u << i;
                    break;
                }
            }
        }
    }

    PunchSamples samples(std::uint64_t tick) const {
        if (tick != tick_ || count_ != 4 || !hands_) return {};
        return {{frames_[(tick+2) % 4], frames_[(tick+3) % 4]}, hands_};
    }
private:
    std::uint64_t tick_ = 0;
    int count_ = 0;
    glm::vec3 eye_{};
    std::array<PunchSamples::Frame, 4> frames_{};
    std::uint8_t hands_ = 0;
};
} // namespace multiplayer
