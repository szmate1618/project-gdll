#pragma once

#include "player_injury.hpp"
#include <array>
#include <string>

namespace viewer::bodyDiagram {
inline constexpr int centerX = 290, halfWidth = 88, height = 434;

struct BodyRegion {
    InjuryBodyPart part;
    const char* name;
    int x, y, width, height;
    bool noteOnLeft;
};
// Front view in design dp, in the same row order as gui/health-body.svg.
// The player's right appears on the viewer's left.
inline constexpr std::array<BodyRegion, 29> body{{
    {InjuryBodyPart::Head, "Head", 268, 0, 44, 54, true},
    {InjuryBodyPart::Neck, "Neck", 270, 49, 40, 21, false},
    {InjuryBodyPart::RightShoulder, "Right shoulder", 233, 68, 29, 34, true},
    {InjuryBodyPart::LeftShoulder, "Left shoulder", 318, 68, 29, 34, false},
    {InjuryBodyPart::UpperTorso, "Upper torso", 250, 66, 80, 67, false},
    {InjuryBodyPart::RightUpperArm, "Right upper arm", 226, 99, 26, 45, true},
    {InjuryBodyPart::LeftUpperArm, "Left upper arm", 328, 99, 26, 45, false},
    {InjuryBodyPart::LowerTorso, "Lower torso", 258, 129, 64, 51, true},
    {InjuryBodyPart::RightElbow, "Right elbow", 224, 141, 19, 17, true},
    {InjuryBodyPart::LeftElbow, "Left elbow", 337, 141, 19, 17, false},
    {InjuryBodyPart::RightForearm, "Right forearm", 216, 154, 26, 49, true},
    {InjuryBodyPart::LeftForearm, "Left forearm", 338, 154, 26, 49, false},
    {InjuryBodyPart::Pelvis, "Pelvis", 256, 176, 68, 42, false},
    {InjuryBodyPart::RightWrist, "Right wrist", 213, 200, 15, 14, true},
    {InjuryBodyPart::LeftWrist, "Left wrist", 352, 200, 15, 14, false},
    {InjuryBodyPart::RightHip, "Right hip", 248, 182, 30, 40, true},
    {InjuryBodyPart::LeftHip, "Left hip", 302, 182, 30, 40, false},
    {InjuryBodyPart::RightHand, "Right hand", 202, 211, 25, 34, true},
    {InjuryBodyPart::LeftHand, "Left hand", 353, 211, 25, 34, false},
    {InjuryBodyPart::RightUpperLeg, "Right upper leg", 248, 217, 39, 82, true},
    {InjuryBodyPart::LeftUpperLeg, "Left upper leg", 293, 217, 39, 82, false},
    {InjuryBodyPart::RightKnee, "Right knee", 257, 300, 23, 22, true},
    {InjuryBodyPart::LeftKnee, "Left knee", 300, 300, 23, 22, false},
    {InjuryBodyPart::RightLowerLeg, "Right lower leg", 256, 321, 27, 76, true},
    {InjuryBodyPart::LeftLowerLeg, "Left lower leg", 297, 321, 27, 76, false},
    {InjuryBodyPart::RightAnkle, "Right ankle", 261, 398, 17, 15, true},
    {InjuryBodyPart::LeftAnkle, "Left ankle", 302, 398, 17, 15, false},
    {InjuryBodyPart::RightFoot, "Right foot", 248, 412, 31, 22, true},
    {InjuryBodyPart::LeftFoot, "Left foot", 301, 412, 31, 22, false}
}};
static_assert(body.size() == static_cast<std::size_t>(InjuryBodyPart::None));

// The 3x atlas keeps curved outlines smooth without a live SVG renderer.
inline std::string crop(std::size_t index) {
    const auto& part = body[index];
    return std::to_string(index % 5 * 360) + " " + std::to_string(index / 5 * 300) + " " +
        std::to_string(part.width * 3) + " " + std::to_string(part.height * 3);
}
} // namespace viewer::bodyDiagram
