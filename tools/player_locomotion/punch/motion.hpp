#pragma once

#include "player_rig.hpp"
#include <cmath>

namespace punch {
enum Kind { Straight, Arc, Rising };
inline float ease(float x, float a, float b) {
    return glm::smoothstep(a, b, x);
}

// Buttons and hands use 0 for left and 1 for right. Drag is measured in
// window coordinates with positive Y up. A press during recovery is spent.
struct Trial {
    double time = 0, start = -1;
    int mode = 1, active = 1, next = 1, button = -1;
    bool consumed = false, slow = false;
    Kind kind = Straight;
    glm::vec2 drag{}, trace{};
    double mouseX = 0, mouseY = 0;
    int lastButton = 0;
    float age() const { return float(time - start); }
    bool ready() const { return age() >= .5f; }
    void cancel() {
        button = -1;
        drag = {};
        start = -1;
        consumed = false;
    }
    void play(Kind k, int hand) {
        if (!ready() || consumed) return;
        active = hand;
        kind = k;
        next = 1 - hand;
        start = time;
        trace = drag;
        consumed = true;
        lastButton = button;
    }
    void press(int btn) {
        if (button >= 0 || (mode == 2 && btn == 1)) return;
        button = btn;
        drag = {};
        consumed = !ready();
        if (mode == 1 && btn == 0) play(Straight, next);
    }
    void move(glm::vec2 delta) {
        if (button < 0 || consumed) return;
        drag += delta;
        if (glm::length(drag) < 12) return;
        if (drag.y < -std::abs(drag.x)) {
            consumed = true;
            return;
        }
        bool up = drag.y > std::abs(drag.x);
        play(up ? Rising : Arc, mode == 3 ? button : up ? next : int(drag.x < 0));
    }
    void release(int btn) {
        if (btn != button) return;
        if (mode != 1 && !consumed) play(Straight, mode == 3 ? btn : next);
        button = -1;
    }
    void demo(int frame) {
        if (frame >= 1080) return;
        int idx = frame / 120;
        int local = frame % 120;
        const int scheme = idx / 3 + 1;
        if (scheme != mode) {
            cancel();
            mode = scheme;
        }
        static const int keys[] = {0, 1, 1, 0, 0, 0, 0, 1, 1};
        static const glm::vec2 gestures[] = {{}, {4, 0}, {0, 4}, {}, {-4, 0}, {0, 4}, {}, {}, {-4, 0}};
        if (local == 18) press(keys[idx]);
        if (local >= 19 && local <= 24) move(gestures[idx]);
        if (local == 30) release(keys[idx]);
    }
};

viewer::PlayerPalette poseFor(const viewer::PlayerLocomotionPose& base, const Trial& input);
} // namespace punch
