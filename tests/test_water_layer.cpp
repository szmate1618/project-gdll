#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "guardrail_layer.hpp"
#include "model_merge.hpp"
#include "tree_layer.hpp"
#include "water_bank_profile.hpp"
#include "water_layer.hpp"
#include "zombie_movement.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

glm::vec3 walk(glm::vec3 start, glm::vec2 destination, const viewer::CollisionWorld& world) {
    auto moved = viewer::moveZombieBody(start, {destination.x, start.y, destination.y}, world);
    require(glm::length(glm::vec2(moved.feet.x, moved.feet.z) - destination) < .02f,
            "Zombie stopped before reaching the destination");
    return moved.feet;
}

viewer::CollisionWorld publishedRoads(const viewer::Model& town) {
    viewer::Model roads;
    for (auto draw : town.draws) {
        if (draw.name.rfind("roads_", 0) != 0) continue;
        roads.primitives.push_back(town.primitives.at(draw.primitive));
        draw.primitive = roads.primitives.size() - 1;
        roads.draws.push_back(draw);
    }
    return viewer::CollisionWorld(roads, {}, nullptr, true);
}

void checkApproaches(const viewer::Model& model, const viewer::CollisionWorld& roads, const viewer::CollisionWorld& world) {
    const auto supported = [&](glm::vec2 p, float thickness) {
        const auto skin = roads.groundAt(p.x, p.y, -1, 1);
        const auto deck = world.walkingGroundAt(p.x, p.y, -.1f, .1f);
        require(skin && deck && std::abs(skin->height - deck->height - .008f) < .001f,
                "Original road or path has no backing at its published height");
        const auto underside = world.staticSurface({p.x, -1, p.y}, {p.x, .1f, p.y});
        require(underside && std::abs(deck->height - underside->point.y - thickness) < .001f,
                "Wrong concrete thickness at a crossing approach");
    };
    // The car road widens from 6 to 8 m on an independently mapped way.
    for (float z : {-3.95f, 0.f, 3.95f}) supported({2, z}, .60f);
    // A cycleway turns onto a wider gravel footway halfway up the east bank.
    const glm::vec2 side = glm::normalize(glm::vec2(5, 3));
    for (float width : {-1.18f, 0.f, 1.18f}) supported(glm::vec2(2.5f, 25.5f) + width * side, .30f);
    supported({0, 28}, .30f);
    // Outside the two angled end caps, the exposed wedge now has the finish
    // of the wider gravel path. Physics still comes from the slab beneath it.
    const glm::vec2 seam(1.2f, 28.35f);
    require(!roads.groundAt(seam.x, seam.y, -1, 1), "Fixture must have a gap between the original way ends");
    const auto finish = publishedRoads(model).groundAt(seam.x, seam.y, -1, 1);
    const auto backing = world.walkingGroundAt(seam.x, seam.y, -.1f, .1f);
    require(finish && backing && std::abs(finish->height - backing->height - .008f) < .001f,
            "The path joint lacks its pavement or its concrete backing");
    std::vector<int> gravel;
    for (const auto& draw : model.draws)
        if (draw.name == "roads_gravel") gravel.push_back(model.primitives.at(draw.primitive).material);
    require(gravel.size() == 2 && gravel[0] == gravel[1], "Path joint did not reuse the original gravel material");
    const auto bend = walk({-14, 0, 28}, {1, 28}, world);
    const auto exit = walk(bend, {4, 23}, world);
    require(std::abs(bend.y) < .02f && std::abs(exit.y) < .02f, "Walking across the path dropped into the channel");
}

void checkBankEdge() {
    auto ground = [](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        viewer::Model model;
        model.primitives.push_back({{{a}, {b}, {c}}, {0, 1, 2}});
        model.draws.push_back({0, glm::mat4(1), "terrain"});
        return viewer::CollisionWorld(model);
    };
    const auto old = ground({5, 0, 5}, {5, 0, 0}, {0, 0, 5});
    const auto bank = ground({0, -2, 0}, {5, 0, 0}, {0, 0, 5});
    // At (4,1) the two triangles meet along their diagonal. Rounding the 4/5
    // barycentric weight must not extend the bank plane onto the dry side.
    const glm::vec2 edge(4, 1), dry(4, 4);
    require(viewer::waterBankProfile(edge, dry, old, bank).empty() &&
            viewer::waterBankProfile(dry, edge, old, bank).empty(), "Bank plane extended past its triangle");
}

