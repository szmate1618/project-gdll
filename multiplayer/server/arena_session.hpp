#pragma once
#include "arena.hpp"

namespace multiplayer {
struct ArenaPlayer { glm::vec3 feet; bool alive; };
class ArenaSession {
public:
    explicit ArenaSession(Scene& scene) : scene_(scene) {}
    void update(const std::vector<ArenaPlayer>& players);
    const ArenaProgress& progress() const { return progress_; }
private:
    Scene& scene_;
    ArenaProgress progress_;
    std::size_t waveFirst_ = 0, nextUnused_ = 0;
};
} // namespace multiplayer
