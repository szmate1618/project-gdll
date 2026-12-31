#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace viewer {
enum class ItemModelShape { Box, Frustum };
using BladeEdge = std::array<glm::vec3, 2>;
inline constexpr std::size_t maxBladeEdgesPerPart = 4;

// Parts use local Y-up metres. Size is full width/height/depth; a frustum's
// bottom footprint uses size.x/z, and topSize is its full top width/depth.
struct ItemModelPart {
    std::string name;
    ItemModelShape shape = ItemModelShape::Box;
    std::string material;
    glm::vec3 center{0};
    glm::vec3 size{1};
    glm::vec3 color{1};
    glm::vec2 topSize{1};
    glm::quat rotation{1,0,0,0}; // Part-local orientation in the item frame.
    // Kilograms. Either every part specifies a mass summing to the model total,
    // or all omit it for legacy material/volume estimation.
    std::optional<float> massKg{};
    std::vector<std::string> tags{}; // Material/component identity and runtime state, such as soaked_gasoline.
    bool hasTag(std::string_view tag) const;
    bool isAbsorbent() const;
    // Metres from this part's centre, before its rotation. These move with
    // the part through assembly. Only swings use edges and only thrusts use the point.
    std::vector<BladeEdge> bladeEdges{};
    std::optional<glm::vec3> thrustPoint{};
};
void validateMeleeColliders(const ItemModelPart& part);

struct ItemModelVertex {
    glm::vec3 position{0}; // Model-local metres, sharing the primitive/grip frame.
    glm::vec3 normal{0,1,0};
    glm::vec3 color{1};
};

struct ItemModelConfig {
    // Kilograms per item/metre; an empty shell for liquid containers.
    float massKg = .3f;
    std::vector<ItemModelPart> parts; // Empty preserves the generic item model.
    // Optional flat triangle list, at most 4095 vertices. Replaces primitive
    // visuals; parts still define the physical collision geometry.
    std::vector<ItemModelVertex> mesh;
};
} // namespace viewer
