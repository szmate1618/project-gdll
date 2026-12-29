#pragma once

#include <glm/vec3.hpp>

namespace viewer {
class Item;
struct ItemGrip;
struct ItemModelConfig;

struct CraftedSwingProperties {
    float massKg = 0;
    glm::vec3 centerOfMass{0}; // Metres in the melee frame (+Y along the weapon).
    float inertiaKgM2 = 0; // About melee-local +Z, the directional cut's axis.
    float maxAngularSpeed = 0; // Radians/second during the cut at default muscle mass.
    float playbackRate = 1; // Equipment only. Weapons applies the wielder's speed multiplier.
};

// Uses authored component masses, or distributes legacy total mass by volume
// and approximate material density. Includes each primitive's size, taper, rotation and offset
// from the first saved palm grip, converted to the equipped melee frame.
// Requires a complete model with a saved grip.
// Speed matches the native sword at its catalog inertia. Effective arm inertia
// puts peak square-on collision energy at the 2.8 kg reference axe described in
// docs/CRAFTED_SWINGS.md; both anchors are gameplay tuning, not a human study fit.
CraftedSwingProperties craftedSwingProperties(const Item& item);
// For validated replicated models, without restoring/copying their visual mesh.
CraftedSwingProperties craftedSwingProperties(const ItemModelConfig& model, const ItemGrip& grip);
} // namespace viewer
