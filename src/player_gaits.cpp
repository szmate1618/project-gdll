#include "player_gaits.hpp"

#include <json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace viewer {
namespace {
constexpr float walkSpeed = 1.15f;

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

PlayerGaitPose mirror(PlayerGaitPose pose) {
    // Reflect the rig across its YZ plane. Rotations around X keep their sign.
    const auto reflect = [](glm::quat q) { return glm::quat(q.w, q.x, -q.y, -q.z); };
    pose.sway.x = -pose.sway.x;
    pose.hips = reflect(pose.hips);
    pose.chest = reflect(pose.chest);
    pose.head = reflect(pose.head);
    std::swap(pose.sides[0], pose.sides[1]);
    for (auto& side : pose.sides) {
        side.arm = reflect(side.arm);
        side.forearm = reflect(side.forearm);
    }
    return pose;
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
        if (data.at("version") != 3) throw std::runtime_error("Unsupported gait library");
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
        sideStep_ = read("sideStep", true);
        shuffle_ = read("shuffle", true);
        backStep_ = read("backStep", true);
        backRun_ = read("backRun", true);
        pivot_ = read("pivot", false);
        takeoff_ = read("takeoff", false);
        air_ = read("air", false);
        landing_ = read("landing", false);
        motions_.build(*this);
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

bool PlayerGaits::applyPivot(PlayerGaitPose& gait, float seconds, bool rightSupport) const {
    if (!std::isfinite(seconds) || seconds < 0 || seconds >= pivot_.duration) return false;
    const float t = seconds / pivot_.duration;
    const float weight = .82f * glm::smoothstep(0.f, .38f, t) * (1 - glm::smoothstep(.48f, 1.f, t));
    auto turn = pivot_.once(seconds);
    if (rightSupport) turn = mirror(turn);
    for (int i = 0; i < 2; ++i) {
        turn.sides[i].lift = gait.sides[i].lift;
        turn.sides[i].pitch = gait.sides[i].pitch;
    }
    gait = blendGait(gait, turn, weight);
    return true;
}

PlayerGaitPose PlayerGaits::forward(float speed, float phase) const {
    // The controller's default 3 m/s travel is closer to the jog cycle.
    constexpr float jog = 3.f, run = 6.f;
    if (speed <= walkSpeed) return walk_.cycle(phase);
    if (speed < jog)
        return blendGait(walk_.cycle(phase), jog_.cycle(phase), glm::smoothstep(walkSpeed, jog, speed));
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
    // Opposite directions cancel briefly during a reversal. Reduce the
    // drive there instead of normalizing a near-zero vector into a full run.
    const float drive = speed * std::min(glm::length(direction), 1.f);
    const auto idle = [&] { return idle_.cycle(float(glm::fract(elapsed / idle_.duration))); };
    if (drive <= 0) return idle();
    const auto directional = [&](const Clip& slow, const Clip& fast, float at) {
        if (drive <= walkSpeed) return slow.cycle(at);
        if (drive >= 3.5f) return fast.cycle(at);
        return blendGait(slow.cycle(at), fast.cycle(at), glm::smoothstep(walkSpeed, 3.5f, drive));
    };
    const float lateral = std::abs(direction.y);
    const float side = glm::smoothstep(0.f, 1.f, lateral / (std::abs(direction.x) + lateral));
    PlayerGaitPose gait;
    if (side < 1)
        gait = direction.x >= 0 ? forward(drive, phase) : directional(backStep_, backRun_, phase);
    // Mirroring swaps the feet. Advance half a cycle so left touchdown
    // stays at phase zero. Blend in idle afterwards so it never mirrors.
    if (side > 0) {
        const auto strafe = direction.y > 0 ? mirror(directional(sideStep_, shuffle_, glm::fract(phase + .5f))) :
                                              directional(sideStep_, shuffle_, phase);
        gait = side == 1 ? strafe : blendGait(gait, strafe, side);
    }
    return drive < walkSpeed ? blendGait(idle(), gait, glm::smoothstep(0.f, walkSpeed, drive)) : gait;
}
} // namespace viewer
