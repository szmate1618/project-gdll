#include "player_gaits.hpp"

#include <json.hpp>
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

PlayerGaitPose blend(const PlayerGaitPose& a, const PlayerGaitPose& b, float t) {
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
} // namespace

PlayerGaits::PlayerGaits(const std::filesystem::path& path) {
    try {
        std::ifstream input(path);
        if (!input) throw std::runtime_error("Cannot open gait library");
        const auto data = nlohmann::json::parse(input);
        if (data.at("version") != 1) throw std::runtime_error("Unsupported gait library");
        auto read = [&](const char* name, bool moving) {
            const auto& item = data.at(name);
            Clip clip;
            clip.duration = item.at("duration").get<float>();
            const auto& keys = item.at("keys");
            if (!keys.is_array() || keys.size() < 2 || keys.size() > 3600 ||
                !std::isfinite(clip.duration) || clip.duration <= 0)
                throw std::runtime_error("Invalid gait cycle");
            const auto& strike = item.at("rightStrike");
            if (moving && strike.is_number_unsigned() && strike > 0 && strike < keys.size())
                clip.rightStrike = strike.get<std::size_t>();
            else if (moving || !strike.is_null())
                throw std::runtime_error(std::string("Invalid contact marker for ") + name);
            clip.keys.reserve(keys.size());
            for (const auto& key : keys) clip.keys.push_back(readKey(key));
            return clip;
        };
        idle_ = read("idle", false);
        walk_ = read("walk", true);
        jog_ = read("jog", true);
        run_ = read("run", true);
    } catch (const std::exception& e) {
        throw std::runtime_error(path.string() + ": " + e.what());
    }
}

PlayerGaitPose PlayerGaits::Clip::sample(float phase) const {
    // Map each half of a stride separately for asymmetrical clips.
    const float count = static_cast<float>(keys.size());
    const float right = rightStrike ? float(rightStrike) : count * .5f;
    const float frame = phase < .5f ? 2 * phase * right : right + (2 * phase - 1) * (count - right);
    const auto index = static_cast<std::size_t>(frame);
    return blend(keys[index % keys.size()], keys[(index + 1) % keys.size()], frame - index);
}

PlayerGaitPose PlayerGaits::sample(float speed, float phase, double elapsed) const {
    if (!std::isfinite(speed) || !std::isfinite(phase) || !std::isfinite(elapsed))
        throw std::invalid_argument("Invalid gait sample");
    phase = glm::fract(phase);
    // The controller's default 3 m/s travel is closer to the jog cycle.
    constexpr float walk = 1.15f, jog = 3.f, run = 6.f;
    if (speed < walk) {
        const auto idle = idle_.sample(float(glm::fract(elapsed / idle_.duration)));
        if (speed <= 0) return idle;
        return blend(idle, walk_.sample(phase), glm::smoothstep(0.f, walk, speed));
    }
    if (speed < jog)
        return blend(walk_.sample(phase), jog_.sample(phase), glm::smoothstep(walk, jog, speed));
    if (speed >= run) return run_.sample(phase);
    return blend(jog_.sample(phase), run_.sample(phase), glm::smoothstep(jog, run, speed));
}
} // namespace viewer
