#include "crafted_melee_geometry.hpp"
#include "melee_grip.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <stdexcept>

namespace viewer {
glm::mat4 craftedItemToGrip(const Item& item) {
    if (item.grips().empty()) throw std::invalid_argument("Crafted melee item has no grip");
    return craftedItemToGrip(item.grips().front());
}
glm::mat4 craftedItemToGrip(const ItemGrip& grip) {
    return glm::mat4_cast(modelToMeleeRotation(grip))*glm::translate(glm::mat4(1),-grip.position);
}
std::vector<CraftedMeleePart> craftedMeleeParts(const Item& item) {
    if (item.grips().empty()) throw std::invalid_argument("Crafted melee item has no grip");
    return craftedMeleeParts(item.inventory().model, item.grips().front());
}
std::vector<CraftedMeleePart> craftedMeleeParts(const ItemModelConfig& model, const ItemGrip& grip) {
    const auto toGrip=craftedItemToGrip(grip);
    std::vector<CraftedMeleePart> result;
    result.reserve(model.parts.size());
    for (const auto& part:model.parts) {
        const auto half=part.size*.5f;
        const auto top=part.shape==ItemModelShape::Frustum ? part.topSize*.5f : glm::vec2(half.x,half.z);
        const auto frame=toGrip*glm::translate(glm::mat4(1),part.center)*glm::mat4_cast(part.rotation);
        const auto transform=[&](glm::vec3 point) { return glm::vec3(frame*glm::vec4(point,1)); };
        auto& collider=result.emplace_back();
        collider.solid={{
            {-half.x,-half.y,-half.z},{half.x,-half.y,-half.z},{half.x,-half.y,half.z},{-half.x,-half.y,half.z},
            {-top.x,half.y,-top.y},{top.x,half.y,-top.y},{top.x,half.y,top.y},{-top.x,half.y,top.y}}};
        for (auto& point:collider.solid) point=transform(point);
        for (const auto& edge:part.bladeEdges)
            collider.bladeEdges.push_back({transform(edge[0]),transform(edge[1])});
        if (part.thrustPoint) collider.thrustPoint=transform(*part.thrustPoint);
    }
    return result;
}
}