void checkBarriers(const viewer::Model& model, const viewer::CollisionWorld& world) {
    // Both endpoints of the long fence are on dry land. Its middle must reach
    // the streambed, including changes in slope between the original posts.
    struct Barrier { float z, height; };
    for (const auto& [z, height] : {Barrier{-36, 1.5f}, Barrier{-44, .75f}, Barrier{-22.9f, .75f}}) {
        for (float x = -11.88f; x < 12; x += .23f) {
            const auto floor = world.walkingGroundAt(x, z, -10, 1);
            require(floor.has_value(), "Missing support below barrier");
            auto blocked = [&](float offset) {
                const float y = floor->height + offset;
                return !world.lineOfSight({x, y, z - .04f}, {x, y, z + .04f});
            };
            require(blocked(.015f) && blocked(height - .015f), "Barrier does not reach from support to its full height");
            require(!blocked(height + .015f), "Barrier floats above its support");
        }
    }
    for (float x : {-5.1f, -4.f, -2.9f}) {
        const auto floor = world.walkingGroundAt(x, -40, -10, 1);
        require(floor.has_value(), "Missing bank at gate");
        const float y = floor->height + .6f;
        require(world.lineOfSight({x, y, -40.05f}, {x, y, -39.95f}) == (x == -4),
                "Fitting the fence changed the mapped gate opening");
    }
    // This rail runs off the side of a slab. Probe across it on each side of
    // the edge, including the air above the bed and below the slab.
    auto clear = [&](float z, float y) { return world.lineOfSight({.9f, y, z}, {1.1f, y, z}); };
    require(clear(-21, -2.6f) && !clear(-21, .4f), "Guardrail on the deck blocks the underpass");
    require(clear(-20.8f, -1.15f) && !clear(-20.8f, -2.6f), "Guardrail leaving the deck spans the air beside it");

    std::size_t fittedVertices = 0;
    for (const auto& draw : model.draws) {
        if (!draw.fence) continue;
        for (const auto& v : model.primitives.at(draw.primitive).vertices) {
            const auto p = draw.transform * glm::vec4(v.position, 1);
            if (std::abs(p.z + 36) > .001f) continue;
            require(std::abs(v.uv.x - (p.x + 16) / 2.5f) < .001f, "Fence texture or post spacing changed");
            ++fittedVertices;
        }
    }
    require(fittedVertices > 4, "Long fence panel missed the new bank profile");
}
}

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Expected the water fixture directory");
    checkBankEdge();
    const auto town = std::filesystem::path(argv[1]) / "town.glb";
    auto model = viewer::loadModel(town);
    const auto roads = publishedRoads(model);
    const auto water = town.parent_path() / "water.glb";
    bool staleRejected = false;
    try { viewer::applyWaterLayer(model, water, water); }
    catch (const std::runtime_error&) { staleRejected = true; }
    require(staleRejected, "Accepted a companion for a different map");
    auto rails = viewer::loadGuardrailLayer(town.parent_path() / "guardrails.glb", town);
    viewer::appendStaticModel(model, std::move(rails.model));
    const auto fence = std::find_if(model.draws.begin(), model.draws.end(), [](const auto& d) { return d.fence; });
    require(fence != model.draws.end(), "Missing fixture fence");
    auto dryFence = *fence;
    dryFence.transform[3].z += 100;
    const auto dryIndices = model.primitives.at(dryFence.primitive).indices;
    model.draws.push_back(dryFence);
    viewer::TreeLayer trees;
    auto& tree = trees.instances.emplace_back();
    tree.transform[3] = {0, 0, 10, 1};
    tree.boundsMax.y = 5;
    const auto ground = std::find_if(model.draws.begin(), model.draws.end(),
        [](const auto& draw) { return draw.name == "terrain"; });
    require(ground != model.draws.end(), "Missing fixture terrain");
    const auto terrain = ground->primitive;
    const auto originalVertices = model.primitives.at(terrain).vertices.size();
    const auto stride = model.primitives.at(terrain).indices.at(1);
    viewer::applyWaterLayer(model, water, town, &trees);
    require(model.terrainPatch && model.terrainPatch->primitive == terrain &&
            model.terrainPatch->originalVertices == originalVertices && model.terrainPatch->gridStride == stride &&
            originalVertices < model.primitives.at(terrain).vertices.size(),
            "Water patch lost the layout of the original terrain vertices");
    require(model.primitives.at(dryFence.primitive).indices == dryIndices,
            "Fitting a creek fence also changed its shared dry-land instance");
    require(tree.transform[3].y < -2.9f && std::abs(tree.boundsMax.y - tree.transform[3].y - 5) < .001f,
            "Tree roots or their visibility bounds floated above the creek");
    viewer::CollisionWorld world(model);
    checkApproaches(model, roads, world);
    checkBarriers(model, world);
    struct Deck { float z, thickness, halfWidth; };
    for (const auto& [z, thickness, halfWidth] : {Deck{0, .60f, 3.30f}, Deck{-22, .30f, 1.15f}}) {
        const auto column = world.waterColumn(0,z);
        require(column && std::abs(column->depth()-.35f) < .02f && glm::length(column->surface.current) > .4f,
                "Missing mapped current or bed under a crossing");
        require(world.water().immersion({0,0,z}) == 0, "Dry bridge registered as submerged");
        const auto bed = world.walkingGroundAt(0, z, -10, -1);
        require(bed && bed->terrain && bed->height < -2.9f, "Original terrain or water blocks the creek bed");
        const auto top = world.groundAt(0, z, -1, 1, true);
        require(top && top->terrain && std::abs(top->height) < .02f, "Missing road ground for vehicles and spawns");
        const auto bottom = world.staticSurface({0, bed->height + .02f, z}, {0, 1, z});
        require(bottom && std::abs(top->height - bottom->point.y - thickness) < .005f, "Wrong slab thickness");
        require(bottom->point.y - bed->height >= 1.9f, "Standing capsule cannot pass under the slab");
        require(world.walkingGroundAt(0, z + halfWidth - .02f, -1, 1).has_value(), "Missing concrete overhang");
        require(!world.walkingGroundAt(0, z + halfWidth + .02f, -1, 1), "Slab extends beyond the specified overhang");
    }
    const auto bed = walk({-15, 0, 10}, {0, 10}, world);
    require(bed.y < -2.9f, "Zombie stood on the water surface");
    const auto farBank = walk(bed, {15, 10}, world);
    require(std::abs(farBank.y) < .02f, "Zombie failed to climb back onto dry land");
    const auto channel = walk(farBank, {0, 10}, world);
    const auto underBoth = walk(channel, {0, -32}, world);
    require(underBoth.y < -2.9f, "Zombie climbed onto an overhead crossing");
    require(std::abs(walk(underBoth, {-15, -32}, world).y) < .02f, "Zombie failed to exit on the other bank");
    require(std::abs(walk({-15, 0, 0}, {15, 0}, world).y) < .02f, "Road crossing is impassable");

    viewer::FPSController player;
    require(player.spawn({23, 1, 6}, world), "Player could not enter the shallow ditch");
    viewer::FPSInput input;
    input.toggleProne = true;
    player.update(player.config().fixedDt, input, world);
    input.toggleProne = false;
    input.forward = 1;
    for (int i = 0; i < 2400 && player.feet().z > -6; ++i)
        player.update(player.config().fixedDt, input, world);
    require(player.stance() == viewer::PlayerStance::Prone && player.feet().z <= -6 && player.feet().y < -1,
            "Prone player could not crawl through the shallow road crossing");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
