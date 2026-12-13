#include "player_gaits.hpp"

#include <json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace viewer {
namespace {
PlayerGaitPose readKey(const nlohmann::json& row) {
    if (!row.is_array() || row.size() != 34) throw std::runtime_error("Expected 34 values per gait key");
    const auto v = row.get<std::array<float, 34>>();
    for (const float x : v)
        if (!std::isfinite(x)) throw std::runtime_error("Non-finite gait key");
    const auto rotation = [&](int i) {
        const glm::quat q(v[i + 3], v[i], v[i + 1], v[i + 2]);
        if (std::abs(glm::length(q) - 1.f) > .001f) throw std::runtime_error("Invalid gait rotation");
        return glm::normalize(q);
    };
    PlayerGaitPose key;
    key.sway = {v[0], v[1]};
    key.hips = rotation(2);
    key.chest = rotation(6);
    key.head = rotation(10);
    for (int i = 0; i < 2; ++i) {
        auto& side = key.sides[i];
        side.arm = rotation(14 + i * 8);
        side.forearm = rotation(18 + i * 8);
        side.lift = v[30 + i * 2];
        side.pitch = v[31 + i * 2];
    }
    return key;
}
} // namespace

PlayerGaitPose blendGait(const PlayerGaitPose& a, const PlayerGaitPose& b, float t) {
    PlayerGaitPose out;
    out.sway = glm::mix(a.sway, b.sway, t);
    out.hips = glm::slerp(a.hips, b.hips, t);
    out.chest = glm::slerp(a.chest, b.chest, t);
    out.head = glm::slerp(a.head, b.head, t);
    for (int i = 0; i < 2; ++i) {
        auto& side = out.sides[i];
        side.arm = glm::slerp(a.sides[i].arm, b.sides[i].arm, t);
        side.forearm = glm::slerp(a.sides[i].forearm, b.sides[i].forearm, t);
        side.lift = glm::mix(a.sides[i].lift, b.sides[i].lift, t);
        side.pitch = glm::mix(a.sides[i].pitch, b.sides[i].pitch, t);
    }
    return out;
}

PlayerGaits::PlayerGaits(const std::filesystem::path& path) {
    try {
        std::ifstream input(path);
        if (!input) throw std::runtime_error("Cannot open gait library");
        const auto data = nlohmann::json::parse(input);
        if (data.at("version") != 2) throw std::runtime_error("Unsupported gait library");
        auto read = [&](const char* name, bool hasStride) {
            const auto& item = data.at(name);
            Clip clip;
            clip.duration = item.at("duration").get<float>();
            const auto& keys = item.at("keys");
            if (!keys.is_array() || keys.size() < 2 || keys.size() > 3600 ||
                !std::isfinite(clip.duration) || clip.duration <= 0)
                throw std::runtime_error("Invalid gait cycle");
            const auto& strike = item.at("rightStrike");
            if (hasStride && strike.is_number_unsigned() && strike > 0 && strike < keys.size())
                clip.rightStrike = strike.get<std::size_t>();
            else if (hasStride || !strike.is_null())
                throw std::runtime_error(std::string("Invalid contact marker for ") + name);
            clip.keys.reserve(keys.size());
            for (const auto& key : keys) clip.keys.push_back(readKey(key));
            return clip;
        };
        idle_ = read("idle", false);
        walk_ = read("walk", true);
        jog_ = read("jog", true);
        run_ = read("run", true);
        takeoff_ = read("takeoff", false);
        air_ = read("air", false);
        landing_ = read("landing", false);
    } catch (const std::exception& e) {
        throw std::runtime_error(path.string() + ": " + e.what());
    }
}

PlayerGaitPose PlayerGaits::Clip::cycle(float phase) const {
    // Map each half of a stride separately for asymmetrical clips.
    const float count = static_cast<float>(keys.size());
    const float right = rightStrike ? float(rightStrike) : count * .5f;
    const float frame = phase < .5f ? 2 * phase * right : right + (2 * phase - 1) * (count - right);
    const auto index = static_cast<std::size_t>(frame);
    return blendGait(keys[index % keys.size()], keys[(index + 1) % keys.size()], frame - index);
}

PlayerGaitPose PlayerGaits::Clip::once(float seconds) const {
    const float frame = std::clamp(seconds / duration, 0.f, 1.f) * float(keys.size() - 1);
    const auto index = static_cast<std::size_t>(frame);
    return blendGait(keys[index], keys[std::min(index + 1, keys.size() - 1)], frame - index);
}

