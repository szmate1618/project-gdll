#include "arena_session.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>
#include <cmath>
#include <iostream>

namespace multiplayer {
void ArenaSession::update(const std::vector<ArenaPlayer>& players) {
    if (players.empty() || progress_.finished) return;
    glm::vec3 center(0); std::size_t living=0;
    for (const auto& player : players) if (player.alive) { center+=player.feet; ++living; }
    if (!living) { progress_.finished=true; return; }
    center/=float(living);
    progress_.remaining=0;
    for (std::size_t id=0;id<progress_.wave;++id) {
        const auto& zombie=scene_.zombies.instances[waveFirst_ + id];
        if (!zombie.removed && !zombie.ragdoll) ++progress_.remaining;
    }
    if (progress_.remaining) return;
    // Corpses retain their stable IDs and physical rigs. Reserve fresh slots
    // for the next wave instead of removing and respawning the previous one.
    if (progress_.wave + 1 > arenaZombieCapacity - nextUnused_) { progress_.finished=true; return; }
    ++progress_.wave;
    waveFirst_ = nextUnused_;
    nextUnused_ += progress_.wave;
    const float z=progress_.wave==1 || center.z<=0 ? 10.f : -10.f;
    const float yaw=z>0?glm::pi<float>():0.f; // Zombie forward is +Z.
    // Symmetric, separated positions around the half-court centre. Every new
    // wave starts afresh; no random placement can put it behind a wall or in seats.
    const int columns=int(std::ceil(std::sqrt(float(progress_.wave))));
    const int rows=int((progress_.wave+std::uint32_t(columns)-1)/std::uint32_t(columns));
    const float spacing=std::min(.9f,16.f/float(columns));
    for (std::size_t id=0;id<progress_.wave;++id) {
        const int row=int(id)/columns, col=int(id)%columns;
        const int inRow=std::min(columns,int(progress_.wave)-row*columns);
        const glm::vec3 feet((float(col)-float(inRow-1)*.5f)*spacing,.01f,
                            z+(float(row)-float(rows-1)*.5f)*spacing);
        scene_.zombies.respawnZombie(waveFirst_ + id,glm::translate(glm::mat4(1),feet)*glm::rotate(glm::mat4(1),yaw,{0,1,0}));
    }
    progress_.remaining=progress_.wave;
    std::cout << "Arena wave " << progress_.wave << ": " << progress_.remaining << " zombies at half " << z << '\n';
}
} // namespace multiplayer
