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

// Both pivots and matched transitions leave swing timing to the stride.
void blendBody(PlayerGaitPose& gait, const PlayerGaitPose& pose, bool mirrored, float weight) {
    auto result = blendGait(gait, mirrored ? mirror(pose) : pose, weight);
    for (int i = 0; i < 2; ++i) {
        result.sides[i].lift = gait.sides[i].lift;
        result.sides[i].pitch = gait.sides[i].pitch;
    }
    gait = result;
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
        const auto& version = data.at("version");
        if (!version.is_number_unsigned() || version < 3 || version > 6)
            throw std::runtime_error("Unsupported gait library");
        auto read = [&](const char* name, bool hasStride, bool transition = false) {
            const auto& item = (transition ? data.at("transitions") : data).at(name);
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
        if (version >= 6) {
            crouchIdle_ = read("crouchIdle", true);
            crouchWalk_ = read("crouchWalk", true);
            crouchBack_ = read("crouchBack", true);
            crouchSide_ = read("crouchSide", true);
            proneIdle_ = read("proneIdle", true);
            crawl_ = read("crawl", true);
        }
        if (version >= 5) {
            for (auto& turn : turns_) {
                const auto name = "turn" + std::to_string(turn.degrees);
                turn.motion = read(name.c_str(), false);
                // Every pair starts and ends with both feet down. Each
                // swing has an intermediate weight transfer key.
                if (turn.motion.keys.size() % 4 != 1 || turn.motion.keys.size() < 5)
                    throw std::runtime_error("Invalid turn contacts for " + name);
            }
        }
        if (version != 3) {
            constexpr const char* names[] = {
                "start", "sideStart", "stop", "sprintStop", "sideStop", "cut", "sprintCut",
                "diagonalStart", "backDiagonalStart", "diagonalStop", "diagonalSprintStop", "backDiagonalStop",
                "backDiagonalSprintStop", "diagonalCut", "diagonalSprintCut", "crossCut", "sprintCrossCut"
            };
            static_assert(std::size(names) == std::size_t(PlayerTransition::Kind::none));
            const auto count = version >= 6 ? transitions_.size() : std::size_t(PlayerTransition::Kind::diagonalStart);
            for (std::size_t i = 0; i < count; ++i) {
                auto& track = transitions_[i];
                track.motion = read(names[i], false, true);
                const auto& path = data.at("transitions").at(names[i]).at("path");
                if (!path.is_array() || path.size() != track.motion.keys.size())
                    throw std::runtime_error(std::string("Invalid transition path for ") + names[i]);
                for (const auto& row : path) {
                    if (!row.is_array() || row.size() != 3 || !row[2].is_number_unsigned() || row[2] > 3)
                        throw std::runtime_error("Invalid transition marker");
                    const glm::vec2 v{row[0].get<float>(), row[1].get<float>()};
                    if (!std::isfinite(v.x) || !std::isfinite(v.y))
                        throw std::runtime_error("Invalid transition velocity");
                    track.path.push_back({v, row[2].get<unsigned>()});
                }
            }
        }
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

PlayerTransition PlayerGaits::selectTransition(glm::vec2 incoming, glm::vec2 velocity,
                                               PlayerStepContacts contacts, float dt) const {
    using Kind = PlayerTransition::Kind;
    PlayerTransition choice;
    // Brief changes can finish between two stride searches. Check the
    // authored entries on the first solved change in travel instead.
    const auto delta = velocity - incoming;
    const float changeSpeed = glm::length(delta);
    // Buffered movement changes slope at snapshot boundaries. Bound
    // acceleration for the prediction, but reject position corrections.
    if (changeSpeed < 4.f * dt || changeSpeed > std::max(1.25f, 24.f * dt)) return {};
    const float strength = std::min(changeSpeed / dt, 20.f);
    const auto acceleration = delta * (strength / changeSpeed);
    float best = 1.6f;
    for (std::size_t i = 0; i < transitions_.size(); ++i) {
        // Straight to diagonal and straight to lateral are indistinguishable
        // on the first braking tick. Resolve the exit during the shared entry.
        if (Kind(i) == Kind::diagonalCut || Kind(i) == Kind::diagonalSprintCut) continue;
        if (PlayerTransition::isStart(Kind(i)) != contacts.opening) continue;
        const auto& path = transitions_[i].path;
        if (path.empty()) continue; // Older libraries contain only cycles and a pivot.
        const float step = transitions_[i].motion.duration / (path.size() - 1);
        const auto change = path[1].velocity - path[0].velocity;
        if (glm::length(change) < .01f) continue;
        for (bool mirrored : {false, true}) {
            const glm::vec2 reflect(1, mirrored ? -1 : 1);
            const auto a = acceleration * reflect;
            if (glm::dot(a, glm::normalize(change)) < .9f * strength) continue;
            const auto entry = incoming * reflect;
            // Compare velocity at entry and one key ahead. Prefer the
            // planted side, even when both directions have the same path.
            const auto feet = contacts.supportMask(mirrored);
            float cost = glm::distance(entry, path[0].velocity) +
                         .5f * glm::distance(entry + step * a, path[1].velocity);
            if (feet && !(feet & path[0].support & path[1].support)) cost += .35f;
            if (cost >= best) continue;
            best = cost;
            choice = {Kind(i), mirrored};
        }
    }
    return choice;
}

void PlayerGaits::applyTransition(PlayerGaitPose& gait, PlayerTransition& playback, glm::vec2 incoming,
                                  glm::vec2 velocity, PlayerStepContacts contacts, float dt) const {
    using Kind = PlayerTransition::Kind;
    if (!std::isfinite(dt) || dt <= 0) return;
    if (playback.kind == Kind::none) {
        playback = selectTransition(incoming, velocity, contacts, dt);
        if (playback.kind == Kind::none) return;
    }
    if (playback.kind == Kind::cut || playback.kind == Kind::sprintCut) {
        // A diagonal exit retains forward speed as lateral speed builds.
        // Keep the original phase and support when the two paths diverge.
        const auto exit = playback.kind == Kind::cut ? Kind::diagonalCut : Kind::diagonalSprintCut;
        const auto& path = transitions_[std::size_t(exit)].path;
        const float lateralGain = (velocity.y - incoming.y) * (playback.mirrored ? -1.f : 1.f);
        if (!path.empty() && lateralGain > 3.f * dt && std::abs(velocity.x - incoming.x) < 3.f * dt &&
            std::abs(velocity.x - path.back().velocity.x) < .35f)
            playback.kind = exit;
    }
    const auto& track = transitions_.at(std::size_t(playback.kind));
    playback.age += dt;
    const float duration = track.motion.duration;
    if (playback.age >= duration) {
        playback = {};
        return;
    }
    // Let a tap or an interrupted cut release early without restarting
    // the same clip. The original controller path always wins.
    const float frame = playback.age / duration * (track.path.size() - 1);
    const auto key = std::min(std::size_t(frame), track.path.size() - 2);
    const auto& a = track.path[key];
    const auto& b = track.path[key + 1];
    auto expected = glm::mix(a.velocity, b.velocity, frame - key);
    if (playback.mirrored) expected.y = -expected.y;
    // A real foot can land earlier than its marker. Ease off the authored
    // weight shift when the opposite foot is carrying the player.
    const auto feet = contacts.supportMask(playback.mirrored);
    const auto load = [feet](unsigned mask) { return !feet || !mask || (mask & feet) ? 1.f : .55f; };
    float agreement = 1.f - glm::smoothstep(.65f, 1.65f, glm::distance(velocity, expected));
    agreement *= glm::mix(load(a.support), load(b.support), frame - key);
    if (PlayerTransition::isStart(playback.kind))
        agreement *= glm::smoothstep(.25f, 1.5f, glm::length(velocity));
    const float opening = glm::smoothstep(0.f, .12f, playback.age);
    const float closing = glm::smoothstep(0.f, .16f, duration - playback.age);
    const float target = .72f * opening * closing * agreement;
    playback.weight += std::clamp(target - playback.weight, -8.f * dt, 8.f * dt);
    if (playback.weight <= 0) {
        playback = {};
        return;
    }
    blendBody(gait, track.motion.once(playback.age), playback.mirrored, playback.weight);
}

PlayerTurn PlayerGaits::matchTurn(float degrees, float degreesPerSecond) const {
    // Predict only the next pair of steps. A snapped camera supplies
    // the whole angle already and must not be extrapolated.
    const float lead = std::abs(degreesPerSecond) < 400.f ? .10f * degreesPerSecond : 0.f;
    const float goal = std::min(180.f, std::abs(degrees) + (lead * degrees > 0 ? std::abs(lead) : 0.f));
    PlayerTurn choice;
    float best = 181.f;
    for (const auto& clip : turns_) {
        if (clip.motion.keys.empty()) continue; // Procedural steps for older libraries.
        const float error = std::abs(goal - clip.degrees);
        if (error > best) continue;
        best = error;
        const int steps = int(clip.motion.keys.size() - 1) / 2;
        choice = {degrees < 0 ? -clip.degrees : clip.degrees, steps, 0, clip.motion.duration / steps};
    }
    return choice;
}

void PlayerGaits::applyTurn(PlayerGaitPose& gait, const PlayerTurn& turn, float swingProgress) const {
    for (const auto& clip : turns_) {
        if (clip.degrees != std::abs(turn.degrees) || turn.step == 0) continue;
        const float time = (turn.step - 1 + swingProgress) * turn.stepTime;
        const auto key = clip.motion.once(time);
        const float fade = std::min(time, clip.motion.duration - time) / turn.stepTime;
        gait = blendGait(gait, turn.degrees < 0 ? mirror(key) : key, .87f * glm::smoothstep(0.f, .6f, fade));
        break;
    }
}

bool PlayerGaits::applyPivot(PlayerGaitPose& gait, float seconds, bool rightSupport) const {
    if (!std::isfinite(seconds) || seconds < 0 || seconds >= pivot_.duration) return false;
    const float t = seconds / pivot_.duration;
    const float weight = .82f * glm::smoothstep(0.f, .38f, t) * (1 - glm::smoothstep(.48f, 1.f, t));
    blendBody(gait, pivot_.once(seconds), rightSupport, weight);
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

PlayerGaitPose PlayerGaits::prone(float phase, double elapsed, float drive) const {
    if (!hasPostures() || !std::isfinite(phase) || !std::isfinite(elapsed) || !std::isfinite(drive))
        throw std::invalid_argument("Invalid prone sample");
    const auto rest = proneIdle_.cycle(float(glm::fract(elapsed / proneIdle_.duration)));
    return blendGait(rest, crawl_.cycle(glm::fract(phase)), std::clamp(drive, 0.f, 1.f));
}

PlayerGaitPose PlayerGaits::sample(float speed, float phase, double elapsed, glm::vec2 direction, float crouch) const {
    if (!std::isfinite(speed) || !std::isfinite(phase) || !std::isfinite(elapsed) || !std::isfinite(crouch) ||
        !std::isfinite(direction.x) || !std::isfinite(direction.y))
        throw std::invalid_argument("Invalid gait sample");
    phase = glm::fract(phase);
    direction = glm::clamp(direction, -1.f, 1.f);
    // Opposite directions cancel briefly during a reversal. Reduce the
    // drive there instead of normalizing a near-zero vector into a full run.
    const float drive = speed * std::min(glm::length(direction), 1.f);
    const float lateral = std::abs(direction.y);
    const float side = drive > 0 ? glm::smoothstep(0.f, 1.f, lateral / (std::abs(direction.x) + lateral)) : 0;
    // Mirroring swaps the feet. Advance half a cycle so left touchdown
    // stays at phase zero. Blend in idle afterwards so it never mirrors.
    const float sidePhase = direction.y > 0 ? glm::fract(phase + .5f) : phase;
    const auto directional = [&](const Clip& slow, const Clip& fast, float at) {
        if (drive <= walkSpeed) return slow.cycle(at);
        if (drive >= 3.5f) return fast.cycle(at);
        return blendGait(slow.cycle(at), fast.cycle(at), glm::smoothstep(walkSpeed, 3.5f, drive));
    };
    const auto stance = [&](bool low) {
        const auto& rest = low ? crouchIdle_ : idle_;
        const auto idle = [&] { return rest.cycle(float(glm::fract(elapsed / rest.duration))); };
        if (drive <= 0) return idle();
        PlayerGaitPose gait;
        if (side < 1) {
            if (low) gait = (direction.x >= 0 ? crouchWalk_ : crouchBack_).cycle(phase);
            else gait = direction.x >= 0 ? forward(drive, phase) : directional(backStep_, backRun_, phase);
        }
        if (side > 0) {
            auto strafe = low ? crouchSide_.cycle(sidePhase) : directional(sideStep_, shuffle_, sidePhase);
            if (direction.y > 0) strafe = mirror(strafe);
            gait = side == 1 ? strafe : blendGait(gait, strafe, side);
        }
        const float fullSpeed = low ? .8f : walkSpeed;
        return drive < fullSpeed ? blendGait(idle(), gait, glm::smoothstep(0.f, fullSpeed, drive)) : gait;
    };
    if (crouch <= 0 || !hasPostures()) return stance(false);
    return crouch >= 1 ? stance(true) : blendGait(stance(false), stance(true), crouch);
}
} // namespace viewer