PlayerGaitPose PlayerGaits::airborne(float seconds, bool rising) const {
    if (!std::isfinite(seconds)) throw std::invalid_argument("Invalid flight time");
    // Let the controller decide when ascent ends, even after a low ceiling.
    if (rising) return takeoff_.once(seconds);
    return air_.cycle(glm::fract(seconds / air_.duration));
}

PlayerGaitPose PlayerGaits::landing(float seconds) const {
    if (!std::isfinite(seconds)) throw std::invalid_argument("Invalid landing time");
    return landing_.once(seconds);
}

PlayerGaitPose PlayerGaits::forward(float speed, float phase, double elapsed) const {
    // The controller's default 3 m/s travel is closer to the jog cycle.
    constexpr float walk = 1.15f, jog = 3.f, run = 6.f;
    if (speed < walk) {
        const auto idle = idle_.cycle(float(glm::fract(elapsed / idle_.duration)));
        if (speed <= 0) return idle;
        return blendGait(idle, walk_.cycle(phase), glm::smoothstep(0.f, walk, speed));
    }
    if (speed < jog)
        return blendGait(walk_.cycle(phase), jog_.cycle(phase), glm::smoothstep(walk, jog, speed));
    if (speed >= run) return run_.cycle(phase);
    return blendGait(jog_.cycle(phase), run_.cycle(phase), glm::smoothstep(jog, run, speed));
}

void PlayerGaitPose::lean(glm::vec2 radians) {
    // Rig space faces +Z, with +X to the left. Positive Z rotation leans right.
    const auto tilt = glm::angleAxis(radians.y, glm::vec3(0, 0, 1)) *
                      glm::angleAxis(radians.x, glm::vec3(1, 0, 0));
    const auto before = hips * chest;
    chest = glm::inverse(hips) * tilt * before;
    head = glm::inverse(tilt * before) * before * head;
}

PlayerGaitPose PlayerGaits::sample(float speed, float phase, double elapsed, glm::vec2 direction) const {
    if (!std::isfinite(speed) || !std::isfinite(phase) || !std::isfinite(elapsed) ||
        !std::isfinite(direction.x) || !std::isfinite(direction.y))
        throw std::invalid_argument("Invalid gait sample");
    phase = glm::fract(phase);
    direction = glm::clamp(direction, -1.f, 1.f);
    const float sideways = std::abs(direction.y);
    const float backward = std::max(-direction.x, 0.f);
    // Keep the cadence set by the feet. At the same speed a shuffle needs
    // less lift and arm drive than a forward run.
    const float drive = speed * (1.f - .38f * sideways - .25f * backward);
    const auto stride = forward(drive, phase, elapsed);
    if (speed <= 0 || direction.x >= .99999f) return stride;

    // The leg touching down behind the body goes with a forward arm. Crossfade
    // the upper body toward the opposite half-cycle, keeping the ankle tracks
    // tied to their original contacts throughout a reversal.
    const auto opposite = forward(drive, glm::fract(phase + .5f), elapsed);
    auto gait = blendGait(stride, opposite, .5f * (1.f - direction.x));
    gait.sway = stride.sway * glm::vec2(1.f - .5f * sideways, 1.f - .45f * sideways);
    // Lower into a shuffle and open both arms slightly on the wide step.
    const float shuffle = sideways * glm::smoothstep(.1f, 2.4f, speed);
    gait.sway.y -= .07f * shuffle;
    const float spread = shuffle * (.13f - .07f * direction.y * std::cos(glm::two_pi<float>() * phase));
    for (int i = 0; i < 2; ++i) {
        gait.sides[i].arm = glm::angleAxis(i ? -spread : spread, glm::vec3(0, 0, 1)) * gait.sides[i].arm;
        gait.sides[i].lift = stride.sides[i].lift * (1.f - .55f * sideways - .32f * backward);
        gait.sides[i].pitch = stride.sides[i].pitch * (.25f + .75f * std::max(0.f, direction.x));
    }

    // Redirect the source's forward lean.
    const auto up = gait.hips * gait.chest * glm::vec3(0, 1, 0);
    const float amount = glm::smoothstep(0.f, 1.5f, speed);
    const float pitch = -std::atan2(up.z, up.y) * (1.f - std::max(0.f, direction.x)) - .07f * backward;
    gait.lean(amount * glm::vec2(pitch, .095f * direction.y));
    return gait;
}
} // namespace viewer
