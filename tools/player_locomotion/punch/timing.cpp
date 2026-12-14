#include "client/remote_locomotion.hpp"
#include "server/punch_history.hpp"
#include "client/player_playback.hpp"
#include "melee_combat.hpp"
#include "player_body.hpp"
#include "physics_world.hpp"
#include "weapons.hpp"
#include "interior_fixture.hpp"
#include <algorithm>
#include <deque>
#include <iostream>
#include <memory>
#include <vector>

using namespace viewer;
using namespace multiplayer;
using glm::vec3;
int main() {
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-30, 0, -30}, {-30, 0, 30}, {30, 0, 30}, {30, 0, -30}, "terrain");
    interior_fixture::bounds(model);
    CollisionWorld world(model);
    const vec3 eye(0, 1.702f, 0), look(0, 0, -1);
    auto physics = std::make_shared<PhysicsWorld>();
    PlayerBody body(physics, 1.7f);
    body.follow(eye, look, true);
    MeleeCombat melee(physics);
    std::vector<PlayerState> players(1);
    players[0].id = 2;
    players[0].slot = punchSlot;
    players[0].movement.grounded = true;
    players[0].movement.feet = {0, .002, 0};
    std::vector<PlayerBodyPose> reference;
    for (int tick = 0; tick < 121; tick++) {
        body.follow(eye, look, true);
        if ((tick == 18 || tick == 66) && !melee.punch(body, eye, look, world)) return 3;
        physics->step(1.f / 60, [&](float dt) { body.beforeStep(dt); }, [&](float) { body.afterStep(); });
        reference.push_back(body.pose());
    }
    // Downsample the same simulated motion at each possible offset.
    // Reinitializing playback at each reference tick isolates interpolation
    // error from buffering delay, clock adjustments and packet arrival jitter.
    for (int phase = 0; phase < 3; ++phase) {
        std::deque<Snapshot> samples;
        PunchHistory history;
        for (int tick = 0; tick < 121; ++tick) {
            history.record(tick, reference[tick]);
            if (tick % 3 != phase) continue;
            auto& s = samples.emplace_back();
            s.tick = tick;
            players[0].melee = reference[tick];
            players[0].punchSamples = history.samples(tick);
            s.players = players;
            const auto bytes = encode(s);
            s = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
        }
        for (int side : {1, 0}) {
            const int n = side == 1 ? 18 : 66;
            const auto slot = std::size_t(side ? PlayerBodyPart::rightFist : PlayerBodyPart::leftFist);
            playerRig::Side limb(side);
            RemoteLocomotion remote(VIEWER_PLAYER_GAITS);
            float maxMiss = 0, maxWire = 0, maxReach = 0;
            for (int tick = phase; tick <= n + 36; tick++) {
                std::deque<Snapshot> history;
                for (const auto& frame : samples)
                    if (int(frame.tick) >= tick - 8 && int(frame.tick) <= tick + 6) history.push_back(frame);
                PlayerPlayback interpolation;
                interpolation.sample(history, tick, tick / 60.);
                auto& view = interpolation.players();
                remote.update(view, 1, interpolation.seconds(), world);
                if (tick < n) continue;
                const auto* palette = remote.palette(2);
                if (view.size() != 1 || !palette || interpolation.seconds() != tick / 60.) return 4;
                const vec3 target(view[0].melee.parts[slot][3]);
                const vec3 visible((*palette)[limb.hand] * glm::vec4(limb.palm, 1));
                const vec3 raw(reference[tick].parts[slot][3]);
                maxMiss = std::max(maxMiss, glm::distance(target, visible));
                maxWire = std::max(maxWire, glm::distance(raw, target));
                maxReach = std::max(maxReach, -raw.z);
            }
            std::cout << "phase " << phase << " " << (side ? "R" : "L") << " peak rendered palm vs buffered centre "
                      << maxMiss << "m, 20Hz buffered centre vs 60Hz source " << maxWire
                      << "m, peak source travel from eye " << maxReach << "m\n";
            if (maxWire > .001f || maxMiss > .001f) return 5;
        }
    }
}
