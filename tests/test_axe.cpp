#include "axe_combat.hpp"
#include "axe_geometry.hpp"
#include "collision_world.hpp"
#include "inventory/item_config.hpp"
#include "sword_fixture.hpp"
#include "dog_layer.hpp"
#include "melee_sweep.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Camera eye() {
    viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
    return camera;
}
viewer::ZombieLayer bodies() {
    viewer::ZombieLayer zombies;
    viewer::AnimatedModel asset; asset.model.boundsMin = {-.12f, 0, -.12f}; asset.model.boundsMax = {.12f, 1.8f, .12f};
    zombies.assets.push_back(std::move(asset));
    for (float x : {.25f, -.45f}) {
        viewer::ZombieInstance zombie;
        zombie.restRoot = zombie.restTransform = zombie.transform = glm::translate(glm::mat4(1), {x, 0, -1.45f});
        zombies.instances.push_back(zombie);
    }
    zombies.rebuildSpatialIndex(); return zombies;
}
void geometry() {
    const auto item = viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons", "axe");
    require(item.gameplay().melee && item.hasTag("bladed") && item.gameplay().ammoPerShot == 0,
            "Axe must be a bladed melee skill without ammunition");
    const auto guard = viewer::swordRestPose() * viewer::swordMotion({},viewer::MeleeGuard::Axe).localTransform;
    require(guard[0].z < -.9f && std::abs(guard[0].x)<.001f,"Resting axe must face forward");
    const auto& shape = viewer::chopGeometry(item);
    require(shape.head.vertices == std::array<glm::vec3,8>{{
                {-.06f,.80f,-.025f},{.15f,.72f,-.025f},{.15f,1.f,-.025f},{-.06f,.92f,-.025f},
                {-.06f,.80f,.025f},{.15f,.72f,.025f},{.15f,1.f,.025f},{-.06f,.92f,.025f}}} &&
            shape.handle.vertices == std::array<glm::vec3,8>{{
                {-.018f,-.20f,-.018f},{.018f,-.20f,-.018f},{.018f,.92f,-.018f},{-.018f,.92f,-.018f},
                {-.018f,-.20f,.018f},{.018f,-.20f,.018f},{.018f,.92f,.018f},{-.018f,.92f,.018f}}} &&
            shape.edge[0] == glm::vec3(.20f,.72f,0) && shape.edge[1] == glm::vec3(.20f,1,0),
            "The authored axe must retain every original solid vertex and both leading line endpoints");
    const auto model = viewer::makeAxeModel(shape);
    require(model.primitives.size() == 3, "Axe needs a handle, solid head and cutting wedge");
    for (const auto& mesh : model.primitives) {
        double volume = 0;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const auto a = mesh.vertices.at(mesh.indices[i]).position;
            const auto b = mesh.vertices.at(mesh.indices[i + 1]).position;
            const auto c = mesh.vertices.at(mesh.indices[i + 2]).position;
            require(glm::length(glm::cross(b - a, c - a)) > 1e-8f, "Axe has a degenerate face");
            volume += glm::dot(glm::dvec3(a), glm::cross(glm::dvec3(b), glm::dvec3(c))) / 6;
        }
        require(volume > 0, "Axe geometry must have outward winding");
    }
    for (const glm::vec2 direction : {glm::vec2(-1, 0), {1, 0}, {0, -1}, {0, 1}, glm::normalize(glm::vec2(1, 1))}) {
        const auto frame = viewer::swordTransform({direction, .20f});
        const auto visible = viewer::swordRestPose() * viewer::swordMotion({direction,.20f},viewer::MeleeGuard::Axe).localTransform;
        for (int column=0;column<4;++column)
            require(glm::distance(visible[column],frame[column]) < 1e-5f,"Axe edge must match the collision path during a chop");
        const auto ahead = frame * glm::vec4(shape.edge[0].x, .86f, 0, 1);
        const auto body = frame * glm::vec4(shape.head.vertices[1].x, .86f, 0, 1);
        const auto future = viewer::swordTransform({direction, .2001f}) * glm::vec4(shape.head.vertices[1].x, .86f, 0, 1);
        require(std::abs(glm::distance(ahead, body) - .05f) < 1e-6f && glm::dot(ahead - body, future - body) > 0,
                "The dismemberment edge must lead the main collider by 5 cm in every direction");
    }
}
void stoppedCuts() {
    float reference = -1;
    for (const bool coarse : {true, false}) {
        auto zombies = bodies(); const auto camera = eye();
        const viewer::CollisionWorld world(viewer::Model{});
        viewer::SwordMelee axe; viewer::AxeCombat combat;
        axe.trigger(true); axe.drag({-40, 0}); require(axe.update(1), "Chop did not start");
        if (coarse) combat.update(axe, camera, 2, 2, world, &zombies, nullptr);
        else for (int step = 1; step <= 60; ++step)
            combat.update(axe, camera, 1 + step / 120., 1 + step / 120., world, &zombies, nullptr);
        const auto pose = axe.pose(1.3);
        require(pose.stoppedElapsed >= viewer::swordWindupSeconds && pose.stoppedElapsed < .30f,
                "The main collider must stop the chop at its first body contact, including a frame stall");
        const auto* injury = zombies.damage().injury(0);
        require(injury && std::abs(injury->health - .8f) < 1e-6f, "The first zombie must take ordinary damage once");
        require(!zombies.damage().injury(1), "A stopped axe must not hit the zombie behind the first");
        const auto frozen = viewer::swordTransform(pose);
        require(frozen == viewer::swordTransform(axe.pose(1.34)), "A blocked axe must hold its contact pose");
        require(frozen != viewer::swordTransform(axe.pose(1.5)), "Recovery must return the blocked axe to guard");
        combat.update(axe, camera, 3, 3, world, &zombies, nullptr);
        require(std::abs(zombies.damage().injury(0)->health - .8f) < 1e-6f && !zombies.damage().injury(1),
                "A blocked chop must not resume damage during recovery or after it");
        if (reference < 0) reference = pose.stoppedElapsed;
        else require(std::abs(reference - pose.stoppedElapsed) < .003f, "Contact time must be independent of frame cadence");
        axe.drag({40, 0}); require(axe.update(3) && axe.pose(3).stoppedElapsed < 0, "A fresh held drag must clear the previous stop");
        axe.cancel(); require(axe.pose(3).elapsed < 0 && axe.pose(3).stoppedElapsed < 0, "Cancellation must clear the stopped pose");
    }
}

