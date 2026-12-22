#include "player_grip.hpp"
#include "ground_items.hpp"
#include "item_model_geometry.hpp"
#include "player_interaction.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
std::optional<PlayerGrip> playerGrip(const PlayerInteraction& interaction, const BoxLayer& boxes,
                                     const GroundItems& items) {
    const auto grip = interaction.heldGrip();
    if (!grip) {
        if (const auto point = interaction.panelPoint())
            return PlayerGrip{PlayerGrip::Space::World, 0, *point};
        return {};
    }
    if (const auto box = boxes.indexOf(grip->prop))
        return PlayerGrip{PlayerGrip::Space::Box, *box, grip->localPoint};
    // Articulated panels share their parent item's ID but have a different
    // frame. Only a grip on the root can be reconstructed from that ID.
    if (const auto* item = items.find(grip->prop);
        item && items.prop(item->id) == grip->prop) {
        const auto& grips = item->item.grips();
        const auto point = grip->localPoint == glm::vec3(0) && !grips.empty() ?
                           grips.front().position : grip->localPoint;
        return PlayerGrip{PlayerGrip::Space::GroundItem, item->id, point};
    }
    return PlayerGrip{PlayerGrip::Space::World, 0, grip->prop.pointState(grip->localPoint).point};
}

namespace {
using glm::vec3;
constexpr float palmSpacing = .115f;

vec3 boxInward(const BoxPose& box, vec3 point) {
    const auto scale = glm::abs(point / box.halfExtents);
    int axis = scale.y > scale.x ? 1 : 0;
    if (scale.z > scale[axis]) axis = 2;
    vec3 inward(0);
    inward[axis] = point[axis] > 0 ? -1.f : 1.f;
    return inward;
}

PalmContact boxContact(const BoxPose& box, vec3 point, vec3 inward) {
    // Keep the fingers tangent to the face in the rotating box's frame.
    const auto along = std::abs(inward.y) > .95f ? vec3(0,0,-1) : vec3(0,1,0);
    const auto across = glm::normalize(glm::cross(along, inward));
    const auto rotation = glm::quat_cast(glm::mat3(across, glm::cross(inward, across), inward));
    return {box.center + box.rotation * point, box.rotation * rotation};
}

const ItemModelPart* closestPart(const ItemModelConfig& model, vec3 point) {
    const ItemModelPart* picked = nullptr;
    float closest = std::numeric_limits<float>::max();
    for (const auto& part : model.parts) {
        const auto half = part.size * .5f;
        const auto local = glm::conjugate(part.rotation) * (point - part.center);
        const auto distance = glm::length(local - glm::clamp(local, -half, half));
        if (distance >= closest) continue;
        closest = distance;
        picked = &part;
    }
    return picked;
}

HandContacts itemContacts(const GroundItemBody& root, vec3 point, bool fitFingers) {
    const auto& pose = root.pose;
    const auto& grips = root.item.grips();
    const auto world = [&](vec3 local) { return pose.center + pose.rotation * local; };
    HandContacts result{PalmContact{world(point), {}}, {}};
    // A click within a palm's width can use the authored orientation
    // without snapping the physical grab away from the point picked.
    const auto match = std::find_if(grips.begin(), grips.end(), [&](const ItemGrip& grip) {
        return glm::distance(grip.position, point) < .04f;
    });
    if (match == grips.end()) return result;
    const auto contact = [&](const ItemGrip& grip, vec3 selected) {
        // The full-body IK targets the actual palm surface. Curled first-person
        // fingers need the centre and cross section of the enclosed shaft.
        auto palm = fitFingers ? fittedItemGrip(root.item, grip) : PalmContact{selected, grip.rotation};
        palm.palm = world(palm.palm);
        palm.orientation = pose.rotation * grip.rotation;
        return palm;
    };
    result.left = contact(*match, point);
    if (match == grips.begin() && grips.size() >= 2 && glm::distance(grips[1].position, point) > palmSpacing)
        result.right = contact(grips[1], grips[1].position);
    return result;
}

// A small item can be enclosed by the fingers. Use its longest axis,
// keeping the grasp at the selected height when it is a long handle.
std::optional<PalmContact> wrapContact(const BoxPose& box, vec3 point, vec3 eye) {
    const auto half = box.halfExtents;
    int i = half.x > half.y ? 0 : 1;
    if (half.z > half[i]) i = 2;
    if (std::max(half[(i+1)%3],half[(i+2)%3]) > .052f) return {};
    vec3 shaft(0);
    shaft[i] = i == 2 ? -1.f : 1.f;
    auto back = glm::conjugate(box.rotation) * (eye-box.center);
    back[i] = 0;
    if (glm::length(back)<.001f) back[(i+1)%3] = 1;
    back = glm::normalize(back);
    const auto across = glm::cross(back,shaft);
    const auto rotation = box.rotation*glm::quat_cast(glm::mat3(-shaft,-back,-across));
    const auto radius = [&](vec3 axis) { return std::clamp(glm::dot(half,glm::abs(axis)),.006f,.049f); };
    const float limit = std::max(0.f,half[i]-.037f);
    const auto center = box.center + box.rotation * (shaft*std::clamp(glm::dot(point,shaft),-limit,limit));
    return PalmContact{center,rotation,{radius(across),radius(back)}};
}

BoxPose pickedPart(const GroundItemBody& root, vec3 point) {
    const auto& model = root.item.inventory().model;
    if (model.parts.empty()) return root.pose;
    const auto bounds = itemModelBounds(model);
    const auto origin = (bounds.minimum+bounds.maximum)*.5f;
    const auto* part = closestPart(model, point + origin);
    if (!part) return root.pose;
    return {0, root.pose.center + root.pose.rotation * (part->center-origin),
            part->size*.5f, root.pose.rotation * part->rotation};
}
} // namespace

