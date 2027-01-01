#include "first_person_hands.hpp"
#include "axe_geometry.hpp"
#include "crafted_melee_geometry.hpp"
#include "weapons.hpp"

namespace viewer {
namespace {
using glm::vec3;
using Pose = ViewHand::Pose;
constexpr vec3 up{0,1,0}, back{0,0,1}, right{1,0,0};

vec3 point(const glm::mat4& frame, vec3 p) {
    return vec3(frame * glm::vec4(p,1));
}

ViewHand transformHand(ViewHand hand, const glm::mat4& frame) {
    hand.center = point(frame, hand.center);
    hand.axis = glm::normalize(glm::mat3(frame) * hand.axis);
    hand.back = glm::normalize(glm::mat3(frame) * hand.back);
    if (hand.trigger) hand.trigger = point(frame, *hand.trigger);
    return hand;
}

ViewHand contactHand(const PalmContact& contact, float side, const glm::mat4& toEye) {
    const auto frame = contact.orientation ? glm::mat3(toEye) * glm::mat3_cast(*contact.orientation) :
        glm::mat3(-right, up, -back);
    // The wrist trails palm -Y. Mirror the row of knuckles while keeping
    // both palms against the same surface.
    const auto pose = contact.radii.x == 0 ? Pose::Flat : contact.radii.x > .034f ? Pose::Cup : Pose::Wrap;
    return {point(toEye, contact.palm), side*frame[0], -frame[1], contact.radii, pose};
}

ViewHand handlingHand(const std::optional<PalmContact>& contact, float side, const glm::mat4& view) {
    const ViewHand rest{{side*.216f,-.187f,-.418f},{-side*.68f,.73f,0},{side*.32f,-.29f,1},{},Pose::Relaxed};
    if (!contact) return rest;
    const auto hand = contactHand(*contact, side, view);
    // A grip can be dragged behind the player. Don't sweep an arm across
    // the near plane or bring an off-screen object back into the camera.
    return hand.center.z > -.10f ? rest : hand;
}
} // namespace

HandContacts firearmContacts(std::size_t slot, const glm::mat4& modelToWorld, float pumpTravel) {
    if (slot >= 4) return {};
    const auto hands = weaponHands(slot, modelToWorld, pumpTravel);
    const auto palm = [](const ViewHand& grip, float side) {
        const auto across = side * grip.axis;
        const auto inward = glm::normalize(glm::cross(grip.back, across));
        const auto fingers = glm::cross(inward, across);
        // The rig controls the middle of the palm, not the shaft inside the fist.
        return PalmContact{grip.center - (.021f + grip.radii.x)*inward,
            glm::quat_cast(glm::mat3(across, fingers, inward))};
    };
    return {palm(*hands.left,-1), palm(*hands.right,1)};
}

ViewHands handlingHands(const HandContacts& contacts, const glm::mat4& view) {
    return {handlingHand(contacts.left,-1,view),handlingHand(contacts.right,1,view)};
}

ViewHands weaponHands(std::size_t slot, const glm::mat4& modelToEye, float pumpTravel, const Item* crafted,
                      const ChopGeometry* chop) {
    // Measured on the prepared weapon meshes. A stocked rifle has a sloping
    // wrist behind the trigger. Its support hand cups the fore-end from below.
    ViewHands hands;
    switch (slot) {
    case 0: // Pistol. The second hand overlaps the lower three fingers.
        hands.right = ViewHand{{0,-.052f,.070f},{0,1,-.30f},back,{.011f,.027f},Pose::Wrap,vec3(0,-.014f,.012f)};
        hands.left = ViewHand{{0,-.071f,.066f},{0,1,-.30f},back,{.016f,.040f},Pose::Wrap};
        break;
    case 1: // SMG, ahead of the magazine.
        hands.right = ViewHand{{-.010f,-.077f,.073f},{0,1,-.42f},back,{.011f,.025f},Pose::Wrap,vec3(-.011f,-.040f,.012f)};
        hands.left = ViewHand{{-.010f,.014f,-.186f},-back,-right,{.023f,.019f},Pose::Cup};
        break;
    case 2: // The pump translates along +Z in the shotgun vertex shader.
        hands.right = ViewHand{{0,-.071f,.232f},{0,.49f,-.87f},up,{.018f,.028f},Pose::Wrap,vec3(0,-.076f,.157f)};
        hands.left = ViewHand{{0,-.044f,-.322f+pumpTravel},-back,-right,{.026f,.030f},Pose::Cup};
        break;
    case 3:
        hands.right = ViewHand{{0,-.053f,.232f},{0,.52f,-.85f},up,{.022f,.032f},Pose::Wrap,vec3(0,-.054f,.160f)};
        hands.left = ViewHand{{0,-.005f,-.195f},-back,-right,{.027f,.022f},Pose::Cup};
        break;
    case 4: case 5: // HE body and bottle below the neck.
        hands.right = ViewHand{{0,slot == 4 ? -.008f : -.023f,0},up,back,{.045f,.045f},Pose::Round};
        break;
    case stakeSlot:
        hands.right = ViewHand{{0,0,.307f},-back,up,{.030f,.020f}};
        hands.left = ViewHand{{0,0,.038f},-back,-right,{.020f,.030f},Pose::Cup};
        break;
    case axeSlot: {
        const auto& grip = chop ? *chop : chopGeometry(defaultAxe());
        auto& hand = hands.right.emplace();
        hand.center = grip.handCenter;
        hand.axis = up;
        hand.back = -right;
        hand.radii = grip.handRadii;
        break;
    }
    case swordSlot:
        hands.right = ViewHand{{0,-.092f,0},up,back,{.023f,.020f}};
        break;
    case craftedSlot:
        if (crafted && !crafted->grips().empty()) {
            const auto& grips = crafted->grips();
            const auto toEye = modelToEye * craftedItemToGrip(*crafted);
            hands.right = contactHand(fittedItemGrip(*crafted, grips.front()), 1, toEye);
            if (isKnife(crafted) && grips.size() == 1) {
                auto& hand = *hands.right;
                // Rest the wrist behind the hunting knife's spine (-X). As
                // the tip turns forward, roll into the usual stabbing grip.
                const float roll = isHuntingKnife(crafted) ? glm::smoothstep(0.f,1.f,-hand.axis.z) : 1.f;
                hand.back = glm::normalize(glm::mat3(modelToEye) * glm::mix(-right,back,roll));
                hand.radii = glm::mix(hand.radii,glm::vec2(hand.radii.y,hand.radii.x),roll);
                hand.pose = Pose::Knife;
            }
            if (grips.size() > 1 && glm::distance(grips[0].position,grips[1].position) > .115f)
                hands.left = contactHand(fittedItemGrip(*crafted, grips[1]), -1, toEye);
        }
        return hands;
    default:
        if (!spraySlot(slot)) return {};
        hands.right = ViewHand{{0,.019f,0},up,back,{.033f,.033f},Pose::Wrap,vec3(0,.1f,0)};
        break;
    }
    if (hands.left) hands.left = transformHand(*hands.left,modelToEye);
    if (hands.right) hands.right = transformHand(*hands.right,modelToEye);
    return hands;
}
} // namespace viewer
