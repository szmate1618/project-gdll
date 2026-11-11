#include "crafted_swing.hpp"
#include "blunt_damage.hpp"
#include "inventory/item.hpp"
#include "inventory/item_config.hpp"
#include "sword_melee.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void near(double actual, double expected, const char* message) {
    require(std::abs(actual - expected) <= 2e-5 * std::max(1.0, std::abs(expected)), message);
}
viewer::Item prototype() {
    viewer::ItemInventoryConfig config;
    config.name = "Swing test"; config.type = "equipment"; config.width = config.height = 1;
    return viewer::Item("swing_test", config, {}, {});
}
viewer::ItemModelPart box() {
    viewer::ItemModelPart part;
    part.name = "box"; part.material = "wood"; part.size = {2, 1, 3};
    return part;
}
viewer::CraftedSwingProperties properties(viewer::ItemModelConfig model, viewer::ItemGrip grip = {}) {
    return viewer::craftedSwingProperties(prototype().withCrafting(std::move(model), {grip}));
}
viewer::ItemModelConfig fellingAxe() {
    viewer::ItemModelConfig model; model.massKg = 2.8f;
    auto part = box(); part.name = "handle"; part.massKg = .6f;
    part.center = {0, .46f, 0}; part.size = {.035f, .92f, .035f};
    model.parts.push_back(part);
    part.name = "head"; part.material = "steel"; part.massKg = 2.2f;
    part.center = {0, .92f, 0}; part.size = {.22f, .14f, .05f};
    model.parts.push_back(part);
    return model;
}
viewer::BluntImpact axeTipImpact(const viewer::ItemModelConfig& model) {
    const auto swing = properties(model);
    return viewer::bluntImpact(swing.inertiaKgM2, {0, 0, 1}, {0, .92f, 0},
        {-.92f * swing.maxAngularSpeed, 0, 0}, {-1, 0, 0});
}
void swordSpeedAnchor() {
    const auto sword = viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons", "sword");
    const auto direct = viewer::craftedSwingProperties(sword.inventory().model, {});
    near(direct.maxAngularSpeed, glm::radians(viewer::swordCutArcDegrees) / viewer::swordCutSeconds,
        "The catalog sword must retain the native sword's angular speed");
    near(direct.playbackRate, 1, "The catalog sword must anchor the ordinary playback rate");
    const auto saved = viewer::craftedSwingProperties(sword.withCrafting(sword.inventory().model, {viewer::ItemGrip{}}));
    near(saved.playbackRate, 1, "Saving the native grip must preserve the sword's playback rate");
    near(saved.inertiaKgM2, direct.inertiaKgM2,
        "Saved-grip and replicated-model paths must agree on sword inertia");
}
void fellingAxeDamagePeak() {
    const auto reference = fellingAxe();
    const auto peak = axeTipImpact(reference);
    require(peak.damage > 0 && peak.damage < 1,
        "The reference axe damage must remain measurable without health clamping hiding the optimum");
    // Preserve shape and balance while varying total mass. The sweep includes
    // 2.7 and 2.9 kg to check both sides of the 2.8 kg calibration point.
    for (int tenthsKg = 5; tenthsKg <= 80; ++tenthsKg) {
        if (tenthsKg == 28) continue;
        auto model = reference;
        model.massKg = tenthsKg / 10.f;
        const float scale = model.massKg / reference.massKg;
        for (auto& part : model.parts) part.massKg = *part.massKg * scale;
        const auto impact = axeTipImpact(model);
        require(impact.energyJoules < peak.energyJoules,
            "Lighter and heavier copies must transfer less collision energy than the reference felling axe");
        require(impact.damage < peak.damage,
            "The reference felling axe must maximize fallback damage across the mass sweep");
    }
    const auto endGrip = properties(reference);
    const auto chokedGrip = properties(reference, {{0, .2f, 0}, {1, 0, 0, 0}});
    require(chokedGrip.inertiaKgM2 < endGrip.inertiaKgM2 && chokedGrip.maxAngularSpeed > endGrip.maxAngularSpeed,
        "Moving the grip toward the axe head must reduce load and increase angular speed");
}
void analyticalBox() {
    viewer::ItemModelConfig model;
    model.massKg = 12; model.parts.push_back(box());
    const auto centered = properties(model);
    near(centered.inertiaKgM2, 5, "A solid box must include intrinsic inertia even with its center at the grip");
    require(glm::length(centered.centerOfMass) < 1e-6f, "A symmetric box must have a centered mass distribution");
    const auto shifted = properties(model, {{1, 0, 0}, {1, 0, 0, 0}});
    near(shifted.inertiaKgM2, 17, "Grip displacement must add the parallel-axis mass term");
    near(shifted.centerOfMass.x, -1, "Center of mass must be reported in grip-local metres");
    const auto quarterTurn = glm::angleAxis(glm::radians(90.f), glm::vec3(0, 1, 0));
    near(properties(model, {{0, 0, 0}, quarterTurn}).inertiaKgM2, 10,
        "Changing grip orientation must change the relevant rotation axis");
    model.parts.front().rotation = quarterTurn;
    near(properties(model).inertiaKgM2, 10, "Part orientation must rotate its intrinsic inertia");
    model.parts.front().center = {0, 0, 1};
    near(properties(model).inertiaKgM2, 10, "Distance along the swing axis must not add rotational load");
}
void taperedFrustum() {
    viewer::ItemModelConfig model;
    model.massKg = 19.f / 3;
    auto part = box(); part.shape = viewer::ItemModelShape::Frustum;
    part.size = {2, 2, 3}; part.topSize = {1, 1}; model.parts.push_back(part);
    const auto result = properties(model);
    // Independent integrals over t in [0,1]: width=2-t, depth=3-2t,
    // height=2t-1; volume=19/3, first Y moment=-5/3, second XY=437/120.
    near(result.centerOfMass.y, -5.0 / 19, "Taper must move the center of mass toward the wider footprint");
    near(result.inertiaKgM2, 437.0 / 120, "Frustum inertia must integrate both changing footprints and height");
    const auto movedGrip = properties(model, {{0, 1, 0}, {1, 0, 0, 0}});
    near(movedGrip.inertiaKgM2, 437.0 / 120 + 19.0 / 3 + 10.0 / 3,
        "A tapered part must shift inertia from its true centroid, not its bounds center");
    model.parts.front().topSize = {2, 3};
    const auto untapered = properties(model);
    model.parts.front().shape = viewer::ItemModelShape::Box;
    near(untapered.inertiaKgM2, properties(model).inertiaKgM2,
        "A frustum with equal footprints must agree with a box");
}
void materialsAndMass() {
    viewer::ItemModelConfig model; model.massKg = 2;
    auto part = box(); part.size = glm::vec3(.1f); part.center = {0, .2f, 0};
    model.parts.push_back(part);
    part.name = "head"; part.center.y = 1.2f; part.material = "steel"; model.parts.push_back(part);
    const auto headHeavy = properties(model);
    near(headHeavy.centerOfMass.y, (12 * 1.2 + .2) / 13,
        "Equal-volume steel and wood parts must not receive equal mass");
    near(headHeavy.inertiaKgM2, (2 * (.2 * .2 + .01 / 6) + 24 * (1.2 * 1.2 + .01 / 6)) / 13,
        "Per-part masses must preserve the authoritative object mass");
    std::swap(model.parts[0].material, model.parts[1].material);
    const auto gripHeavy = properties(model);
    require(headHeavy.inertiaKgM2 > gripHeavy.inertiaKgM2 && headHeavy.maxAngularSpeed < gripHeavy.maxAngularSpeed,
        "Moving dense material away from the grip must slow the swing at unchanged total weight");
    model.massKg *= 2;
    const auto heavier = properties(model);
    near(heavier.inertiaKgM2, gripHeavy.inertiaKgM2 * 2, "Doubling total mass must double inertia");
    require(heavier.maxAngularSpeed < gripHeavy.maxAngularSpeed, "A heavier copy must swing more slowly");
    model.parts[1].center.y += .5f;
    require(properties(model).maxAngularSpeed < heavier.maxAngularSpeed,
        "Increasing the lever arm must slow an otherwise identical object");
    model.parts[0].material = model.parts[1].material = "wood";
    const auto wood = properties(model);
    model.parts[0].material = model.parts[1].material = "unrecognized";
    near(properties(model).inertiaKgM2, wood.inertiaKgM2, "Unknown materials need a finite consistent fallback");
}
void frameInvariance() {
    viewer::ItemModelConfig model; model.massKg = 1.7f;
    auto part = box(); part.size = {.2f, .8f, .1f}; part.center = {.2f, .4f, -.1f};
    part.rotation = glm::angleAxis(.6f, glm::normalize(glm::vec3(1, 2, 3))); model.parts.push_back(part);
    part.name = "second"; part.material = "steel"; part.center = {-.3f, .7f, .2f}; model.parts.push_back(part);
    viewer::ItemGrip grip{{.1f, -.2f, .3f}, glm::angleAxis(.4f, glm::vec3(1, 0, 0))};
    const auto original = properties(model, grip);
    const auto rotation = glm::angleAxis(-.9f, glm::normalize(glm::vec3(3, -2, 1)));
    const glm::vec3 translation(.3f, -.2f, .5f);
    for (auto& entry : model.parts) {
        entry.center = translation + rotation * entry.center;
        entry.rotation = rotation * entry.rotation;
    }
    grip.position = translation + rotation * grip.position; grip.rotation = rotation * grip.rotation;
    const auto rebased = properties(model, grip);
    near(rebased.inertiaKgM2, original.inertiaKgM2, "Rebasing the whole model and grip must preserve inertia");
    near(rebased.maxAngularSpeed, original.maxAngularSpeed, "Swing speed must not depend on the author's coordinate frame");
    require(glm::distance(rebased.centerOfMass, original.centerOfMass) < 1e-5f,
        "Grip-local center of mass must survive a rigid model-frame change");
}
void authoredMasses() {
    viewer::ItemModelConfig model; model.massKg = 2;
    auto part = box(); part.size = glm::vec3(.1f); part.center = {0,.2f,0}; part.massKg = 1.8f;
    model.parts.push_back(part);
    part.name = "head"; part.material = "steel"; part.center.y = 1.2f; part.massKg = .2f;
    model.parts.push_back(part);
    const auto gripHeavy = properties(model);
    near(gripHeavy.centerOfMass.y, .3, "Authored weights must override material density estimates");
    near(gripHeavy.inertiaKgM2, .363333333, "Each authored component mass must contribute to inertia");
    std::swap(model.parts[0].massKg, model.parts[1].massKg);
    const auto headHeavy = properties(model);
    require(headHeavy.inertiaKgM2 > gripHeavy.inertiaKgM2 && headHeavy.maxAngularSpeed < gripHeavy.maxAngularSpeed,
        "An explicitly heavy head must slow the same object independently of material labels");
}
void limitsAndMissingData() {
    viewer::ItemModelConfig model; model.massKg = .001f;
    auto part = box(); part.size = glm::vec3(1e-6f); model.parts.push_back(part);
    const auto tiny = properties(model);
    require(std::isfinite(tiny.maxAngularSpeed) && tiny.maxAngularSpeed > 0 &&
        std::isfinite(tiny.playbackRate) && tiny.playbackRate > 0,
        "Negligible inertia must retain a finite bounded swing speed");
    model.parts.front().size = glm::vec3(1e-9f);
    near(properties(model).maxAngularSpeed, tiny.maxAngularSpeed,
        "Further reducing negligible inertia must converge to the unloaded speed");
    model.massKg = 250; model.parts.front().size = glm::vec3(4);
    const auto heavy = properties(model);
    require(heavy.maxAngularSpeed > 0 && heavy.playbackRate > 0,
        "A large valid object must remain finite without a speed floor");
    require(heavy.inertiaKgM2 * heavy.maxAngularSpeed > 8,
        "Heavy objects must not retain the former angular impulse ceiling");
    model.massKg *= 4;
    const float heavySpeedRatio = properties(model).maxAngularSpeed / heavy.maxAngularSpeed;
    require(heavySpeedRatio > .49f && heavySpeedRatio < .51f,
        "Quadrupling a very heavy object's mass must approximately halve its speed under a fixed work budget");
    bool rejected = false;
    try { (void)viewer::craftedSwingProperties(prototype()); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "Swing properties require a complete model and saved grip");
    rejected = false;
    try { (void)viewer::craftedSwingProperties(prototype().withModel(model)); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "An object without a grip must not silently use its model origin");
}
}

int main() {
    try {
        analyticalBox(); taperedFrustum(); materialsAndMass(); frameInvariance(); authoredMasses();
        swordSpeedAnchor(); fellingAxeDamagePeak(); limitsAndMissingData();
        std::cout << "Crafted swing inertia and angular speed checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
