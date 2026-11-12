#pragma once

#include <glm/vec3.hpp>
#include <box3d/id.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace viewer {
class PhysicsWorld;
class PhysicsScene;
class PhysicsProp;
struct LiquidDropPose {
    std::uint64_t id = 0;
    glm::vec3 center{0};
    float radius = 0;
    std::string liquidId = "gasoline";
};
struct LiquidStain {
    glm::vec3 point{0}, normal{0,1,0};
    float radius = 0, opacity = .3f;
};
// Bounded, physical spherical parcels. Landing on an upward-facing static
// surface replaces a parcel with a fading stain, like the blood floor effect.
class LiquidEffects {
public:
    static constexpr std::size_t dropCapacity = 128, stainCapacity = 256;
    static constexpr float pourLitres = .05f, stainSeconds = 20;
    explicit LiquidEffects(std::shared_ptr<PhysicsWorld> world, bool replica = false);
    ~LiquidEffects();
    bool emit(glm::vec3 point, glm::vec3 velocity, float litres, float densityKgPerLitre,
        std::string_view liquidId = "gasoline");
    // Called outside Box3D queries. True consumes exactly one parcel.
    using Absorb = std::function<bool(const PhysicsProp&, b3ShapeId, std::string_view)>;
    void setAbsorber(Absorb absorb);
    void prepare(PhysicsScene& scene);
    std::vector<LiquidDropPose> drops() const;
    std::vector<LiquidStain> stains() const;
    void synchronize(std::vector<LiquidDropPose> drops, std::vector<LiquidStain> stains);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
