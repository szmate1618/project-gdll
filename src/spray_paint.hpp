#pragma once

#include "inventory/spray_can.hpp"
#include "noise.hpp"
#include "bullet_holes.hpp"
#include <optional>
#include <vector>

namespace viewer {
class CollisionWorld;
class PlayerInventory;
class Item;
std::string sprayLabel(const Item& can);
class Weapons;

// Round-ended strokes, in world metres. Each record stands alone, including
// the first dot after the nozzle opens or crosses a gap.
struct PaintStroke {
    glm::vec3 from{}, to{}, normal{};
    float radius=0, opacity=0;
    std::uint8_t color=0;
};
constexpr float sprayReach=2.f;
constexpr float maxStrokeLength=.65f;
bool validPaintStroke(const PaintStroke& stroke);

struct PaintLayer {
    std::vector<PaintStroke> strokes;
    BulletHoles bullets;
    std::uint64_t generation=0;
    void clear() { strokes.clear(); bullets.clear(); ++generation; }
};

// Same read-only aim sampling on authority, standalone and local preview.
class SprayBrush {
public:
    std::optional<PaintStroke> sample(const CollisionWorld& world,glm::vec3 eye,glm::vec3 direction,
                                      std::uint8_t color,float seconds);
    void lift() { previous_.reset(); }
private:
    std::optional<PaintStroke> previous_;
};

class SprayEmitter {
public:
    // The owner supplies one simulation substep. Misses still consume paint.
    std::optional<NoiseEvent> update(Weapons& weapons,PlayerInventory& inventory,
        const CollisionWorld& world,PaintLayer& layer,glm::vec3 eye,glm::vec3 direction,float seconds);
    bool active() const { return active_; }
private:
    SprayBrush brush_;
    float noiseDelay_=0;
    bool active_=false;
};
} // namespace viewer