void itemDamagePolicy() {
    const auto native = viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons", "axe");
    const viewer::CollisionWorld world(viewer::Model{});
    for (const auto configured : {std::optional<float>(.137f), std::optional<float>(0), std::optional<float>{}}) {
        auto inventory = native.inventory(); inventory.meleeDamage = configured;
        const viewer::Item item(native.prototype(), inventory, native.gameplay(), native.tags());
        auto zombies = bodies(); viewer::SwordMelee axe; viewer::AxeCombat combat;
        // A full-speed fallback hit kills this rig and removes its injury
        // record. Slow only that case to retain a fractional-damage comparison.
        const float rate = configured ? 1.f : .5f;
        axe.setPlaybackRate(rate);
        axe.trigger(true); axe.drag({-40, 0}); axe.update(1);
        combat.update(axe, eye(), 2, 2, world, &zombies, nullptr, &item);
        require(combat.hitEvents() == 1,"A solid axe contact must publish feedback even when configured damage is zero");
        const auto* injury = zombies.damage().injury(0);
        if (configured && *configured == 0)
            require(!injury && !zombies.instances[0].ragdoll,
                    "An explicit zero axe damage must not fall back to calculated damage");
        else if (configured)
            require(injury && std::abs(injury->health - .863f) < 1e-6f,
                    "A native axe must honor its configured continuous damage exactly");
        else {
            require(injury && injury->health < 1 && std::abs(injury->health - .8f) > 1e-4f,
                    "A native axe without configured damage must use its swept contact impact");
            auto moving = bodies();
            const glm::vec3 velocity(.8f, 0, -.3f);
            moving.instances[0].locomotionVelocity = velocity;
            viewer::SwordMelee movingAxe; viewer::AxeCombat movingCombat;
            movingAxe.setPlaybackRate(rate);
            movingAxe.trigger(true); movingAxe.drag({-40, 0}); movingAxe.update(1);
            movingCombat.update(movingAxe, eye(), 2, 2, world, &moving, nullptr, &item, velocity);
            require(moving.damage().injury(0) && std::abs(moving.damage().injury(0)->health - injury->health) < 1e-6f,
                    "Common player and target translation must cancel from native axe impact damage");
        }
        require(axe.pose(1.3).stoppedElapsed >= viewer::swordWindupSeconds && !zombies.damage().injury(1),
                "Native damage selection must preserve the axe's first-contact stop policy");
    }
}
bool seversShoulder(float height, const viewer::Item* item) {
    auto zombies = sword_fixture::population(); const auto camera = eye();
    zombies.dismembermentAssets[0].joints.resize(1);
    zombies.dismembermentAssets[0].meshes.resize(1);
    // Align a shoulder with the edge's arc. Keep the torso behind it so that
    // ordinary head contact must not prevent the earlier edge from severing.
    const auto frame = glm::inverse(camera.view()) * viewer::swordTransform({{-1, 0}, .20f});
    const auto shoulder = glm::vec3(frame * glm::vec4(.20f, height, 0, 1));
    auto& instance = zombies.instances[0];
    instance.restRoot = instance.restTransform = instance.transform = glm::translate(glm::mat4(1), shoulder - glm::vec3(.24f, 1.44f, 0)) *
        glm::rotate(glm::mat4(1), glm::radians(180.f), glm::vec3(0, 1, 0));
    zombies.rebuildSpatialIndex();
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::SwordMelee axe; viewer::AxeCombat combat;
    axe.trigger(true); axe.drag({-40, 0}); axe.update(1);
    combat.update(axe, camera, 1.4, 1.4, world, &zombies, nullptr, item);
    return instance.severedJoint == 0 && instance.ragdoll;
}
void leadingEdge() {
    require(seversShoulder(.86f, nullptr), "The leading edge must sever a shoulder before main contact");

    // Load only TOML in a separate catalog. Move the head and wedge down the
    // shaft, leaving the old shoulder location within the blunt handle's arc.
    const auto source = std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons";
    const auto root = std::filesystem::current_path() /
        ("axe-fixture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(root);
    std::filesystem::copy_file(source / "axe.gameplay.toml", root / "axe.gameplay.toml");
    std::ifstream input(source / "axe.inventory.toml");
    std::string text{std::istreambuf_iterator<char>(input), {}};
    for (const std::string prefix : {"center = [0.045, ", "center = [0.175, "}) {
        const auto start = text.find(prefix + "0.86");
        require(start != std::string::npos, "Missing native head or wedge");
        text.replace(start + prefix.size(), 4, "0.40");
    }
    const auto load = [&](const std::string& descriptor) {
        std::ofstream(root / "axe.inventory.toml") << descriptor;
        return viewer::loadItem(root, "axe");
    };
    const auto shortAxe = load(text);
    const auto model = viewer::makeAxeModel(viewer::chopGeometry(shortAxe));
    require(shortAxe.hasTag("legacy") && model.boundsMax.y == .92f &&
            seversShoulder(.40f, &shortAxe) && !seversShoulder(.86f, &shortAxe),
            "The rendered wedge and the severing line must both follow the edited TOML");
    for (const auto& change : {std::pair{"head_back_height = 0.12", "head_back_height = 0.5"},
            {"head = \"head\"", "head = \"absent\""}, {"edge = \"edge\"", "edge = \"handle\""},
            {"hand_radii = [0.019, 0.018]", "hand_radii = [0, 0]"},
            {"[0.025, 0.14, 0]", "[0.025, 0.08, 0]"}}) {
        auto bad = text;
        bad.replace(bad.find(change.first), std::string(change.first).size(), change.second);
        bool rejected = false;
        try { (void)load(bad); }
        catch (const std::runtime_error& error) { rejected = std::string(error.what()).find("chop") != std::string::npos; }
        require(rejected, "Invalid chop geometry must be rejected when loading its definition");
    }
    std::filesystem::remove_all(root);
}
void handleCannotSever() {
    auto zombies = sword_fixture::population(); const auto camera = eye();
    zombies.dismembermentAssets[0].joints.resize(1);
    zombies.dismembermentAssets[0].meshes.resize(1);
    const auto frame = glm::inverse(camera.view()) * viewer::swordTransform({{-1, 0}, .20f});
    const auto shoulder = glm::vec3(frame * glm::vec4(0, .4f, 0, 1));
    auto& instance = zombies.instances[0];
    instance.restRoot = instance.restTransform = instance.transform = glm::translate(glm::mat4(1), shoulder - glm::vec3(.24f, 1.44f, 0)) *
        glm::rotate(glm::mat4(1), glm::radians(180.f), glm::vec3(0, 1, 0));
    zombies.rebuildSpatialIndex();
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::SwordMelee axe; viewer::AxeCombat combat;
    axe.trigger(true); axe.drag({-40, 0}); axe.update(1);
    combat.update(axe, camera, 1.4, 1.4, world, &zombies, nullptr);
    require(axe.pose(1.3).stoppedElapsed >= viewer::swordWindupSeconds && instance.severedJoint == -1,
            "A handle contact must stop the chop without dismembering the joint");
}
void occlusionAndCancellation() {
    for (const bool wall : {false, true}) {
        auto zombies = bodies(); viewer::Model scene;
        if (wall) {
            viewer::Primitive mesh;
            for (const glm::vec3 point : {glm::vec3(-4, -1, -.6f), {4, -1, -.6f}, {4, 4, -.6f}, {-4, 4, -.6f}}) {
                viewer::Vertex v; v.position = point; mesh.vertices.push_back(v);
            }
            mesh.indices = {0, 1, 2, 0, 2, 3}; scene.primitives.push_back(mesh); scene.draws.emplace_back();
        }
        viewer::CollisionWorld world(scene); viewer::SwordMelee axe; viewer::AxeCombat combat;
        axe.trigger(true); axe.drag({-40, 0}); axe.update(1);
        if (!wall) axe.cancel();
        combat.update(axe, eye(), 2, 2, world, &zombies, nullptr);
        require(!zombies.damage().injury(0) && axe.pose(1.3).stoppedElapsed < 0,
                "A cancelled chop or occluded target must not damage or stop against a zombie");
    }
}
void volumeSweeps() {
    const std::array<glm::vec3, 8> cube{{{-.1f,-.1f,-.1f},{.1f,-.1f,-.1f},{-.1f,.1f,-.1f},{.1f,.1f,-.1f},
        {-.1f,-.1f,.1f},{.1f,-.1f,.1f},{-.1f,.1f,.1f},{.1f,.1f,.1f}}};
    const std::array<glm::vec3, 3> triangle{{{0,-1,-1},{0,1,-1},{0,0,1}}};
    const auto target = viewer::meleeCollider(triangle.data(), 3, 0, glm::dmat4(1));
    const auto from = glm::translate(glm::mat4(1), {-1,0,0}), to = glm::translate(glm::mat4(1), {1,0,0});
    const auto hit = viewer::castMeleeShape(viewer::meleeSweep(cube.data(), 8, from, to), target);
    require(hit && std::abs(hit->fraction - .45f) < .001f && std::abs(hit->point.x) < .001f,
            "A volume sweep must hit a thin surface crossed between clear endpoints");
    const auto overlap = viewer::castMeleeShape(viewer::meleeSweep(cube.data(), 8, glm::mat4(1), to), target);
    require(overlap && overlap->fraction == 0,
            "Initial volume overlap must count even though translation-only casts miss it");
    const glm::vec3 center(0);
    auto frame = glm::scale(glm::dmat4(1), {-2, .5, 1}); frame[1].x = .3;
    const auto sphere = viewer::meleeCollider(&center, 1, .2f, frame);
    const auto affine = viewer::castMeleeShape(viewer::meleeSweep(cube.data(), 8, from, to), sphere);
    require(affine && affine->fraction > .23f && affine->fraction < .26f,
            "Volume casts must retain reflected, nonuniform and sheared target transforms");
    // Both endpoints miss a small joint, but a rotating blade crosses it.
    const std::array<glm::vec3, 2> blade{{{0,0,0},{0,1,0}}};
    const glm::vec3 joint(0,.8f,0);
    const auto jointShape = viewer::meleeCollider(&joint, 1, .01f, glm::dmat4(1));
    const auto rotating = viewer::castMeleeShape(viewer::meleeSweep(blade.data(), 2,
        glm::rotate(glm::mat4(1), -.05f, {0,0,1}), glm::rotate(glm::mat4(1), .05f, {0,0,1})), jointShape);
    require(rotating && rotating->fraction > .3f && rotating->fraction < .5f,
            "Rotational point motion must not tunnel through a thin joint");
}
void dogContacts() {
    for (const bool blocked : {false, true}) {
        viewer::DogLayer dogs;
        auto& asset = dogs.assets.emplace_back();
        auto& mesh = asset.model.primitives.emplace_back();
        for (const glm::vec3 p : {glm::vec3(-.5f,0,0),{.5f,0,0},{.5f,2,0},{-.5f,2,0}}) {
            viewer::Vertex v; v.position = p; mesh.vertices.push_back(v);
        }
        mesh.indices = {0,1,2,0,2,3}; asset.animation.resize(1);
        dogs.assetBounds.push_back({{-.5f,0,-.01f},{.5f,2,.01f}});
        dogs.instances.resize(2);
        dogs.instances[0].root = dogs.instances[0].transform = glm::translate(glm::mat4(1), {0,0,-1});
        dogs.instances[1].root = dogs.instances[1].transform = glm::translate(glm::mat4(1), {100,0,100});
        dogs.rebuildSpatialIndex();
        viewer::Model scene;
        if (blocked) {
            scene = asset.model; scene.draws.emplace_back();
            for (auto& v : scene.primitives[0].vertices) { v.position.x *= 8; v.position.y *= 2; v.position.z = -.5f; }
        }
        const viewer::CollisionWorld world(scene);
        viewer::SwordMelee axe; viewer::AxeCombat combat;
        axe.trigger(true); axe.drag({-40,0}); axe.update(1);
        combat.update(axe, eye(), 1.25, 1.25, world, nullptr, &dogs);
        combat.update(axe, eye(), 1.4, 1.4, world, nullptr, &dogs);
        require(std::abs(dogs.instances[0].health - (blocked ? 1.f : .8f)) < 1e-6f && dogs.instances[1].health == 1,
                "Axe volumes must hit nearby dogs once per cut, exclude distant dogs and respect walls");
    }
}
}
int main() {
    try { geometry(); volumeSweeps(); stoppedCuts(); itemDamagePolicy(); leadingEdge(); handleCannotSever(); occlusionAndCancellation(); dogContacts();
        std::cout << "Axe geometry, leading edge and blocked swing checks passed\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