PalmContact fittedItemGrip(const Item& item, const ItemGrip& grip) {
    PalmContact contact{grip.position, grip.rotation, glm::vec2(.019f)};
    const auto* part = closestPart(item.inventory().model, grip.position);
    if (!part) return contact;
    const auto palm = glm::mat3_cast(grip.rotation);
    const auto local = glm::transpose(glm::mat3_cast(part->rotation)) * palm;
    const auto half = part->size * .5f;
    const auto radius = [&](vec3 axis) { return glm::dot(half, glm::abs(axis)); };
    const auto radii = glm::vec2(radius(local[2]), radius(local[1]));
    const auto offset = part->center - grip.position;
    const auto lateral = offset - palm[0] * glm::dot(offset, palm[0]);
    // A saved surface grip on a large part stays at the contact point.
    if (std::max(radii.x, radii.y) > .052f || glm::length(lateral) > .06f) {
        contact.radii = {};
    } else {
        contact.palm += lateral;
        contact.radii = glm::clamp(radii, .006f, .049f);
    }
    return contact;
}

HandContacts propContacts(const PlayerGrip& grip, const BoxLayer* boxes, const GroundItems* items,
                          vec3 shoulders, vec3 right) {
    // Left is the physical grab. Resolve against the live object even when
    // its presentation clock runs ahead of the buffered player sample.
    if (grip.space == PlayerGrip::Space::World) return {PalmContact{grip.point, {}}, {}};
    if (grip.space == PlayerGrip::Space::GroundItem) {
        if (items) {
            if (const auto root = items->rootBody(grip.id))
                return itemContacts(*root, grip.point, false);
        }
        return {};
    }
    if (!boxes || grip.id >= boxes->count() || !boxes->active(grip.id)) return {};
    const auto box = boxes->pose(grip.id);
    const auto inverse = glm::inverse(box.rotation);
    auto point = grip.point;
    if (point == vec3(0)) {
        // A centre constraint has no surface point. Intersect the ray
        // toward the body with the near face instead of burying the palm.
        const auto local = inverse * (shoulders - .19f * right - box.center);
        const auto scale = glm::abs(local / box.halfExtents);
        const float extent = std::max({scale.x, scale.y, scale.z});
        if (extent > 1.f) point = local / extent;
    }
    HandContacts result{boxContact(box, point, boxInward(box, point)), {}};
    // Use the nearest point on the visible box for the supporting hand,
    // leaving small objects in one hand when the palms would overlap.
    const auto local = inverse * (shoulders + .19f * right - box.center);
    const auto support = glm::clamp(local, -box.halfExtents, box.halfExtents);
    // At an edge, use the approach direction to turn the palm gradually
    // between adjacent faces. Either face alone would give a 90 degree pop.
    if (glm::distance(support, local) > .0001f && glm::distance(support, point) > palmSpacing)
        result.right = boxContact(box, support, glm::normalize(support - local));
    return result;
}

HandContacts handlingContacts(const std::optional<PlayerGrip>& grip, const Camera& camera,
                              const BoxLayer& boxes, const GroundItems& items) {
    if (!grip) return {};
    if (grip->space == PlayerGrip::Space::GroundItem) {
        const auto root = items.rootBody(grip->id);
        if (!root) return {};
        auto hands = itemContacts(*root,grip->point,true);
        if (hands.left->orientation) return hands;
        const auto part = pickedPart(*root,grip->point);
        auto local = glm::conjugate(part.rotation)*(hands.left->palm-part.center);
        if (const auto wrap = wrapContact(part,local,camera.position())) return {*wrap,{}};
        if (grip->point == vec3(0)) {
            const auto eye = glm::conjugate(part.rotation)*(camera.position()-part.center);
            local = glm::clamp(eye,-part.halfExtents,part.halfExtents);
        }
        return {boxContact(part,local,boxInward(part,local)),{}};
    }
    if (grip->space == PlayerGrip::Space::Box && grip->id < boxes.count() && boxes.active(grip->id)) {
        if (const auto wrap = wrapContact(boxes.pose(grip->id),grip->point,camera.position()))
            return {*wrap,{}};
    }
    const auto right = glm::transpose(glm::mat3(camera.view()))[0];
    return propContacts(*grip, &boxes, &items, camera.position()-vec3(0,.26f,0), right);
}
} // namespace viewer
