#include "axe_combat.hpp"
#include "melee_grip.hpp"
#include "axe_geometry.hpp"
#include "crafted_combat.hpp"
#include "sword_combat.hpp"
#include "collision_world.hpp"
#include "dog_layer.hpp"
#include "inventory/item.hpp"
#include "sword_fixture.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
enum class Weapon { Sword, Axe, Crafted };
struct Cut {
    Weapon weapon;
    viewer::Camera camera;
    viewer::SwordMelee swing;
    viewer::SwordCombat sword;
    viewer::AxeCombat axe;
    viewer::CraftedCombat crafted;
    viewer::Item item;
    explicit Cut(Weapon selected, float rate = 1) : weapon(selected), item(tool()) {
        camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
        swing.setPlaybackRate(rate);
        start(1);
    }
    static viewer::Item tool() {
        viewer::ItemInventoryConfig inventory;
        inventory.name = "Overlap test tool"; inventory.type = "equipment";
        inventory.width = inventory.height = 1;
        inventory.meleeDamage = .2f;
        viewer::ItemModelConfig model;
        viewer::ItemModelPart part;
        part.name = "stick"; part.material = "wood";
        part.center = {0, .45f, 0}; part.size = {.08f, .9f, .08f};
        model.parts.push_back(part);
        return viewer::Item("overlap_tool", inventory, {}, {}).withCrafting(model, {viewer::modelYMeleeGrip()});
    }
    void start(double seconds) {
        swing.trigger(false); swing.trigger(true); swing.drag({-40, 0});
        require(swing.update(seconds), "Overlap test swing must start");
    }
    glm::vec3 point(float elapsed, bool edge = false) const {
        const auto frame = glm::inverse(camera.view()) * viewer::swordTransform({{-1, 0}, elapsed});
        return glm::vec3(frame * glm::vec4(edge ? viewer::axeEdgeX : 0,
            weapon == Weapon::Axe ? .86f : .5f, 0, 1));
    }
    double time(float elapsed) const { return swing.startedAt() + elapsed / swing.playbackRate(); }
    void update(float elapsed, const viewer::CollisionWorld& world,
                viewer::ZombieLayer* zombies, viewer::DogLayer* dogs = nullptr) {
        const double seconds = time(elapsed);
        switch (weapon) {
        case Weapon::Sword: sword.update(swing, camera, seconds, seconds, world, zombies, dogs); break;
        case Weapon::Axe: axe.update(swing, camera, seconds, seconds, world, zombies, dogs); break;
        case Weapon::Crafted: crafted.update(swing, item, camera, seconds, seconds, world, zombies, dogs); break;
        }
    }
    std::uint64_t hits() const { return sword.hitEvents() + axe.hitEvents() + crafted.hitEvents(); }
};
void move(viewer::ZombieLayer& zombies, std::size_t id, glm::vec3 center) {
    auto& instance = zombies.instances[id];
    instance.restRoot = instance.restTransform = instance.transform =
        glm::translate(glm::mat4(1), center - glm::vec3(0, .9f, 0));
    zombies.rebuildSpatialIndex();
}
viewer::ZombieLayer bodies(glm::vec3 center) {
    viewer::ZombieLayer zombies;
    auto& asset = zombies.assets.emplace_back();
    asset.model.boundsMin = {-.12f, 0, -.12f}; asset.model.boundsMax = {.12f, 1.8f, .12f};
    zombies.instances.resize(1);
    move(zombies, 0, center);
    return zombies;
}
void enemies(Weapon weapon, float rate, bool coarse) {
    Cut cut(weapon, rate);
    const viewer::CollisionWorld world(viewer::Model{});
    auto zombies = bodies(cut.point(viewer::swordWindupSeconds));
    const auto middle = cut.point(viewer::swordWindupSeconds + viewer::swordCutSeconds * .5f);
    cut.update(.04f, world, &zombies); // Windup must not capture exclusions yet.
    cut.update(.10f, world, &zombies);
    require(!zombies.damage().injury(0) && cut.hits() == 0 && cut.swing.pose(cut.time(.1f)).stoppedElapsed < 0,
        "An initially overlapping zombie must not damage, stop, or publish a hit");
    // Re-enter this same swing at its midpoint; the actor remains excluded.
    move(zombies, 0, middle);
    if (coarse) cut.update(.7f, world, &zombies);
    else for (int step = 13; step <= 60; ++step) cut.update(step / 120.f, world, &zombies);
    require(!zombies.damage().injury(0) && !zombies.instances[0].ragdoll && cut.hits() == 0 &&
            cut.swing.pose(cut.time(.3f)).stoppedElapsed < 0,
        "An initially overlapping enemy must remain harmless after separation and re-entry");
    cut.start(4);
    cut.update(.7f, world, &zombies);
    require(zombies.damage().injury(0) && cut.hits() == 1,
        "The next swing must clear its exclusions and hit a previously excluded enemy normally");

    Cut through(weapon, rate);
    auto targets = bodies(through.point(viewer::swordWindupSeconds));
    targets.instances.emplace_back(); move(targets, 1, middle);
    through.update(.7f, world, &targets);
    require(!targets.damage().injury(0) && targets.damage().injury(1) && through.hits() == 1,
        "Ignoring an initial overlap must allow a later hit on a different enemy");

    Cut emptyStart(weapon, rate);
    auto arriving = bodies({100, 1, 100});
    emptyStart.update(.10f, world, &arriving);
    move(arriving, 0, middle);
    emptyStart.update(.7f, world, &arriving);
    require(arriving.damage().injury(0) && emptyStart.hits() == 1,
        "An empty start must not defer the overlap snapshot and exclude an enemy arriving later");
}
void joints(Weapon weapon) {
    Cut cut(weapon);
    auto zombies = sword_fixture::population();
    const auto start = cut.point(viewer::swordWindupSeconds, weapon == Weapon::Axe);
    // Only a severable shoulder intersects the starting weapon.
    auto& instance = zombies.instances[0];
    instance.restRoot = instance.restTransform = instance.transform =
        glm::translate(glm::mat4(1), start - glm::vec3(.24f, 1.44f, 0));
    zombies.rebuildSpatialIndex();
    const viewer::CollisionWorld world(viewer::Model{});
    cut.update(.10f, world, &zombies);
    instance.restRoot = instance.restTransform = instance.transform = glm::translate(glm::mat4(1), {0, 0, -1.25f});
    zombies.rebuildSpatialIndex();
    cut.update(.7f, world, &zombies);
    require(instance.severedJoint == -1 && !instance.ragdoll && !zombies.damage().injury(0) && cut.hits() == 0,
        "Initial joint overlap must exclude the entire actor from both damage and dismemberment");
}
void dogs(Weapon weapon) {
    Cut cut(weapon);
    viewer::DogLayer dogs;
    auto& asset = dogs.assets.emplace_back();
    auto& mesh = asset.model.primitives.emplace_back();
    for (const glm::vec3 point : {glm::vec3(-.3f, -.3f, 0), {.3f, -.3f, 0}, {.3f, .3f, 0}, {-.3f, .3f, 0}}) {
        viewer::Vertex vertex; vertex.position = point; mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0, 1, 2, 0, 2, 3}; asset.animation.resize(1);
    dogs.assetBounds.push_back({{-.3f, -.3f, -.01f}, {.3f, .3f, .01f}});
    dogs.instances.resize(1);
    dogs.instances[0].root = dogs.instances[0].transform =
        glm::translate(glm::mat4(1), cut.point(viewer::swordWindupSeconds)) *
        glm::rotate(glm::mat4(1), glm::radians(90.f), glm::vec3(0, 1, 0));
    dogs.rebuildSpatialIndex();
    const viewer::CollisionWorld world(viewer::Model{});
    cut.update(.10f, world, nullptr, &dogs);
    require(dogs.instances[0].health == 1 && cut.swing.pose(cut.time(.1f)).stoppedElapsed < 0,
        "An initially overlapping dog must not take damage or block the swing");
    const auto middle = cut.point(viewer::swordWindupSeconds + viewer::swordCutSeconds * .5f);
    dogs.instances[0].root = dogs.instances[0].transform = glm::translate(glm::mat4(1), middle);
    dogs.instances.emplace_back();
    dogs.instances[1].root = dogs.instances[1].transform = dogs.instances[0].transform;
    dogs.rebuildSpatialIndex();
    cut.update(.7f, world, nullptr, &dogs);
    require(dogs.instances[0].health == 1 && dogs.instances[1].health < 1,
        "An excluded dog must remain harmless and must not hide a later eligible dog contact");
}
viewer::Model wall(float position, bool alongX) {
    viewer::Model model;
    auto& mesh = model.primitives.emplace_back();
    for (glm::vec3 point : {glm::vec3(-5, -5, position), {5, -5, position}, {0, 8, position}}) {
        if (alongX) std::swap(point.x, point.z);
        viewer::Vertex vertex; vertex.position = point; mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0, 1, 2}; model.draws.emplace_back();
    return model;
}
void walls() {
    for (const bool laterWall : {false, true}) {
        Cut cut(Weapon::Crafted);
        auto scene = wall(cut.point(viewer::swordWindupSeconds).x, true);
        if (laterWall) {
            const auto other = wall(-.95f, false);
            scene.primitives.push_back(other.primitives.front());
            auto draw = other.draws.front(); draw.primitive = 1; scene.draws.push_back(draw);
        }
        const viewer::CollisionWorld world(scene);
        cut.update(.10f, world, nullptr);
        require(cut.swing.pose(cut.time(.1f)).stoppedElapsed < 0,
            "A wall intersecting the initial weapon must allow the cut to begin");
        cut.camera.setPosition(cut.camera.position() + glm::vec3(.02f, 0, 0));
        cut.update(.7f, world, nullptr);
        require((cut.swing.pose(cut.time(.3f)).stoppedElapsed >= 0) == laterWall,
            "Ignoring the initial wall must survive camera movement while a later wall still stops the cut");
        Cut through(Weapon::Crafted);
        auto zombies = bodies({0, 1.44f, -1.2f});
        through.update(.7f, world, &zombies);
        require((zombies.damage().injury(0) != nullptr) == !laterWall,
            "Leaving an initially overlapping wall must permit later enemy hits while preserving wall occlusion");
    }
}
}
int main() {
    try {
        for (const auto weapon : {Weapon::Sword, Weapon::Axe, Weapon::Crafted}) {
            for (const float rate : {.5f, 1.7f}) for (const bool coarse : {false, true}) enemies(weapon, rate, coarse);
            joints(weapon); dogs(weapon);
        }
        walls();
        std::cout << "Initial melee overlaps, re-entry, later contacts and reset checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
